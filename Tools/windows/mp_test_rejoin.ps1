<#
Leaving, rejoining and pausing a multiplayer match, by script, on this one PC (Docs\Multiplayer\TESTING.md, the owner's
decisions of 2026-11-30): a host and one joining game, driven through their command inboxes.
  powershell -ExecutionPolicy Bypass -File Tools\windows\mp_test_rejoin.ps1 [-Map realmv3] [-Editor] [-Keep]
Needs Builds\Windows\SovereignRealms-Development (package.ps1 Development), or -Editor: the two games run from the
editor's binaries of this checkout (UnrealEditor.exe <project> -game). Only the two games it starts are touched.
What it checks, in order:
  leave     the joining player leaves (Leave the match): the host is told, the match goes on, their King is kept
  rejoin    it rejoins with the same address: its own side again
  pause     the host pauses: the joining game shows "Host paused the game"
  paused    it leaves while paused; the host resumes and pauses again while it is away; it rejoins into the paused match
  owner     another player (another token) with the address is refused; the original player still gets back in
  hostleave the host asks to leave (the question), says yes: both games are on the title, the joiner told why
-Keep leaves the two games running at the end. Exit code 0: every check passed. Screenshots: Saved\Screenshots\VL\mp_*.png.
Plain ASCII on purpose (Windows PowerShell 5.1 reads a script without a byte-order mark as ANSI).
#>
param(
    [string]$Map = 'realmv3',
    [switch]$Editor,
    [switch]$Keep
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_env.ps1"

if ($Editor) {
    $Exe = Join-Path (Get-VLEngineRoot) 'Engine\Binaries\Win64\UnrealEditor.exe'
    $Saved = $VLSaved
    $First = @("`"$VLProject`"", '-game')
} else {
    $App = Join-Path $VLRoot 'Builds\Windows\SovereignRealms-Development'
    $Exe = Join-Path $App 'SovereignRealms\Binaries\Win64\SovereignRealms.exe'
    $Saved = Join-Path $App 'SovereignRealms\Saved'
    $First = @()
}
if (-not (Test-Path -LiteralPath $Exe)) { Write-Host "no game at $Exe : run Tools\windows\package.ps1 Development first (or pass -Editor)"; exit 1 }
$Logs = Join-Path $Saved 'Logs'
New-Item -ItemType Directory -Force -Path $Logs | Out-Null
$Log = @{ host = (Join-Path $Logs 'mp_rejoin_host.log'); client = (Join-Path $Logs 'mp_rejoin_client.log') }
$Inbox = @{ host = (Join-Path $Saved 'VLRejoinHost.txt'); client = (Join-Path $Saved 'VLRejoinClient.txt') }
$Game = @{}
$script:Failed = 0

function Read-Text([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return '' }
    $fs = New-Object System.IO.FileStream($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
    try { return (New-Object System.IO.StreamReader($fs, [System.Text.Encoding]::UTF8)).ReadToEnd() } finally { $fs.Close() }
}
function Send([string]$Who, [string[]]$Lines) {
    $file = $Inbox[$Who]
    $tmp = "$file.tmp"
    [System.IO.File]::WriteAllText($tmp, (($Lines -join "`n") + "`n"), (New-Object System.Text.UTF8Encoding($false)))
    Move-Item -LiteralPath $tmp -Destination $file -Force
    $i = 0
    while ((Test-Path -LiteralPath $file) -and $i -lt 400) {
        if ($Game[$Who].HasExited) { throw "the $Who game exited (code $($Game[$Who].ExitCode)): see $($Log[$Who])" }
        $i++; Start-Sleep -Milliseconds 50
    }
    if (Test-Path -LiteralPath $file) { throw "the $Who game did not take its commands" }
}
function Count-Log([string]$Who, [string]$Pattern) {
    return ([regex]::Matches((Read-Text $Log[$Who]), $Pattern)).Count
}
function Wait-Count([string]$Who, [string]$Pattern, [int]$AtLeast, [int]$Seconds) {
    # waits until Pattern has appeared AtLeast times in that game's log
    $end = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $end) {
        if ($Game[$Who].HasExited) { throw "the $Who game exited (code $($Game[$Who].ExitCode)) while waiting for '$Pattern': see $($Log[$Who])" }
        if ((Count-Log $Who $Pattern) -ge $AtLeast) { return $true }
        Start-Sleep -Milliseconds 500
    }
    return $false
}
function Start-One([string]$Who, [int]$X, [string[]]$Last) {
    Remove-Item -LiteralPath $Inbox[$Who], $Log[$Who] -ErrorAction SilentlyContinue
    $a = $First + @('-windowed', '-ResX=960', '-ResY=540', "-WinX=$X", '-WinY=40', '-nosplash', '-unattended', '-nosound', '-FIXEDSEED',
        "-VLInbox=$(Split-Path -Leaf $Inbox[$Who])", "-abslog=`"$($Log[$Who])`"") + $Last
    $Game[$Who] = Start-Process -FilePath $Exe -ArgumentList $a -PassThru
}
function Report([string]$Name, [bool]$Ok, [string]$Note) {
    if (-not $Ok) { $script:Failed++ }
    Write-Host ("  {0,-9} {1}  {2}" -f $Name, $(if ($Ok) { 'PASS' } else { 'FAIL' }), $Note)
}
function Get-Line([string]$Who, [string]$Pattern) {
    $m = [regex]::Matches((Read-Text $Log[$Who]), $Pattern)
    if ($m.Count -eq 0) { return '' }
    return $m[$m.Count - 1].Value
}

$Back = 'multiplayer: back in the match under way'
$Rejoined = 'multiplayer: the other player has rejoined'
try {
    Write-Host "rejoin test on ${Map}: $Exe"
    Start-One 'host' 0 @("-VLHost=$Map")
    if (-not (Wait-Count 'host' 'IpNetDriver listening on port' 1 300)) { throw 'the host did not open its match' }
    Start-One 'client' 960 @('-VLJoin=127.0.0.1', '-VLPlayerId=rejoin-test-player-A')
    if (-not (Wait-Count 'host' 'LogSovereignRealms: match started on' 1 300)) { throw 'the match did not start' }
    [void](Wait-Count 'client' 'multiplayer: the match has started' 1 60)
    Start-Sleep -Seconds 3

    # ---- leave: the joining player leaves on purpose; the match goes on, their side kept
    Send 'client' @('vl.Leave')
    $told = Wait-Count 'host' 'the other player has left the match; their side is kept until the match ends' 1 30
    $offered = Wait-Count 'client' 'multiplayer: rejoin offered with 127.0.0.1:7777' 1 30
    Start-Sleep -Seconds 3
    Send 'host' @('vl.Net', 'vl.Shot mp_host_player_left ui')
    Start-Sleep -Seconds 2
    $net = Get-Line 'host' 'net: host[^\r\n]*'
    $going = $net -match 'match state 1,' -and $net -match 'rejoin pending 1'
    $kept = (Read-Text $Log.host) -match 'is kept standing for the other player''s return'
    Report 'leave' ($told -and $offered -and $going -and $kept -and -not ((Read-Text $Log.host) -match 'VICTORY')) "host told: $told; REJOIN offered: $offered; match goes on: $going ($net); played unit kept: $kept"

    # ---- rejoin: the same player, the same address
    Send 'client' @('vl.Join 127.0.0.1')
    $in = (Wait-Count 'host' $Rejoined 1 240) -and (Wait-Count 'client' $Back 1 120)
    $plays = Get-Line 'host' 'the player coming back plays [^\r\n]*'
    Report 'rejoin' $in "rejoined: $in; $plays"
    Start-Sleep -Seconds 4

    # ---- pause: the host pauses, the joining game shows the pause screen
    Send 'host' @('vl.NetPause 1')
    $paused = (Wait-Count 'host' 'multiplayer: the host paused the match' 1 20) -and (Wait-Count 'client' 'hud: Host paused the game' 1 20)
    Start-Sleep -Seconds 2
    Send 'client' @('vl.Net', 'vl.Shot mp_client_host_paused ui')
    Start-Sleep -Seconds 2
    $cnet = Get-Line 'client' 'net: joining game[^\r\n]*'
    Report 'pause' ($paused -and $cnet -match 'paused 1') "host paused, joining game shows 'Host paused the game': $paused ($cnet)"

    # ---- paused: leave while paused, the host resumes and pauses while they are away, rejoin into the paused match
    Send 'client' @('vl.Leave')
    $left2 = Wait-Count 'host' 'the other player has left the match; their side is kept' 2 30
    Send 'host' @('vl.NetPause 0', 'vl.NetPause 1')
    $away = Wait-Count 'host' 'the host paused the match \(the other player is away\)' 1 20
    Start-Sleep -Seconds 3
    Send 'client' @('vl.Join 127.0.0.1')
    $in2 = (Wait-Count 'host' $Rejoined 2 240) -and (Wait-Count 'client' $Back 2 120)
    $seen = Wait-Count 'client' 'hud: Host paused the game' 2 60
    Start-Sleep -Seconds 2
    Send 'client' @('vl.Net', 'vl.Shot mp_client_rejoined_paused ui')
    Start-Sleep -Seconds 2
    $cnet = Get-Line 'client' 'net: joining game[^\r\n]*'
    Report 'paused' ($left2 -and $away -and $in2 -and $seen -and $cnet -match 'paused 1') "left while paused: $left2; host paused while away: $away; rejoined: $in2; pause screen on arrival: $seen ($cnet)"
    Send 'host' @('vl.NetPause 0')
    [void](Wait-Count 'client' 'hud: the host resumed the game' 2 20)

    # ---- owner: another player with the address is refused; the original one still gets back in
    Send 'client' @('vl.Leave')
    [void](Wait-Count 'host' 'the other player has left the match; their side is kept' 3 30)
    Start-Sleep -Seconds 3
    Send 'client' @('vl.NetPlayerId rejoin-test-intruder', 'vl.Join 127.0.0.1')
    $refused = (Wait-Count 'host' 'another player\): That side belongs to the player who left the match' 1 60) -and
        (Wait-Count 'client' 'That side belongs to the player who left the match: only they can rejoin it' 1 60)
    Start-Sleep -Seconds 3
    Send 'client' @('vl.Shot mp_client_refused ui', 'vl.NetPlayerId rejoin-test-player-A', 'vl.Join 127.0.0.1')
    $in3 = (Wait-Count 'host' $Rejoined 3 240) -and (Wait-Count 'client' $Back 3 120)
    Report 'owner' ($refused -and $in3) "another token refused: $refused; the original player back in: $in3"
    Start-Sleep -Seconds 4

    # ---- hostleave: the question, then yes: both on the title, the joiner told
    Send 'host' @('vl.Menu leave')
    Start-Sleep -Seconds 1
    Send 'host' @('vl.Shot mp_host_leave_confirm ui')
    Start-Sleep -Seconds 2
    $asked = (Read-Text $Log.host) -match 'menu: asked to leave the match'
    Send 'host' @('vl.Menu yes')
    $ended = (Wait-Count 'host' 'multiplayer: the other player is told: The host ended the match' 1 20) -and
        (Wait-Count 'client' 'multiplayer: leaving the match: The host ended the match' 1 30)
    Start-Sleep -Seconds 8
    $ctext = Read-Text $Log.client
    $noRejoin = $ctext.LastIndexOf('multiplayer: rejoin offered') -lt $ctext.LastIndexOf('leaving the match: The host ended the match')
    Report 'hostleave' ($asked -and $ended -and $noRejoin) "asked first: $asked; both left, the joiner told 'The host ended the match': $ended; no REJOIN offered after: $noRejoin"

    if ($Keep) { Write-Host '  (-Keep: the two games are left running)'; exit $script:Failed }
    foreach ($w in 'client', 'host') { Send $w @('quit'); [void]$Game[$w].WaitForExit(30000) }
    foreach ($w in 'host', 'client') {
        if ((Read-Text $Log[$w]) -match 'Fatal error|Unhandled Exception|Ensure condition failed|Assertion failed') { Report 'clean' $false "the $w game's log has a crash or an ensure" }
    }
}
catch {
    Write-Host "  FAILED: $($_.Exception.Message)"
    $script:Failed++
}
finally {
    if (-not $Keep) {
        foreach ($w in 'host', 'client') { if ($Game[$w] -and -not $Game[$w].HasExited) { Stop-Process -Id $Game[$w].Id -Force -ErrorAction SilentlyContinue } }
    }
}
Write-Host $(if ($script:Failed -eq 0) { 'rejoin test: all checks passed' } else { "rejoin test: $script:Failed check(s) FAILED (logs: $($Log.host), $($Log.client))" })
exit $script:Failed
