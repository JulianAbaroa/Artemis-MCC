# game_watcher.ps1
# Deploys the Artemis DLL, launches and closes MCC and watches it for crashes, when Tools/game.py asks for it (Diseno/11, DA0129).
# Start it with Tools\game_watcher.bat and leave the window open while working with Claude. It does nothing to MCC on its own.
# Exchange folder build\game\ (gitignored):
#   request.json  {id, kind: deploy|launch|kill|status|info|presets|python, launch: bool, script, args}   written by game.py
#   python\<id>.json/.out/.err  run of a script of Agent\ with the venv Agent\.venv, or config 'python' (kind python, DA0137): state,
#                 stdout, stderr. The script gets ARTEMIS_MCC_PID, the MCC of this watcher (0: not running)
#   result.json   {id, ok, message}                                     answer to the last request
#   watcher.json  {heartbeat, mccRunning, pid, launchedAt, artemisLoaded, crashes, mccDir,   refreshed every second
#                 watcherPid, watcherStarted}
#   Artemis.txt   copy of the Artemis log (next to the DLL in Binaries\Win64), refreshed when it changes
#   crashes\<time>\   Artemis log, MCC crash files and state.json of a run that ended without a kill request and without the
#                     clean stop of Artemis at the end of its log (a close by hand is not saved). files.json: shared is true when
#                     another MCC was running, so the crash files may be of either
#   config.json   optional overrides: {mccDir, launchMode: steam|exe, launchUrl, localAppData, python}. A file that does not parse is
#                 an error. A git worktree needs mccDir (its own MCC instance) and launchMode exe. mccDir is the real path: no junction
#                 or subst.
#     localAppData  absolute folder that replaces LOCALAPPDATA for the MCC and the scripts started here (exe mode only), so the instance
#                 has its own <localAppData>\Artemis. The match configs of the user are copied there once, before the first run. It starts
#                 with a drive letter and goes through no junction, link or subst. A change needs a restart of the watcher.
#     python      absolute path of a python.exe used instead of Agent\.venv; nothing is installed in it.
# Only the MCC whose exe is in mccDir is seen, closed or watched; an mccDir used by another running watcher is left alone (O.1).
# Files are only overwritten, except: a venv whose numpy install failed is deleted (the next Python version is tried), Sync-Presets
# deletes the .txt of its target that are no longer compiled, and an interrupted copy of the match configs (MatchConfigs.copying) is redone.
$ErrorActionPreference = 'Stop'
$lib = Join-Path $PSScriptRoot 'game_watcher_lib.ps1'
. $lib
$root = Split-Path -Parent $PSScriptRoot
$game = Join-Path $root 'build\game'
New-Item -ItemType Directory -Force -Path $game | Out-Null
$request = Join-Path $game 'request.json'
$scriptTime = (Get-Item $PSCommandPath).LastWriteTime
$libTime = (Get-Item $lib).LastWriteTime
$processName = 'MCC-Win64-Shipping'
$appId = '976730'
$watcherStarted = [System.Diagnostics.Process]::GetCurrentProcess().StartTime.ToString('o')

function Write-Json($name, $object)
{
    $object | ConvertTo-Json -Compress -Depth 4 | Set-Content -Path (Join-Path $game $name) -Encoding UTF8
}

