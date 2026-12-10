<#
Does the code compile with MSVC on this PC? A source-only compile in a temporary copy (Source\, Config\ and the
.uproject): the live project, its Binaries and an open editor are never touched (AGENTS.md, "Sync with dev" step 6).
  powershell -ExecutionPolicy Bypass -File Tools\windows\compile_check.ps1 [-Rev <commit>] [-EditorOnly | -GameOnly] [-NoUnity] [-Keep]
    (no -Rev)      the working tree as it is, uncommitted changes included
    -Rev <commit>  that commit's files (git archive): the candidate for dev, whatever is checked out or dirty
    -NoUnity       also proves every .cpp compiles on its own (-DisableUnity; slower)
    -Keep          leave the copy in place (its path is printed)
Both targets by default: SovereignRealmsEditor and SovereignRealms (the game), Win64 Development. The whole output of
each is in Saved\Logs\compile_check_<target>.log. Then Tools\check_stats.py (every troop, ship and building has its
Stats card). Exit code 0 only when every target compiled and that check passed.
This is the MSVC half of the gate before dev moves (AGENTS.md "Push to dev" step 3); the Clang half is
Tools/mac/compile_check.sh on the Mac. The copy goes under $env:VL_CHECK_TMP, else the system's temporary folder.
(Written on the Mac on 4 Dec 2026 as the mirror of compile_check.sh: not yet run on Windows.)
#>
param(
    [string]$Rev = '',
    [switch]$EditorOnly,
    [switch]$GameOnly,
    [switch]$NoUnity,
    [switch]$Keep
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_env.ps1"

$UE = Get-VLEngineRoot
[void](Test-VLEngineMatches $UE)
$targets = @('SovereignRealmsEditor', 'SovereignRealms')
if ($EditorOnly) { $targets = @('SovereignRealmsEditor') }
if ($GameOnly) { $targets = @('SovereignRealms') }

$base = $env:VL_CHECK_TMP
if ([string]::IsNullOrEmpty($base)) { $base = [System.IO.Path]::GetTempPath() }
$copy = Join-Path $base ('sr_compile_check.' + [System.Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force -Path $copy | Out-Null
$failed = @()
try {
    if ($Rev) {
        $sha = (& git -C $VLRoot rev-parse --verify --short "$Rev^{commit}" 2>$null)
        if ($LASTEXITCODE -ne 0 -or [string]::IsNullOrEmpty($sha)) { Write-Host "no such commit: $Rev"; exit 2 }
        $tar = Join-Path $copy 'src.tar'
        & git -C $VLRoot archive -o $tar $sha Source Config SovereignRealms.uproject
        if ($LASTEXITCODE -ne 0) { Write-Host "could not read the files of $sha"; exit 1 }
        # Relative paths from inside the copy: Git's GNU tar (first on PATH under Git Bash) takes 'C:\...' for a
        # remote host; Windows' own tar.exe is fine either way.
        Push-Location -LiteralPath $copy
        try { & tar -xf 'src.tar' } finally { Pop-Location }
        if ($LASTEXITCODE -ne 0) { Write-Host "could not unpack the files of $sha"; exit 1 }
        Remove-Item -LiteralPath $tar -Force
        $what = "commit $sha"
    } else {
        Copy-Item -LiteralPath (Join-Path $VLRoot 'Source') -Destination $copy -Recurse
        Copy-Item -LiteralPath (Join-Path $VLRoot 'Config') -Destination $copy -Recurse
        Copy-Item -LiteralPath $VLProject -Destination $copy
        $what = 'the working tree (' + (& git -C $VLRoot rev-parse --short HEAD 2>$null) + ', uncommitted changes included)'
    }
    $logs = Join-Path $VLSaved 'Logs'
    New-Item -ItemType Directory -Force -Path $logs | Out-Null
    $unity = ''
    if ($NoUnity) { $unity = ', no unity' }
    Write-Host ("compile check: {0}, Unreal Engine {1}, MSVC{2}" -f $what, (Get-VLEngineVersion $UE), $unity)
    $project = Join-Path $copy 'SovereignRealms.uproject'
    foreach ($t in $targets) {
        $log = Join-Path $logs "compile_check_$t.log"
        $buildArgs = @($t, 'Win64', 'Development', "-Project=`"$project`"")
        if ($NoUnity) { $buildArgs += '-DisableUnity' }
        $started = Get-Date
        $code = Invoke-VLLogged (Join-Path $UE 'Engine\Build\BatchFiles\Build.bat') $buildArgs $log
        Get-Content -LiteralPath $log | Select-String -Pattern 'error|Result:|Total execution|unresolved external' | Select-Object -Last 25 | ForEach-Object { Write-Host $_.Line }
        $seconds = [int]((Get-Date) - $started).TotalSeconds
        if ($code -eq 0) {
            Write-Host "${t}: ok ($seconds s; $log)"
        } else {
            Write-Host "${t}: FAILED (exit $code; $log)"
            $failed += $t
        }
    }
    # the Stats screen: a card and a picture for every troop, ship and building (Tools/check_stats.py, on the working
    # tree's files whatever -Rev is: a unit added without its card stops dev moving; README: Stats)
    try {
        & (Get-VLPython $UE) (Join-Path $VLRoot 'Tools\check_stats.py')
        if ($LASTEXITCODE -ne 0) { $failed += 'stats' }
    } catch { Write-Host "stats check: not run ($_)" }
} finally {
    if ($Keep) { Write-Host "the copy is kept: $copy" }
    else { Remove-Item -LiteralPath $copy -Recurse -Force -ErrorAction SilentlyContinue }
}
if ($failed.Count -gt 0) { Write-Host ("compile check FAILED: " + ($failed -join ' ')); exit 1 }
Write-Host "compile check passed: $what"
exit 0
