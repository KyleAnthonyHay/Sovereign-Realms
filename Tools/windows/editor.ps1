<#
The editor on Windows:  powershell -ExecutionPolicy Bypass -File Tools\windows\editor.ps1 [open|quit|build|start|rebuild]
(or double-click Tools\windows\Editor.bat).
  open (the default)   build SovereignRealmsEditor if the editor is not running, then open the project in it
  quit [-Force]        save dirty packages, close the editor, wait until the process and the MCP port are gone
  build                build SovereignRealmsEditor (the editor must be closed); the log in Saved\build_editor.log
  start                open the project and wait for the editor's MCP server (port 8000) and the Python bridge
  rebuild              quit + build + start
The counterpart of Tools/mac/editor.sh. The engine: the installed release of the .uproject's EngineAssociation (5.9),
exactly, or $env:UE_ROOT for a comparison on another engine (Tools\windows\_env.ps1). An editor of another version
than the project's is not opened unless -AllowEngineMismatch is given: saving an asset from a newer editor makes it
unreadable to the project's own version (the Mac's).
"The editor" is the UnrealEditor.exe whose command line holds THIS checkout's .uproject and no -game: a game probe
in the editor binary (Tools\perf_game.py and friends) and an editor open on another project or worktree are never
closed or killed. quit stops, leaving the editor open, when the dirty packages could not be saved; -Force quits
anyway (unsaved work is lost).
(The process filter and the save check date from 4 Dec 2026 and were written on the Mac: not yet run on Windows.)
#>
param(
    [Parameter(Position = 0)][ValidateSet('open', 'quit', 'build', 'start', 'rebuild')][string]$Command = 'open',
    [switch]$AllowEngineMismatch,
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_env.ps1"

$UE = Get-VLEngineRoot
$Port = 8000

function Get-Editor {
    # this project's editor only: its command line names this .uproject (either kind of slash) and has no -game
    $project = $VLProject.Replace('/', '\')
    $found = @()
    foreach ($p in @(Get-CimInstance -ClassName Win32_Process -Filter "Name = 'UnrealEditor.exe'" -ErrorAction SilentlyContinue)) {
        if ([string]::IsNullOrEmpty($p.CommandLine)) { continue }
        $line = $p.CommandLine.Replace('/', '\')
        if ($line.IndexOf($project, [System.StringComparison]::OrdinalIgnoreCase) -lt 0) { continue }
        if ($p.CommandLine -match '(^|\s)-game(\s|$)') { continue }
        $proc = Get-Process -Id $p.ProcessId -ErrorAction SilentlyContinue
        if ($proc) { $found += $proc }
    }
    return , $found
}
function Test-Running { (Get-Editor).Count -gt 0 }
function Test-Listening {
    $client = New-Object System.Net.Sockets.TcpClient
    try {
        $wait = $client.BeginConnect('127.0.0.1', $Port, $null, $null)
        if (-not $wait.AsyncWaitHandle.WaitOne(300)) { return $false }
        $client.EndConnect($wait)
        return $true
    } catch { return $false } finally { $client.Close() }
}
function Invoke-Bridge([string]$Code, [int]$Seconds) {
    # run a line of Python in the open editor (Tools/ue_py.py); $true if it answered
    $py = Get-VLPython $UE
    New-Item -ItemType Directory -Force -Path $VLSaved | Out-Null
    $p = Start-Process -FilePath $py -ArgumentList @("`"$(Join-Path $VLRoot 'Tools\ue_py.py')`"", '-c', "`"$Code`"", "$Seconds") -NoNewWindow -Wait -PassThru -RedirectStandardOutput (Join-Path $VLSaved 'bridge.out')
    Remove-Item -LiteralPath (Join-Path $VLSaved 'bridge.out') -ErrorAction SilentlyContinue
    return ($p.ExitCode -eq 0)
}

function Stop-Editor {
    $mine = Get-Editor
    if ($mine.Count -eq 0) { Write-Host 'editor closed (this project''s editor was not open)'; return $true }
    $ids = @($mine | ForEach-Object { $_.Id })
    # unsaved packages put up a save dialog that blocks the quit: save them through the Python bridge first, and
    # carry on only when that worked (the snippet fails when the save does, or when the bridge does not answer)
    $saved = Invoke-Bridge 'import unreal; assert unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)' 60
    if (-not $saved) {
        if (-not $Force) {
            Write-Host "the editor (process $($ids -join ', ')) could not save its dirty packages (or its Python bridge did not answer): not quitting."
            Write-Host 'Save in the editor and run this again, or lose the unsaved work: editor.ps1 quit -Force'
            return $false
        }
        Write-Host 'warning: the dirty packages were not saved; quitting anyway (-Force)'
    }
    foreach ($p in $mine) { [void]$p.CloseMainWindow() }
    $i = 0
    while ($true) {
        $alive = @($ids | Where-Object { Get-Process -Id $_ -ErrorAction SilentlyContinue })
        if ($alive.Count -eq 0 -and -not (Test-Listening)) { break }
        $i++
        # only this project's editor is ever killed, and only its own crash reporter (a child of it)
        if ($i -eq 40) { foreach ($id in $alive) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue } }
        if ($i -gt 45) {
            Get-CimInstance -ClassName Win32_Process -Filter "Name LIKE 'CrashReportClient%'" -ErrorAction SilentlyContinue |
                Where-Object { $ids -contains $_.ParentProcessId } |
                ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
        }
        if ($i -gt 90) {
            if ($alive.Count -eq 0) { Write-Host "this project's editor is closed, but port $Port is still held by another process"; return $true }
            Write-Host 'editor did not quit'; return $false
        }
        Start-Sleep -Seconds 1
    }
    Write-Host 'editor closed'
    return $true
}

function Build-Editor {
    if (Test-Running) { Write-Host 'the editor is open: close it first (editor.ps1 quit), or use rebuild'; return $false }
    [void](Test-VLEngineMatches $UE)
    New-Item -ItemType Directory -Force -Path $VLSaved | Out-Null
    $log = Join-Path $VLSaved 'build_editor.log'
    Write-Host "building SovereignRealmsEditor with $UE (the log: Saved\build_editor.log) ..."
    $code = Invoke-VLLogged (Join-Path $UE 'Engine\Build\BatchFiles\Build.bat') @('SovereignRealmsEditor', 'Win64', 'Development', "-Project=`"$VLProject`"", '-WaitMutex') $log
    Get-Content -LiteralPath $log | Select-String -Pattern 'error|warning C|Result:|Total execution|unresolved external' | Select-Object -Last 40 | ForEach-Object { Write-Host $_.Line }
    return ($code -eq 0)
}

function Start-Editor {
    if (-not (Test-VLEngineMatches $UE) -and -not $AllowEngineMismatch) {
        Write-Host 'not opening the editor with another engine version (install the project''s, set UE_ROOT, or pass -AllowEngineMismatch and save nothing)'
        return $false
    }
    if (Test-Running) { Write-Host 'the editor is already open'; return $true }
    # a leftover crash reporter can hold the MCP port
    Get-Process -Name 'CrashReportClient*' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force -Path $VLSaved | Out-Null
    # (the editor idles at 3 fps while another window is in front: Editor Preferences > Performance > "Use less CPU when
    # in background". The scripted tools measure and record with the editor behind a terminal, so it is off for an editor
    # started here; for this session only, nothing is written to the settings.)
    $noThrottle = '-ini:EditorSettings:[/Script/UnrealEd.EditorPerformanceSettings]:bThrottleCPUWhenNotForeground=False'
    Start-Process -FilePath (Join-Path $UE 'Engine\Binaries\Win64\UnrealEditor.exe') -ArgumentList @("`"$VLProject`"", $noThrottle)
    Write-Host 'the editor is starting (the first start compiles shaders: several minutes) ...'
    $i = 0
    while (-not (Test-Listening)) {
        $i++
        if ($i -gt 900) { Write-Host "the editor's MCP server is not on port $Port yet (the editor may still be loading; the scripted tools need it)"; return $false }
        if ($i -gt 20 -and -not (Test-Running)) { Write-Host 'the editor closed while starting (see Saved\Logs\SovereignRealms.log)'; return $false }
        Start-Sleep -Seconds 1
    }
    # the port opens before the editor ticks: wait until the Python bridge (Content/Python/init_unreal.py) answers
    $j = 0
    while (-not (Invoke-Bridge "print('ok')" 15)) {
        Remove-Item -Path (Join-Path $VLSaved 'PyInbox\*.py') -ErrorAction SilentlyContinue
        $j++
        if ($j -gt 30) { Write-Host 'bridge did not answer'; return $false }
    }
    Write-Host ("editor up (port after {0}s, bridge after {1}s more)" -f $i, ($j * 15))
    return $true
}

$ok = $true
switch ($Command) {
    'quit' { $ok = Stop-Editor }
    'build' { $ok = Build-Editor }
    'start' { $ok = Start-Editor }
    'rebuild' { $ok = (Stop-Editor) -and (Build-Editor) -and (Start-Editor) }
    'open' {
        if (Test-Running) { Write-Host 'the editor is already open' }
        else { $ok = (Build-Editor) -and (Start-Editor) }
    }
}
if (-not $ok) { exit 1 }
exit 0
