# Runs FluidNinja LIVE demo levels in the editor binary with -game, one after another, takes a picture of each window
# and keeps each level's log (Docs/UE59/FLUIDNINJA.md, milestone 1: is LIVE-2 sound on UE 5.9?).
#   powershell -NoProfile -ExecutionPolicy Bypass -File Tools\ninja\fnl_level_check.ps1 -Project C:\Dev\FNL59-Test\FluidNinjaLive.uproject -Out C:\Dev\FNL59-Test\Saved\M1 [-Levels a,b] [-Seconds 70]
# A level is /Game/FluidNinjaLive/Levels/<name> (a name may have a folder: Misc/Water_Sparse_Sea_Ship).
param(
    [Parameter(Mandatory=$true)][string]$Project,
    [Parameter(Mandatory=$true)][string]$Out,
    [string[]]$Levels = @('_Starter/Tutorial01_Basics', 'Fire_Smoke_Explosive', 'Sand_Destructibles', 'Water_Sparse_River', 'Water_Dense_Creek1', 'Water_Sparse_Sea_Quiet', 'Misc/Water_Sparse_Sea_Ship', 'Misc/Destructibles_as_Points_WorldAligned'),
    [int]$Seconds = 70,
    [string]$Engine = 'C:\Program Files\Epic Games\UE_5.9',
    [string]$Extra = ''
)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class FnlWin {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
}
'@
$Levels = @($Levels | ForEach-Object { $_ -split ',' } | Where-Object { $_ })      # (-File hands "a,b" over as one string)
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$flag = 'C:\Dev\ThermalWatchdog\OVERHEAT.flag'
foreach ($lv in $Levels) {
    if (Test-Path $flag) { Write-Host "OVERHEAT flag: stopping"; exit 3 }
    $name = ($lv -replace '[\/]', '_')
    $log = Join-Path $Out "$name.log"
    $args = @("`"$Project`"", "/Game/FluidNinjaLive/Levels/$lv", '-game', '-windowed', '-ResX=1280', '-ResY=720', '-nosplash', '-unattended', '-nosound', "-abslog=`"$log`"")
    if ($Extra) { $args += $Extra.Split(' ') }
    $p = Start-Process -FilePath "$Engine\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $args -PassThru
    $shots = @([int]($Seconds * 0.6), $Seconds)
    $t0 = Get-Date
    $n = 0
    foreach ($at in $shots) {
        while (((Get-Date) - $t0).TotalSeconds -lt $at -and -not $p.HasExited) { Start-Sleep -Milliseconds 500 }
        if ($p.HasExited) { break }
        $p.Refresh()
        $h = $p.MainWindowHandle
        if ($h -ne [IntPtr]::Zero) {
            $r = New-Object FnlWin+RECT
            [void][FnlWin]::GetClientRect($h, [ref]$r)
            $w = [Math]::Max($r.R - $r.L, 16); $hh = [Math]::Max($r.B - $r.T, 16)
            $bmp = New-Object System.Drawing.Bitmap $w, $hh
            $g = [System.Drawing.Graphics]::FromImage($bmp)
            $dc = $g.GetHdc()
            [void][FnlWin]::PrintWindow($h, $dc, 3)      # PW_CLIENTONLY | PW_RENDERFULLCONTENT
            $g.ReleaseHdc($dc); $g.Dispose()
            $n++
            $bmp.Save((Join-Path $Out "${name}_$n.png"), [System.Drawing.Imaging.ImageFormat]::Png)
            $bmp.Dispose()
        }
    }
    $crashed = $p.HasExited
    if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
    Start-Sleep -Seconds 3
    $err = 0; $warn = 0
    if (Test-Path $log) {
        $err = (Select-String -Path $log -Pattern 'Error:' -SimpleMatch | Measure-Object).Count
        $warn = (Select-String -Path $log -Pattern 'Warning:' -SimpleMatch | Measure-Object).Count
    }
    Write-Host ("{0}: exitedEarly={1} shots={2} errors={3} warnings={4}" -f $lv, $crashed, $n, $err, $warn)
}
