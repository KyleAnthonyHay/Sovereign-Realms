<#
The maps' sky-view pictures for the New Game cards, taken again in one command:
  powershell -ExecutionPolicy Bypass -File Tools\windows\map_thumbnails.ps1 [-Maps realmv2,islands] [-Size 1024] [-NoImport]

For each map of the table (Source/SovereignRealms/VLMaps.cpp; the Test entries are skipped, they show their level's
picture) it opens the level in the game (the editor binary with -game: the editor target must be built, the
project's editor need not be closed), frames the whole ground from straight above with no interface and no fog of
war (vl.MapView; a preview, kind "preview": the level opened as a preview and its showcase view, `vl.Preview shot`),
takes a screenshot (vl.Shot), cuts the middle square out, scales it to -Size and writes
  SourceArt/UI/MapThumbs/T_MapThumb_<key>.png
then imports them as /Game/Voxel/UI/MapThumbs/T_MapThumb_<key> (Tools/ue/import_map_thumbs.py): through the open
editor's Python bridge when an editor is running, else in a headless editor. /Game/Voxel is always cooked, so the
packaged game has them. Commit the .png and the .uasset files.
  -Maps      only these keys (comma separated); default: every map
  -Size      the picture's side in pixels (default 1024, 2026-12-10: sharp in the menus' enlarged map view; it was 512)
  -NoImport  write the .png files only
  -ImportOnly  take no pictures: import the .png files already in SourceArt\UI\MapThumbs (those of -Maps, or all)
Plain ASCII on purpose (Windows PowerShell 5.1 reads a script without a byte-order mark as ANSI).
#>
param(
    [string[]]$Maps = @(),
    [int]$Size = 1024,
    [switch]$NoImport,
    [switch]$ImportOnly
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\_env.ps1"
Add-Type -AssemblyName System.Drawing

if (Test-Path -LiteralPath 'C:\Dev\ThermalWatchdog\OVERHEAT.flag') { Write-Host 'the PC is overheating (C:\Dev\ThermalWatchdog\OVERHEAT.flag): not now'; exit 1 }
$UE = Get-VLEngineRoot
$Editor = Join-Path $UE 'Engine\Binaries\Win64\UnrealEditor.exe'
$EditorCmd = Join-Path $UE 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$Maps = @($Maps | ForEach-Object { $_.Split(',') } | Where-Object { $_.Trim() } | ForEach-Object { $_.Trim().ToLower() })
$OutDir = Join-Path $VLRoot 'SourceArt\UI\MapThumbs'
$Shots = Join-Path $VLSaved 'Screenshots\VL'
$Log = Join-Path $VLSaved 'Logs\map_thumbnails.log'
$InboxName = 'VLThumbCommands.txt'                     # (its own inbox: another game started from this folder keeps its own)
$Inbox = Join-Path $VLSaved $InboxName
New-Item -ItemType Directory -Force -Path $OutDir, $Shots, (Split-Path $Log) | Out-Null

function Read-Log {
    if (-not (Test-Path -LiteralPath $Log)) { return '' }
    $fs = New-Object System.IO.FileStream($Log, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
    try { return (New-Object System.IO.StreamReader($fs, [System.Text.Encoding]::UTF8)).ReadToEnd() } finally { $fs.Close() }
}
function Wait-Log([string]$Pattern, [int]$From, [int]$TimeoutSeconds) {
    # waits for $Pattern in the log after character $From; returns the log
    $end = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $end) {
        if ($script:Game.HasExited) { throw "the game exited (code $($script:Game.ExitCode)) while waiting for '$Pattern': see $Log" }
        $text = Read-Log
        if ($text.Length -gt $From -and $text.Substring($From) -match $Pattern) { return $text }
        Start-Sleep -Milliseconds 500
    }
    throw "'$Pattern' did not appear in $Log within $TimeoutSeconds s"
}
function Send-Commands([string[]]$Lines, [int]$TimeoutSeconds = 120) {
    # hands lines to the game's command inbox and waits until it has taken them
    $tmp = "$Inbox.tmp"
    [System.IO.File]::WriteAllText($tmp, (($Lines -join "`n") + "`n"), (New-Object System.Text.UTF8Encoding($false)))
    Move-Item -LiteralPath $tmp -Destination $Inbox -Force
    $end = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Test-Path -LiteralPath $Inbox) -and (Get-Date) -lt $end) {
        if ($script:Game.HasExited) { throw "the game exited (code $($script:Game.ExitCode)): see $Log" }
        Start-Sleep -Milliseconds 200
    }
    if (Test-Path -LiteralPath $Inbox) { Remove-Item -LiteralPath $Inbox -ErrorAction SilentlyContinue; throw 'the game did not take the commands' }
}
function Save-Thumb([string]$Shot, [string]$Dest) {
    # the middle square of the screenshot, scaled to $Size
    $src = [System.Drawing.Image]::FromFile($Shot)
    try {
        $side = [Math]::Min($src.Width, $src.Height)
        $crop = New-Object System.Drawing.Rectangle ([int](($src.Width - $side) / 2)), ([int](($src.Height - $side) / 2)), $side, $side
        $dst = New-Object System.Drawing.Bitmap $Size, $Size
        $g = [System.Drawing.Graphics]::FromImage($dst)
        try {
            $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
            $attr = New-Object System.Drawing.Imaging.ImageAttributes
            $attr.SetWrapMode([System.Drawing.Drawing2D.WrapMode]::TileFlipXY)     # (no dark fringe at the edges)
            $g.DrawImage($src, (New-Object System.Drawing.Rectangle 0, 0, $Size, $Size), $crop.X, $crop.Y, $crop.Width, $crop.Height, [System.Drawing.GraphicsUnit]::Pixel, $attr)
        } finally { $g.Dispose() }
        $dst.Save($Dest, [System.Drawing.Imaging.ImageFormat]::Png)
        $dst.Dispose()
    } finally { $src.Dispose() }
}

