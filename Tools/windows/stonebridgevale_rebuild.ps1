<#
Rebuild Stonebridge Vale (L_StonebridgeVale) end to end (the editor open, not in PIE):
  powershell -ExecutionPolicy Bypass -File Tools\windows\stonebridgevale_rebuild.ps1 [layout|blender|import|level]
  (no argument)  the plan, the bridge + ground + water + sea + barriers in Blender, import them, the ground's levels
                 of detail, the level
  layout         only the plan changed (things moved; no ground or hazard changed): stonebridgevale.json + the level
  blender        only the plan and the Blender part (no editor needed): the plan's files and the meshes
  import         only the import of what Blender wrote, the levels of detail and the level
  level          only /Game/Maps/L_StonebridgeVale from the stonebridgevale.json that is there
The plan is made with the tools' python (Tools\.venv\Scripts\python.exe: numpy, scipy for the balance report, pillow
for --debug); the terrain script in Blender reads what it wrote. Written from realmv3_rebuild.ps1.
#>
param([Parameter(Position = 0)][ValidateSet('', 'layout', 'blender', 'import', 'level')][string]$Mode = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_env.ps1"

$blender = Get-VLBlender
$py = Get-VLPython (Get-VLEngineRoot)
$venv = Join-Path $VLRoot 'Tools\.venv\Scripts\python.exe'
$uePy = Join-Path $VLRoot 'Tools\ue_py.py'
$root = $VLRoot -replace '\\', '/'
if (-not (Test-Path -LiteralPath $venv)) { $venv = $py }

function Invoke-Editor([string]$Script, [int]$Seconds) {
    # run a Python file in the open editor; its last line is the report
    & $py $uePy $Script $Seconds | Select-Object -Last 1
}

if ($Mode -in '', 'layout', 'blender') {
    & $venv (Join-Path $VLRoot 'Tools\blender\stonebridgevale_layout.py') --balance
}
if ($Mode -in '', 'blender') {
    $log = Join-Path $VLSaved 'build_stone_bridge.log'
    [void](Invoke-VLLogged $blender @('-b', '--factory-startup', '--python', "`"$(Join-Path $VLRoot 'Tools\blender\assets\stone_bridge.py')`"", '--', '--no-render') $log)
    Get-Content -LiteralPath $log | Select-String -Pattern '^SM_StoneBridge|^SM_NeutralBanner|Traceback|Error' | ForEach-Object { Write-Host $_.Line }
    $log = Join-Path $VLSaved 'build_stonebridgevale_terrain.log'
    [void](Invoke-VLLogged $blender @('-b', '--factory-startup', '--python', "`"$(Join-Path $VLRoot 'Tools\blender\assets\stonebridgevale_terrain.py')`"", '--', '--no-render') $log)
    Get-Content -LiteralPath $log | Select-String -Pattern '^stonebridgevale|^barrier|^the fall|Traceback|Error' | ForEach-Object { Write-Host $_.Line }
    if ($Mode -eq 'blender') { exit 0 }
}
if ($Mode -in '', 'import') {
    $snippet = Join-Path $VLSaved 'stonebridgevale_import.py'
    @"
import json
ROOT = r'$root'
TILES = json.load(open(ROOT + '/SourceArt/Meshes/stonebridgevale_tiles.json'))
PARTS = ['meshes']; ONLY = TILES + [t + s for t in TILES for s in ('_L1', '_L2')] + ['SM_StonebridgeWater', 'SM_StonebridgeSea', 'SM_StonebridgeBarrier', 'SM_StoneBridge', 'SM_NeutralBanner']
exec(open(ROOT + '/Tools/ue/import_assets.py').read())
"@ | Set-Content -LiteralPath $snippet -Encoding ascii
    Invoke-Editor $snippet 5400
    Remove-Item -LiteralPath $snippet -ErrorAction SilentlyContinue
    Invoke-Editor (Join-Path $VLRoot 'Tools\ue\stonebridgevale_lods.py') 3600      # the ground's further levels of detail
}
Invoke-Editor (Join-Path $VLRoot 'Tools\ue\build_stonebridgevale.py') 3600