# Binaries\Win64 of the MCC of Steam, from the libraries listed in libraryfolders.vdf.
function Find-SteamMccDir
{
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { return $null }
    $libraries = @($steam)
    $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
    if (Test-Path $vdf)
    {
        foreach ($match in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) { $libraries += $match.Groups[1].Value.Replace('\\', '\') }
    }
    foreach ($library in $libraries)
    {
        # Combine and not Join-Path, which throws for a library on a drive that is not connected. The exe tells the game from the leftovers of a
        # library it was moved out of.
        $dir = [IO.Path]::Combine($library, 'steamapps\common\Halo The Master Chief Collection\MCC\Binaries\Win64')
        if (Test-Path -LiteralPath ([IO.Path]::Combine($dir, "$processName.exe"))) { return $dir }
    }
    return $null
}

# Settings of build\game\config.json, read again on every call.
function Get-Config
{
    $config = Read-Config (Join-Path $game 'config.json')
    # In a git worktree .git is a file, in the main checkout a folder.
    $isWorktree = Test-Path (Join-Path $root '.git') -PathType Leaf
    $steamDir = if ($config.mccDir -and $config.launchMode -eq 'exe') { $null } else { Find-SteamMccDir }
    return Resolve-Config $config $isWorktree $steamDir
}

# Settings of a request: mccDir and localAppData are fixed for the life of the watcher.
function Get-RequestConfig
{
    $config = Get-Config
    if (-not (Test-SameFolder $config.mccDir $mccDir)) { throw "mccDir of build\game\config.json is now $($config.mccDir): restart the game watcher" }
    $same = if ($config.localAppData -and $localAppData) { Test-SameFolder $config.localAppData $localAppData }
        else { -not $config.localAppData -and -not $localAppData }
    if (-not $same) { throw 'localAppData of build\game\config.json changed: restart the game watcher' }
    return $config
}

# Copies the compiled presets (build\game\presets, written by Tools\presets.py) to the storage folder of Artemis, where the DLL reads them (Q97).
function Sync-Presets($config)
{
    if ($null -eq $config) { throw 'no settings: the presets have no target folder' }
    $source = Join-Path $game 'presets'
    if (-not (Test-Path $source)) { return 'no compiled presets' }
    $target = Join-Path (Get-ArtemisFolder $config $env:LOCALAPPDATA) 'Presets'
    New-Item -ItemType Directory -Force -Path $target | Out-Null
    Get-ChildItem $target -Filter '*.txt' -File | Where-Object { -not (Test-Path (Join-Path $source $_.Name)) } | Remove-Item -Force
    $files = @(Get-ChildItem $source -Filter '*.txt' -File)
    foreach ($file in $files) { Copy-Item $file.FullName $target -Force }
    return "$($files.Count) preset files copied"
}

# Copies the clips of the Animator (Data\Animations) and their skeleton to the storage folder of Artemis, where the DLL reads them (AN.2b). A clip the user
# edited there is never written over: deployed.json keeps the hash of each file as it was last copied, and one that is no longer that is left as it is.
function Sync-Clips($config)
{
    if ($null -eq $config) { throw 'no settings: the clips have no target folder' }
    $target = Join-Path (Get-ArtemisFolder $config $env:LOCALAPPDATA) 'Animator'
    $sources = @{ 'Skeletons\spartan_reach.json' = Join-Path $root 'Data\Skeletons\spartan_reach.json' }
    Get-ChildItem (Join-Path $root 'Data\Animations') -Filter '*.gclip' -File -ErrorAction SilentlyContinue | ForEach-Object { $sources["Clips\$($_.Name)"] = $_.FullName }
    $record = Join-Path $target 'deployed.json'
    $hashes = @{}
    # A record that does not parse only means that nothing is known to be unedited.
    if (Test-Path $record) { try { (Get-Content $record -Raw | ConvertFrom-Json).PSObject.Properties | ForEach-Object { $hashes[$_.Name] = $_.Value } } catch { $hashes = @{} } }
    $copied = 0
    $edited = @()
    foreach ($name in @($sources.Keys | Sort-Object))
    {
        if (-not (Test-Path $sources[$name])) { continue }
        $file = Join-Path $target $name
        $hash = (Get-FileHash $sources[$name] -Algorithm SHA256).Hash
        $current = if (Test-Path $file) { (Get-FileHash $file -Algorithm SHA256).Hash } else { $null }
        if ($current -and $current -ne $hash -and $current -ne $hashes[$name]) { $edited += Split-Path -Leaf $name; continue }
        if ($current -ne $hash)
        {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $file) | Out-Null
            Copy-Item $sources[$name] $file -Force
            $copied++
        }
        $hashes[$name] = $hash
    }
    if (Test-Path $target) { $hashes | ConvertTo-Json | Set-Content -Path $record -Encoding UTF8 }
    $kept = if ($edited) { ", kept as edited: $($edited -join ', ')" } else { '' }
    return "$copied clip files copied$kept"
}

# Python of Agent\.venv (DA0137). Created on first use with the newest Python of the py launcher that installs Agent\requirements.txt.
function Get-Venv
{
    $venv = Join-Path $root 'Agent\.venv'
    $python = Join-Path $venv 'Scripts\python.exe'
    if (Test-Path $python) { return $python }
    $requirements = Join-Path $root 'Agent\requirements.txt'
    foreach ($version in '3.14', '3.13', '3.12', '3.11', '3.10')
    {
        & py "-$version" -c "pass" 2>$null | Out-Null
        if ($LASTEXITCODE -ne 0) { continue }
        Write-Host "[game_watcher] Creating Agent\.venv with Python $version."
        & py "-$version" -m venv $venv 2>&1 | Out-Null
        if ($LASTEXITCODE -eq 0 -and (Test-Path $python))
        {
            & $python -m pip install -q --disable-pip-version-check -r $requirements 2>&1 | ForEach-Object { Write-Host "  $_" }
            if ($LASTEXITCODE -eq 0) { return $python }
        }
        Write-Host "[game_watcher] Python $version failed: trying the next one."
        if (Test-Path $venv) { Remove-Item -Recurse -Force $venv }
    }
    throw 'no Python of the py launcher could create Agent\.venv with Agent\requirements.txt (py -0 lists them)'
}

# Starts a script of Agent\ with the venv. The loop writes python\<id>.json when it ends.
function Start-Python($req, $config)
{
    $python = if ($config.python) { Resolve-Python $config.python } else { Get-Venv }
    $dir = Join-Path $game 'python'
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $script = Join-Path $root $req.script
    if (-not (Test-Path $script)) { throw "script not found: $($req.script)" }
    $arguments = @('-u', "`"$script`"") + @($req.args | Where-Object { $_ -ne $null } | ForEach-Object { "`"$_`"" })
    $mcc = (Get-Mcc).Process
    # 0 and not removed when it is closed: without a pid the script would take the only MCC open, which is the one of another checkout.
    $variables = @{ ARTEMIS_MCC_PID = $(if ($mcc) { "$($mcc.Id)" } else { '0' }) }
    if ($config.localAppData) { $variables.LOCALAPPDATA = $config.localAppData }
    $process = Invoke-WithEnvironment $variables {
        Start-Process -FilePath $python -ArgumentList $arguments -WorkingDirectory $root -NoNewWindow -PassThru `
            -RedirectStandardOutput (Join-Path $dir "$($req.id).out") -RedirectStandardError (Join-Path $dir "$($req.id).err")
    }
    # note: Reading Handle now keeps ExitCode readable after the process ends (Start-Process -PassThru).
    $null = $process.Handle
    $script:pythonRuns[$req.id] = $process
    Write-Json "python\$($req.id).json" @{ id = $req.id; pid = $process.Id; done = $false }
    $version = (& $python --version) 2>&1
    return "started $($req.script) (pid $($process.Id), $version)"
}

function Update-Python
{
    foreach ($id in @($script:pythonRuns.Keys))
    {
        $process = $script:pythonRuns[$id]
        if (-not $process.HasExited) { continue }
        Write-Json "python\$id.json" @{ id = $id; pid = $process.Id; done = $true; exit = $process.ExitCode }
        Write-Host "[game_watcher] $(Get-Date -Format HH:mm:ss) python $id ended (exit $($process.ExitCode))"
        $script:pythonRuns.Remove($id)
    }
}

# The MCC of this watcher (Process, or $null) and the ids of the others (Select-Mcc). The only search by process name.
function Get-Mcc
{
    $processes = @(Get-Process -Name $processName -ErrorAction SilentlyContinue | ForEach-Object {
        $path = $_.Path
        # .Path is null for a process Windows does not let us open: WMI may still give it.
        if (-not $path) { $path = (Get-CimInstance Win32_Process -Filter "ProcessId=$($_.Id)" -ErrorAction SilentlyContinue).ExecutablePath }
        [pscustomobject]@{ Id = $_.Id; Path = $path; StartTime = $_.StartTime; Source = $_ }
    })
    $found = Select-Mcc $processes $mccDir $script:mccIdentity
    $script:mccIdentity = $found.Identity
    if ($found.Process) { $found.Process = $found.Process.Source }
    return $found
}

# Said by deploy, launch and kill: an MCC without a readable path may be in the way, and nothing is done to it. Never throws: it is
# also said from the catch of the loop.
function Get-UnknownNote
{
    try
    {
        $unknown = (Get-Mcc).Unknown
        if ($unknown) { return "; MCC with an unreadable path left alone (pid $($unknown -join ', '))" }
    }
    catch { Write-Host "[game_watcher] ERROR: $($_.Exception.Message)" }
    return ''
}

# Throws when another running watcher owns this MCC folder.
function Assert-Free
{
    $benchFile = Join-Path $mccDir 'artemis_bench.txt'
    $benchText = if (Test-Path $benchFile) { Get-Content $benchFile -Raw } else { '' }
    $owner = Test-Owner $benchText $game
    if ($owner) { throw "$mccDir is in use by the game watcher of $owner (running): close it or set another mccDir in build\game\config.json" }
}

function Stop-Mcc
{
    $process = (Get-Mcc).Process
    if (-not $process) { return 'not running' }
    $script:killRequested = $true
    $process.CloseMainWindow() | Out-Null
    if (-not $process.WaitForExit(8000)) { Stop-Process -Id $process.Id -Force; $process.WaitForExit(10000) | Out-Null }
    Start-Sleep -Milliseconds 1500
    # The process is gone on purpose: the loop must not take it for a crash if a launch follows right away.
    $script:wasRunning = $false
    return 'closed'
}

# The DLL turns the bench on only if this file is next to it when MCC starts (BenchUIService::Initialize reads it once), so every
# start writes it, not only deploy (GW.1).
function Write-BenchFile { Set-Content -Path (Join-Path $mccDir 'artemis_bench.txt') -Value $game -NoNewline }

function Start-Mcc($config)
{
    if ((Get-Mcc).Process) { return 'already running' }
    # The files of Artemis are removed from Binaries\Win64 by hand to play online with EAC on (user, 2026-12-04): MCC would start
    # without Artemis and the bench would stay STALE, so launch refuses.
    if (-not (Test-Path (Join-Path $mccDir 'wtsapi32.dll'))) { throw 'wtsapi32.dll is not next to MCC (removed to play with EAC?): use deploy --launch' }
    Write-BenchFile
    $script:killRequested = $false
    $script:launchedAt = Get-Date
    if ($config.launchMode -eq 'exe')
    {
        # Direct start: steam_appid.txt keeps the exe from restarting itself through Steam (Steam must be running).
        Set-Content -Path (Join-Path $mccDir 'steam_appid.txt') -Value $appId -NoNewline
        $variables = @{}
        if ($config.localAppData) { $variables.LOCALAPPDATA = $config.localAppData }
        Invoke-WithEnvironment $variables { Start-Process -FilePath (Join-Path $mccDir "$processName.exe") -WorkingDirectory $mccDir }
        return 'started exe'
    }
    $url = if ($config.launchUrl) { $config.launchUrl } else { "steam://launch/$appId/dialog" }
    Start-Process $url
    return "opened $url"
}

# MCC closed by hand (the user, or a crash of nothing) also ends without a kill request, but then Artemis shuts down cleanly and
# its log ends with the stop of the main thread a moment ago: not a crash (the five 'crashes' of 2026-12-03 were all closes).
function Test-CleanExit
{
    $log = Join-Path $mccDir 'Artemis.txt'
    if (-not (Test-Path $log)) { return $false }
    $item = Get-Item $log
    if (((Get-Date) - $item.LastWriteTime).TotalSeconds -gt 30) { return $false }
    $tail = Get-Content $log -Tail 12
    return [bool]($tail | Where-Object { $_ -like '*`[MainThread`] INFO: Stopped.*' })
}

function Save-Crash
{
    $stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
    $dir = Join-Path $game "crashes\$stamp"
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $log = Join-Path $mccDir 'Artemis.txt'
    if (Test-Path $log) { Copy-Item $log (Join-Path $dir 'Artemis.txt') -Force }
    $state = Join-Path $game 'state.json'
    if (Test-Path $state) { Copy-Item $state (Join-Path $dir 'state.json') -Force }
    $since = if ($script:launchedAt) { $script:launchedAt } else { (Get-Date).AddHours(-1) }
    $places = @((Join-Path $env:LOCALAPPDATA 'MCC\Saved\Crashes'), (Join-Path $env:LOCALAPPDATA 'CrashDumps'), 'C:\CrashDumps',
        (Join-Path $env:LOCALAPPDATA 'MCC\Saved\Logs'), (Join-Path ($env:USERPROFILE) 'AppData\LocalLow\MCC\Temporary'))
    # After the folders of the user: of two files with one name, the one of this instance stays.
    if ($localAppData) { $places += 'MCC\Saved\Crashes', 'CrashDumps', 'MCC\Saved\Logs' | ForEach-Object { Join-Path $localAppData $_ } }
    $copied = @()
    foreach ($place in $places)
    {
        if (-not (Test-Path $place)) { continue }
        foreach ($file in Get-ChildItem $place -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $since -and $_.Length -lt 300MB })
        {
            Copy-Item $file.FullName (Join-Path $dir $file.Name) -Force
            $copied += $file.FullName
        }
    }
    $mcc = Get-Mcc
    $shared = [bool](@($mcc.Others).Count + @($mcc.Unknown).Count)
    Write-Json "crashes\$stamp\files.json" @{ copied = $copied; launchedAt = "$since"; shared = $shared }
    $script:crashes += 1
    $script:lastCrash = $stamp
    Write-Host "[game_watcher] $(Get-Date -Format HH:mm:ss) MCC ended without a kill request: saved crashes\$stamp ($($copied.Count) files)"
}

try { $config = Get-Config }
catch { Write-Host "[game_watcher] ERROR: $($_.Exception.Message)"; Read-Host 'Enter to close'; exit 1 }
$mccDir = $config.mccDir
$localAppData = $config.localAppData
$killRequested = $true
$launchedAt = $null
$crashes = 0
$lastCrash = $null
$mccIdentity = $null
$wasRunning = [bool](Get-Mcc).Process
$logTime = $null
$beat = 0
$pythonRuns = @{}
$libMissing = 0
$last = $null
if (Test-Path $request) { try { $last = (Get-Content $request -Raw | ConvertFrom-Json).id } catch { } }
Write-Host "[game_watcher] MCC: $mccDir"
Write-Host "[game_watcher] Watching $game. Leave this window open. Ctrl+C to stop."

while ($true)
{
    Start-Sleep -Milliseconds 500
    # A merge or an editor may remove a script for a moment while it writes it.
    $scriptNow = Get-Item $PSCommandPath -ErrorAction SilentlyContinue
    $libNow = Get-Item $lib -ErrorAction SilentlyContinue
    # A lib that stays away (a checkout from before it) is a change of the script: the reload decides.
    $libMissing = if ($libNow) { 0 } else { $libMissing + 1 }
    if (-not $scriptNow -or ($libMissing -gt 0 -and $libMissing -lt 20)) { continue }
    if ($scriptNow.LastWriteTime -ne $scriptTime -or $libNow.LastWriteTime -ne $libTime)
    {
        Write-Host '[game_watcher] Script changed: reloading.'
        & powershell -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath
        exit
    }
    # The catch answers the request of this iteration only, never a finished one.
    $req = $null
    try
    {
        $process = (Get-Mcc).Process
        if (Test-Crash $wasRunning $process $killRequested)
        {
            if (Test-CleanExit) { Write-Host "[game_watcher] $(Get-Date -Format HH:mm:ss) MCC closed cleanly (not by the watcher)" }
            else { Save-Crash }
        }
        $wasRunning = [bool]$process
        Update-Python

        $log = Join-Path $mccDir 'Artemis.txt'
        if (Test-Path $log)
        {
            $time = (Get-Item $log).LastWriteTime
            if ($time -ne $logTime) { Copy-Item $log (Join-Path $game 'Artemis.txt') -Force; $logTime = $time }
        }
        $beat += 1
        if ($beat % 2 -eq 0)
        {
            $loaded = [bool]($process -and $launchedAt -and $logTime -and $logTime -ge $launchedAt)
            Write-Json 'watcher.json' @{ heartbeat = (Get-Date).ToString('o'); mccRunning = [bool]$process; pid = $(if ($process) { $process.Id } else { 0 });
                launchedAt = "$launchedAt"; artemisLoaded = $loaded; crashes = $crashes; lastCrash = $lastCrash; mccDir = $mccDir;
                watcherPid = $PID; watcherStarted = $watcherStarted }
        }

        if (-not (Test-Path $request)) { continue }
        $req = Get-Content $request -Raw | ConvertFrom-Json
        if (-not $req.id -or $req.id -eq $last) { continue }
        $last = $req.id
        Write-Host "[game_watcher] $(Get-Date -Format HH:mm:ss) $($req.kind) ($($req.id))"
        $message = ''
        $config = Get-RequestConfig
        # Before anything that touches the MCC folder or closes MCC.
        if ($req.kind -in 'deploy', 'launch', 'kill') { Assert-Free }
        if ($req.kind -in 'deploy', 'launch', 'python') { Initialize-ArtemisFolder $config $env:LOCALAPPDATA }
        switch ($req.kind)
        {
            'deploy'
            {
                $message = 'MCC ' + (Stop-Mcc)
                $out = Join-Path $root 'build\x64\Release'
                Copy-Item (Join-Path $out 'wtsapi32.dll') $mccDir -Force
                if (Test-Path (Join-Path $out 'wtsapi32.pdb')) { Copy-Item (Join-Path $out 'wtsapi32.pdb') $mccDir -Force }
                Write-BenchFile
                # config.ini goes with them: without useAppData=1 the DLL reads no match configs ('have: none'). It is written
                # only when missing, in the format of SettingsService::SaveAppDataEnabled, so a choice made in Settings is kept.
                $ini = Join-Path $mccDir 'config.ini'
                if (-not (Test-Path $ini)) { Set-Content -Path $ini -Value "useAppData=1`n" -NoNewline; $message += '; config.ini restored' }
                $message += '; dll copied; ' + (Sync-Presets $config) + '; ' + (Sync-Clips $config)
                if ($req.launch) { $message += '; ' + (Start-Mcc $config) }
            }
            'launch' { $message = Start-Mcc $config }
            'kill' { $message = 'MCC ' + (Stop-Mcc) }
            'status' { $message = 'ok' }
            'presets' { $message = Sync-Presets $config }
            'python' { $message = Start-Python $req $config }
            'info'
            {
                # Settings of Artemis next to the DLL and the recorded match configs of the storage folder of this instance.
                $ini = Join-Path $mccDir 'config.ini'
                $iniText = if (Test-Path $ini) { (Get-Content $ini -Raw).Trim() } else { 'missing' }
                $library = Join-Path (Get-ArtemisFolder $config $env:LOCALAPPDATA) 'MatchConfigs'
                $configs = if (Test-Path $library) { (Get-ChildItem $library -File | ForEach-Object { $_.Name }) -join ', ' } else { 'folder missing' }
                $benchFile = Join-Path $mccDir 'artemis_bench.txt'
                $benchText = if (Test-Path $benchFile) { (Get-Content $benchFile -Raw).Trim() } else { 'missing' }
                $dll = Get-Item (Join-Path $mccDir 'wtsapi32.dll') -ErrorAction SilentlyContinue
                $dllText = if ($dll) { $dll.LastWriteTime.ToString('yyyy-MM-dd HH:mm') } else { 'missing' }
                $message = "wtsapi32.dll: $dllText | config.ini: $iniText | artemis_bench.txt: $benchText | $library : $configs"
            }
            default { throw "unknown request kind '$($req.kind)'" }
        }
        if ($req.kind -in 'deploy', 'launch', 'kill') { $message += Get-UnknownNote }
        Write-Json 'result.json' @{ id = $req.id; ok = $true; message = $message }
        Write-Host "[game_watcher] $message"
    }
    catch
    {
        Write-Host "[game_watcher] ERROR: $($_.Exception.Message)"
        if ($req -and $req.id)
        {
            $message = $_.Exception.Message
            if ($req.kind -in 'deploy', 'launch', 'kill') { $message += Get-UnknownNote }
            Write-Json 'result.json' @{ id = $req.id; ok = $false; message = $message }
        }
    }
}