# ---- the game: the first level, the map table read from it, then each map in turn
$done = @()
if ($ImportOnly) {
    $done = @(Get-ChildItem -LiteralPath $OutDir -Filter 'T_MapThumb_*.png' | ForEach-Object { $_.BaseName.Substring(11).ToLower() } |
        Where-Object { $Maps.Count -eq 0 -or $Maps -contains $_ })
}
else {
$Res = [Math]::Max(1000, $Size)              # (the window: the picture's own size, so it is not scaled up)
$common = @('-game', '-windowed', "-ResX=$Res", "-ResY=$Res", '-nosplash', '-unattended', '-nosound', "-abslog=`"$Log`"", "-VLInbox=$InboxName")
Remove-Item -LiteralPath $Inbox, $Log -ErrorAction SilentlyContinue
Write-Host 'starting the game (the editor binary, -game) ...'
$script:Game = Start-Process -FilePath $Editor -ArgumentList (@("`"$VLProject`"", '/Game/Maps/L_RealmV3') + $common) -PassThru
try {
    [void](Wait-Log 'LogSovereignRealms' 0 600)
    Send-Commands @('vl.Maps') 600
    $text = Wait-Log 'map 0: ' 0 60
    $table = @()
    foreach ($m in [regex]::Matches($text, 'map (\d+): (\S+) (\S+) (\S+) "([^"]*)"')) {
        $table += [pscustomobject]@{ Index = [int]$m.Groups[1].Value; Key = $m.Groups[2].Value; Kind = $m.Groups[3].Value; Path = $m.Groups[4].Value; Name = $m.Groups[5].Value }
    }
    $table = @($table | Sort-Object Index -Unique)
    $todo = @($table | Where-Object { $_.Kind -ne 'test' -and ($Maps.Count -eq 0 -or $Maps -contains $_.Key) })
    foreach ($k in $Maps) { if (-not ($table | Where-Object { $_.Key -eq $k })) { Write-Host "  no map '$k' in the table (VLMaps.cpp)" } }
    Write-Host ("maps: " + (($todo | ForEach-Object { "$($_.Key) ($($_.Name))" }) -join ', '))
    foreach ($map in $todo) {
        Write-Host "  $($map.Key): opening $($map.Path) ..."
        $from = (Read-Log).Length
        $preview = ($map.Kind -eq 'preview')
        Send-Commands @("open $($map.Path)$(if ($preview) { '?Preview=1?game=/Script/SovereignRealms.VLGameMode' })")
        [void](Wait-Log ('LoadMap\(' + [regex]::Escape($map.Path)) $from 600)
        Start-Sleep -Seconds 4
        Send-Commands @('vl.Maps') 600                 # (the level ticks: its game mode reads the inbox again)
        Start-Sleep -Seconds 6                         # (the shore, the grid, the first frames)
        $from = (Read-Log).Length
        # (the map as it was built: the day and night cycle off (it starts mid morning: low sun, long shadows), noon held
        # as well; as the pictures taken before the cycle were)
        if ($preview) {
            Send-Commands @('vl.DayNight 0', 'vl.Time noon scale 0', 'vl.Preview shot')
            [void](Wait-Log 'preview: ' $from 60)
        } else {
            Send-Commands @('vl.DayNight 0', 'vl.Time noon scale 0', 'vl.MapView')
            [void](Wait-Log 'mapview: ' $from 60)
        }
        Start-Sleep -Seconds 8                         # (textures and far meshes stream in; the clouds puff away)
        $name = "mapthumb_$($map.Key)"
        $png = Join-Path $Shots "$name.png"
        Remove-Item -LiteralPath $png -ErrorAction SilentlyContinue
        Send-Commands @("vl.Shot $name")
        $i = 0
        while (-not (Test-Path -LiteralPath $png) -and $i -lt 100) { $i++; Start-Sleep -Milliseconds 200 }
        Start-Sleep -Milliseconds 500
        if (-not (Test-Path -LiteralPath $png)) { Write-Host "  $($map.Key): no screenshot"; continue }
        $dest = Join-Path $OutDir "T_MapThumb_$($map.Key).png"
        Save-Thumb $png $dest
        Write-Host "  $($map.Key): $dest"
        $done += $map.Key
    }
} finally {
    if ($script:Game -and -not $script:Game.HasExited) {
        try { Send-Commands @('quit') 20 } catch {}
        if (-not $script:Game.WaitForExit(30000)) { Stop-Process -Id $script:Game.Id -Force -ErrorAction SilentlyContinue }
    }
    Get-Process -Name 'CrashReportClient*' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
}
}
if ($done.Count -eq 0) { Write-Host 'no pictures'; exit 1 }

# ---- the import
if ($NoImport) { Write-Host "pictures written ($($done -join ', ')); not imported (-NoImport)"; exit 0 }
$script = Join-Path $VLSaved 'import_map_thumbs_run.py'
$body = Get-Content -Raw -LiteralPath (Join-Path $VLRoot 'Tools\ue\import_map_thumbs.py')
[System.IO.File]::WriteAllText($script, ("import os`nos.environ['VL_MAP_THUMBS'] = '" + ($done -join ',') + "'`n" + $body), (New-Object System.Text.UTF8Encoding($false)))
$imported = $false
if (@(Get-Process -Name 'UnrealEditor' -ErrorAction SilentlyContinue).Count -gt 0) {
    Write-Host 'importing through the open editor (Tools/ue_py.py) ...'
    $py = Get-VLPython $UE
    & $py (Join-Path $VLRoot 'Tools\ue_py.py') $script 180
    $imported = ($LASTEXITCODE -eq 0)
    if (-not $imported) { Write-Host 'the open editor did not answer (is Tools/ue_py_bridge.py running in it?): importing headless instead' }
}
if (-not $imported) {
    Write-Host 'importing in a headless editor ...'
    $ilog = Join-Path $VLSaved 'Logs\map_thumbnails_import.log'
    $code = Invoke-VLLogged $EditorCmd @("`"$VLProject`"", '-run=pythonscript', "-script=`"$script`"", '-unattended', '-nosplash', '-nullrhi', "-abslog=`"$ilog`"") "$ilog.out"
    $text = if (Test-Path -LiteralPath $ilog) { Get-Content -Raw -LiteralPath $ilog } else { '' }
    foreach ($m in [regex]::Matches($text, '(imported|FAILED) /Game[^\r\n]*|FAILED [^\r\n]*|map thumbs: [^\r\n]*')) { Write-Host "  $($m.Value)" }
    $imported = ($text -match 'map thumbs: \d+ imported')
    if (-not $imported) { Write-Host "the import did not finish (exit $code): see $ilog"; exit 1 }
}
Remove-Item -LiteralPath $script -ErrorAction SilentlyContinue
Write-Host "done: $($done -join ', ') (commit SourceArt\UI\MapThumbs and Content\Voxel\UI\MapThumbs)"
