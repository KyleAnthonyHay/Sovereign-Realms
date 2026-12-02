<#
Rebuild Haven Sound (L_HavenSound) end to end (the editor open, not in PIE):
  powershell -ExecutionPolicy Bypass -File Tools\windows\havensound_rebuild.ps1 [layout|blender|import|level]
  (no argument)  the plan + ground + sea + ponds in Blender, import them, the ground's levels of detail, the level
  layout         only the plan changed (things moved; no ground or hazard changed): havensound.json + the level, no import
  blender        only the Blender part (no editor needed): the meshes and the plan
  import         only the import of what Blender wrote, the levels of detail and the level
  level          only /Game/Maps/L_HavenSound from the havensound.json that is there
The route check (walking distances from each castle to its mines, harbour and cove, the proof that the five lands are apart) needs scipy: it is
measured with the tools' python first (Tools\.venv\Scripts\python.exe: numpy, scipy, pillow) and kept in havensound.json by
the Blender run. (No Mac counterpart yet: copy Tools/mac/realmv3_rebuild.sh the same way.) After the level is built its harbours are
dressed (Tools/ue/dress_harbours.py: finger piers, the plank walk, goods, the rowing boat).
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
        & $venv (Join-Path $VLRoot 'Tools\blender\havensound_layout.py') --check | Where-Object { $_ -notmatch '^havensound:' }
    }
}
if ($Mode -eq 'layout') {
    $log = Join-Path $VLSaved 'build_havensound_layout.log'
    [void](Invoke-VLLogged $blender @('-b', '--factory-startup', '--python', "`"$(Join-Path $VLRoot 'Tools\blender\havensound_layout.py')`"") $log)
    Get-Content -LiteralPath $log | Select-String -Pattern '^havensound|Traceback|Error' | ForEach-Object { Write-Host $_.Line }
}
if ($Mode -in '', 'blender') {
    $log = Join-Path $VLSaved 'build_havensound_terrain.log'
    [void](Invoke-VLLogged $blender @('-b', '--factory-startup', '--python', "`"$(Join-Path $VLRoot 'Tools\blender\assets\havensound_terrain.py')`"", '--', '--no-render') $log)
    Get-Content -LiteralPath $log | Select-String -Pattern '^havensound|^falls|^ramp|Traceback|Error' | ForEach-Object { Write-Host $_.Line }
    if ($Mode -eq 'blender') { exit 0 }
}
if ($Mode -in '', 'import') {
    $snippet = Join-Path $VLSaved 'havensound_import.py'
    @"
import json
ROOT = r'$root'
TILES = json.load(open(ROOT + '/SourceArt/Meshes/havensound_tiles.json'))
PARTS = ['meshes']; ONLY = TILES + [t + s for t in TILES for s in ('_L1', '_L2')] + ['SM_HavenSoundRamps', 'SM_HavenSoundSea', 'SM_HavenSoundPonds']
exec(open(ROOT + '/Tools/ue/import_assets.py').read())
"@ | Set-Content -LiteralPath $snippet -Encoding ascii
    Invoke-Editor $snippet 5400
    Remove-Item -LiteralPath $snippet -ErrorAction SilentlyContinue
    Invoke-Editor (Join-Path $VLRoot 'Tools\ue\havensound_lods.py') 3600      # the ground's further levels of detail
}
Invoke-Editor (Join-Path $VLRoot 'Tools\ue\build_havensound.py') 3600
Invoke-Editor (Join-Path $VLRoot 'Tools\ue\dress_harbours.py') 600                # the harbours' dressing (the level just built is the one open)
