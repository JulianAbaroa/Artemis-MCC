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

# Contract: the settings used, from config.json. steam mode starts the copy of Steam whatever mccDir says, so it only goes with $steamDir
# (not compared when it is $null or launchUrl says what to start), and a worktree, which has its own copy, needs mccDir and exe mode. An mccDir of the config holds the exe.
function Resolve-Config($config, $isWorktree, $steamDir)
{
    $example = '{"mccDir": "...\\MCC\\Binaries\\Win64", "launchMode": "exe"}'
    $mccDir = $config.mccDir
    $mode = if ($config.launchMode) { $config.launchMode } else { 'steam' }
    if ($mode -notin 'steam', 'exe') { throw "launchMode '$mode' of build\game\config.json is not steam or exe" }
    if ($isWorktree -and (-not $mccDir -or $mode -ne 'exe'))
    {
        throw "this is a git worktree: build\game\config.json must name its own MCC instance and start its exe: $example"
    }
    if (-not $mccDir)
    {
        if (-not $steamDir) { throw 'MCC Binaries\Win64 not found. Put {"mccDir": "..."} in build\game\config.json.' }
        return [pscustomobject]@{ mccDir = $steamDir; launchMode = $mode; launchUrl = $config.launchUrl }
    }
    if ($mode -eq 'steam' -and $steamDir -and -not $config.launchUrl -and -not (Test-SameFolder $mccDir $steamDir))
    {
        throw "launchMode steam starts the MCC of Steam ($steamDir), not $mccDir of build\game\config.json: use launchMode exe"
    }
    if (-not (Test-Path -LiteralPath ([IO.Path]::Combine($mccDir, 'MCC-Win64-Shipping.exe')) -PathType Leaf))
    {
        throw "mccDir $mccDir of build\game\config.json has no MCC-Win64-Shipping.exe"
    }
    return [pscustomobject]@{ mccDir = $mccDir; launchMode = $mode; launchUrl = $config.launchUrl }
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