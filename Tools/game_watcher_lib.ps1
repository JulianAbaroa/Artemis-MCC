# game_watcher_lib.ps1
# Decisions of the game watcher that take data and return data, so the tests load them without the watcher or MCC (O.1).
# Dot-sourced by game_watcher.ps1. No module state.

# Contract: true when both paths name the same folder. Whole normalized folders, never a text prefix (C:\MCC2 is not C:\MCC20).
# Limit: text only. A junction or a subst drive is not resolved, so mccDir must be the real path of the folder of the exe.
function Test-SameFolder($first, $second)
{
    $keys = foreach ($path in $first, $second) { [IO.Path]::GetFullPath("$path".Replace('/', '\')).TrimEnd('\') }
    return [string]::Equals($keys[0], $keys[1], [StringComparison]::OrdinalIgnoreCase)
}

# Contract: $processes are objects {Id, Path, StartTime} with the name of MCC. Process is ours (or $null), Others the ids of another folder,
# Unknown the ids without a path: those are nobody's, so they are never closed and their end is not a crash. Ours is the one whose exe is in
# $mccDir, or the one $remembered (the Identity of an earlier call) while its path cannot be read: a failed read is not an exit. A StartTime
# that reads different is another process with a reused id. Identity is what to remember for the next call.
function Select-Mcc($processes, $mccDir, $remembered)
{
    $mine = $null
    $identity = $null
    $unknown = @()
    $others = @()
    foreach ($process in $processes)
    {
        $known = $remembered -and $process.Id -eq $remembered.Id -and
            (-not $process.StartTime -or -not $remembered.StartTime -or $process.StartTime -eq $remembered.StartTime)
        if ($process.Path -and -not (Test-SameFolder (Split-Path -Parent $process.Path) $mccDir)) { $others += $process.Id }
        elseif (-not $process.Path -and -not $known) { $unknown += $process.Id }
        elseif (-not $mine)
        {
            $mine = $process
            $started = if ($process.StartTime) { $process.StartTime } elseif ($known) { $remembered.StartTime } else { $null }
            $identity = [pscustomobject]@{ Id = $process.Id; StartTime = $started }
        }
    }
    return [pscustomobject]@{ Process = $mine; Unknown = $unknown; Others = $others; Identity = $identity }
}

# Contract: true when the MCC seen before ($wasRunning) is gone without the watcher having closed it.
function Test-Crash($wasRunning, $process, $killRequested) { return [bool]($wasRunning -and -not $process -and -not $killRequested) }

# Contract: the object of config.json, empty without the file. A file that is not a JSON object throws: ignoring it would run another MCC.
function Read-Config($path)
{
    if (-not (Test-Path -LiteralPath $path)) { return [pscustomobject]@{} }
    try { $config = Get-Content -LiteralPath $path -Raw | ConvertFrom-Json }
    catch { throw "$path is not valid JSON: $($_.Exception.Message)" }
    if ($config -isnot [System.Management.Automation.PSCustomObject]) { throw "$path does not hold a JSON object" }
    return $config
}

# Contract: true when $path starts with a drive and a separator or is a UNC path ('\x' and 'C:x' depend on the current folder).
function Test-Absolute($path) { return "$path" -match '^([A-Za-z]:[\\/]|\\\\)' }

# Contract: the python.exe of the config key 'python'. Checked when a script is started, so a bad value blocks nothing else.
function Resolve-Python($path)
{
    if (-not (Test-Absolute $path) -or (Split-Path -Leaf "$path") -ne 'python.exe' -or -not (Test-Path -LiteralPath $path -PathType Leaf))
    {
        throw "python '$path' of build\game\config.json is not the absolute path of an existing python.exe"
    }
    return $path
}

# Contract: runs $action with the variables of this process set as in $variables ($null removes one) and puts them back afterwards, also when
# it throws. What the action starts inherits them.
function Invoke-WithEnvironment($variables, $action)
{
    $before = @{}
    try
    {
        foreach ($name in $variables.Keys)
        {
            $before[$name] = [Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name, $variables[$name])
        }
        & $action
    }
    finally
    {
        foreach ($name in $before.Keys) { [Environment]::SetEnvironmentVariable($name, $before[$name]) }
    }
}

# Contract: true when $path exists and is a junction or a link (the path itself is looked at, not where it leads).
function Test-Link($path)
{
    if (-not ([IO.Directory]::Exists($path) -or [IO.File]::Exists($path))) { return $false }
    return [bool]([IO.File]::GetAttributes($path) -band [IO.FileAttributes]::ReparsePoint)
}

# Contract: throws when a folder on the way from the drive root to $path (included) is a junction or a link: behind one, the folder of an
# instance may be the folder of the user. A subst drive is not detected.
function Assert-RealFolders($path)
{
    for ($step = $path; $step; $step = [IO.Path]::GetDirectoryName($step))
    {
        if (Test-Link $step) { throw "$step is a junction or a link: localAppData of build\game\config.json needs real folders" }
    }
}

# Contract: the storage folder of Artemis of this instance: <localAppData>\Artemis, or the one of the user when $config has no localAppData
# (no $config at all throws). With localAppData the watcher and what it starts write and delete there, so neither a folder on the way nor
# anything directly inside may be a junction or a link.
function Get-ArtemisFolder($config, $realLocalAppData)
{
    if ($null -eq $config) { throw 'no settings: the storage folder of Artemis is unknown' }
    if (-not $config.localAppData) { return [IO.Path]::Combine($realLocalAppData, 'Artemis') }
    $folder = [IO.Path]::Combine($config.localAppData, 'Artemis')
    Assert-RealFolders $folder
    if ([IO.Directory]::Exists($folder))
    {
        foreach ($child in Get-ChildItem -LiteralPath $folder -Force) { Assert-RealFolders $child.FullName }
    }
    return $folder
}

# Contract: copies the files (not the subfolders) of $source when $target does not exist; an existing $target is never touched. The copy goes
# to <target>.copying and is renamed at the end, so an interrupted one is not taken for finished: that folder, and only it, is replaced.
function Copy-MatchConfigs($source, $target)
{
    if ((Test-Path -LiteralPath $target) -or -not (Test-Path -LiteralPath $source -PathType Container)) { return }
    $temporary = "$target.copying"
    if ([IO.Directory]::Exists($temporary))
    {
        if ([IO.File]::GetAttributes($temporary) -band [IO.FileAttributes]::ReparsePoint) { throw "$temporary is a junction or a link: remove it" }
        foreach ($file in [IO.Directory]::GetFiles($temporary)) { [IO.File]::SetAttributes($file, [IO.FileAttributes]::Normal) }
        [IO.Directory]::Delete($temporary, $true)
    }
    $null = [IO.Directory]::CreateDirectory($temporary)
    foreach ($file in Get-ChildItem -LiteralPath $source -File -Force)
    {
        $copy = [IO.Path]::Combine($temporary, $file.Name)
        [IO.File]::Copy($file.FullName, $copy)
        # A read-only copy would stop the cleanup of an interrupted one.
        [IO.File]::SetAttributes($copy, [IO.FileAttributes]::Normal)
    }
    [IO.Directory]::Move($temporary, $target)
}

# Contract: before something of an instance with localAppData runs, its Artemis folder exists and has the match configs of the user.
function Initialize-ArtemisFolder($config, $realLocalAppData)
{
    if (-not $config.localAppData) { return }
    $folder = Get-ArtemisFolder $config $realLocalAppData
    $null = [IO.Directory]::CreateDirectory($folder)
    Copy-MatchConfigs ([IO.Path]::Combine($realLocalAppData, 'Artemis\MatchConfigs')) ([IO.Path]::Combine($folder, 'MatchConfigs'))
}

# Contract: the settings used, from config.json. steam mode starts the copy of Steam whatever mccDir says, so it only goes with $steamDir
# (not compared when it is $null or launchUrl says what to start), and a worktree, which has its own copy, needs mccDir and exe mode. An
# mccDir of the config holds the exe.
# localAppData, only with exe mode (Steam does not pass the environment), starts with a drive letter (no UNC, \\?\ or \\.\), goes through
# no junction or link, and is not the folder of the user nor inside its Artemis. A subst drive is not detected: as mccDir, give the real
# path. The links of the user's own Artemis folder are not followed either. An mccDir or localAppData key that is there holds a non-empty
# text.
function Resolve-Config($config, $isWorktree, $steamDir, $realLocalAppData = $env:LOCALAPPDATA)
{
    foreach ($key in 'mccDir', 'localAppData')
    {
        $property = $config.PSObject.Properties[$key]
        if ($property -and ($property.Value -isnot [string] -or -not $property.Value.Trim()))
        {
            throw "$key of build\game\config.json is empty or not a text: give a path or remove the key"
        }
    }
    $example = '{"mccDir": "...\\MCC\\Binaries\\Win64", "launchMode": "exe"}'
    $mccDir = $config.mccDir
    $mode = if ($config.launchMode) { $config.launchMode } else { 'steam' }
    if ($mode -notin 'steam', 'exe') { throw "launchMode '$mode' of build\game\config.json is not steam or exe" }
    if ($isWorktree -and (-not $mccDir -or $mode -ne 'exe'))
    {
        throw "this is a git worktree: build\game\config.json must name its own MCC instance and start its exe: $example"
    }
    $localAppData = $null
    if ($config.localAppData)
    {
        $bad = "localAppData '$($config.localAppData)' of build\game\config.json"
        if ($mode -ne 'exe') { throw "$bad needs launchMode exe: Steam does not pass it to MCC" }
        $drive = '^[A-Za-z]:[\\/]'
        if ($config.localAppData -notmatch $drive) { throw "$bad is not an absolute path that starts with a drive letter" }
        # GetFullPath turns a device name (C:\x\CON) into a \\.\ path.
        $localAppData = [IO.Path]::GetFullPath($config.localAppData.Replace('/', '\'))
        if ($localAppData -notmatch $drive) { throw "$bad is not an absolute path that starts with a drive letter" }
        $artemis = [IO.Path]::GetFullPath([IO.Path]::Combine($realLocalAppData, 'Artemis')) + '\'
        if ((Test-SameFolder $localAppData $realLocalAppData) -or ($localAppData.TrimEnd('\') + '\').StartsWith($artemis, [StringComparison]::OrdinalIgnoreCase))
        {
            throw "$bad is the folder of the user: an instance needs its own"
        }
        Assert-RealFolders $localAppData
    }
    if (-not $mccDir)
    {
        if (-not $steamDir) { throw 'MCC Binaries\Win64 not found. Put {"mccDir": "..."} in build\game\config.json.' }
        return [pscustomobject]@{ mccDir = $steamDir; launchMode = $mode; launchUrl = $config.launchUrl; localAppData = $localAppData; python = $config.python }
    }
    if ($mode -eq 'steam' -and $steamDir -and -not $config.launchUrl -and -not (Test-SameFolder $mccDir $steamDir))
    {
        throw "launchMode steam starts the MCC of Steam ($steamDir), not $mccDir of build\game\config.json: use launchMode exe"
    }
    if (-not (Test-Path -LiteralPath ([IO.Path]::Combine($mccDir, 'MCC-Win64-Shipping.exe')) -PathType Leaf))
    {
        throw "mccDir $mccDir of build\game\config.json has no MCC-Win64-Shipping.exe"
    }
    return [pscustomobject]@{ mccDir = $mccDir; launchMode = $mode; launchUrl = $config.launchUrl; localAppData = $localAppData; python = $config.python }
}

# Contract: $benchText is the content of artemis_bench.txt of an MCC folder (the build\game that last started it) and $game is ours.
# Returns that other folder while its watcher runs, else $null. Its watcher.json names the process (watcherPid, watcherStarted): while that
# one lives the folder is taken, however old the heartbeat (a busy watcher stops writing). Without those fields, or with a start time Windows
# does not give, taken means a heartbeat younger than 10 s.
function Test-Owner($benchText, $game)
{
    $other = "$benchText".Trim()
    if (-not $other) { return $null }
    $culture = [Globalization.CultureInfo]::InvariantCulture
    # The other watcher rewrites watcher.json every second: a read that fails is tried again before the file counts as broken.
    foreach ($attempt in 1..3)
    {
        try
        {
            if (Test-SameFolder $other $game) { return $null }
            $state = Get-Content -LiteralPath (Join-Path $other 'watcher.json') -Raw | ConvertFrom-Json
            if ($state.watcherPid -and $state.watcherStarted)
            {
                $process = Get-Process -Id $state.watcherPid -ErrorAction SilentlyContinue
                if (-not $process) { return $null }
                if ($process.StartTime)
                {
                    $started = [DateTimeOffset]::Parse($state.watcherStarted, $culture)
                    if ([Math]::Abs(([DateTimeOffset]$process.StartTime - $started).TotalSeconds) -le 1) { return $other }
                    return $null
                }
            }
            $beat = [DateTimeOffset]::Parse($state.heartbeat, $culture)
            if (([DateTimeOffset]::Now - $beat).TotalSeconds -lt 10) { return $other }
            return $null
        }
        catch { Start-Sleep -Milliseconds 100 }
    }
    return $null
}