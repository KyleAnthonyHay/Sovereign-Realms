<#
Rebuild the Sundered Isles (L_SunderedIsles) end to end (the editor open, not in PIE):
  powershell -ExecutionPolicy Bypass -File Tools\windows\sunderedisles_rebuild.ps1 [layout|blender|import|level]
  (no argument)  the plan + ground + sea + barriers in Blender, import them, the ground's levels of detail, the level
  layout         only the plan changed (things moved; no ground or hazard changed): sunderedisles.json + the level, no import
  blender        only the Blender part (no editor needed): the meshes and the plan
  import         only the import of what Blender wrote, the levels of detail and the level
  level          only /Game/Maps/L_SunderedIsles from the sunderedisles.json that is there
The route check (walking distances from each castle down to its harbour, the proof that the three lands are apart) needs scipy: it is
measured with the tools' python first (Tools\.venv\Scripts\python.exe: numpy, scipy, pillow) and kept in sunderedisles.json by
the Blender run. (No Mac counterpart yet: copy Tools/mac/realmv3_rebuild.sh the same way.)
#>
param([Parameter(Position = 0)][ValidateSet('', 'layout', 'blender', 'import', 'level')][string]$Mode = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_env.ps1"

$blender = Get-VLBlender
$py = Get-VLPython (Get-VLEngineRoot)
$venv = Join-Path $VLRoot 'Tools\.venv\Scripts\python.exe'
$uePy = Join-Path $VLRoot 'Tools\ue_py.py'
$root = $VLRoot -replace '\\', '/'

function Invoke-Editor([string]$Script, [int]$Seconds) {
    # run a Python file in the open editor; its last line is the report
    & $py $uePy $Script $Seconds | Select-Object -Last 1
}

if ($Mode -in '', 'layout', 'blender') {
    if (Test-Path -LiteralPath $venv) {
        & $venv (Join-Path $VLRoot 'Tools\blender\sunderedisles_layout.py') --check | Where-Object { $_ -notmatch '^sunderedisles:' }
    }
}
if ($Mode -eq 'layout') {
    $log = Join-Path $VLSaved 'build_sunderedisles_layout.log'
    [void](Invoke-VLLogged $blender @('-b', '--factory-startup', '--python', "`"$(Join-Path $VLRoot 'Tools\blender\sunderedisles_layout.py')`"") $log)
    Get-Content -LiteralPath $log | Select-String -Pattern '^sunderedisles|Traceback|Error' | ForEach-Object { Write-Host $_.Line }
}
if ($Mode -in '', 'blender') {
    $log = Join-Path $VLSaved 'build_sunderedisles_terrain.log'
    [void](Invoke-VLLogged $blender @('-b', '--factory-startup', '--python', "`"$(Join-Path $VLRoot 'Tools\blender\assets\sunderedisles_terrain.py')`"", '--', '--no-render') $log)
    Get-Content -LiteralPath $log | Select-String -Pattern '^sunderedisles|^barrier|^falls|Traceback|Error' | ForEach-Object { Write-Host $_.Line }
    if ($Mode -eq 'blender') { exit 0 }
}
if ($Mode -in '', 'import') {
    $snippet = Join-Path $VLSaved 'sunderedisles_import.py'
    @"
import json
ROOT = r'$root'
TILES = json.load(open(ROOT + '/SourceArt/Meshes/sunderedisles_tiles.json'))
PARTS = ['meshes']; ONLY = TILES + [t + s for t in TILES for s in ('_L1', '_L2')] + ['SM_SunderedIslesRamps', 'SM_SunderedIslesSea', 'SM_SunderedIslesFalls', 'SM_SunderedIslesBarrier']
exec(open(ROOT + '/Tools/ue/import_assets.py').read())
"@ | Set-Content -LiteralPath $snippet -Encoding ascii
    Invoke-Editor $snippet 5400
    Remove-Item -LiteralPath $snippet -ErrorAction SilentlyContinue
    Invoke-Editor (Join-Path $VLRoot 'Tools\ue\sunderedisles_lods.py') 3600      # the ground's further levels of detail
}
Invoke-Editor (Join-Path $VLRoot 'Tools\ue\build_sunderedisles.py') 3600
