# eden_shot.ps1 -- capture the running Eden window to a PNG.
#   .\tools\eden_shot.ps1 -Out shot_a.png      (relative to the test root)
param(
  [string] $Out = 'shot.png',
  [string] $Root = (Join-Path $env:APPDATA 'eden\sdmc\switch\heroofsparta_nx')
)
$p = Get-Process eden -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowTitle -like '*heroofsparta_nx*' } | Select-Object -First 1
if (-not $p) { 'Eden is not running'; exit 1 }
Add-Type -AssemblyName System.Drawing
if (-not ('EdenShot' -as [type])) {
  Add-Type @"
using System; using System.Runtime.InteropServices;
public class EdenShot {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  public struct RECT { public int L, T, R, B; }
}
"@
}
$h = $p.MainWindowHandle
[EdenShot]::ShowWindow($h, 9) | Out-Null
$r = New-Object EdenShot+RECT
[EdenShot]::GetWindowRect($h, [ref]$r) | Out-Null
$bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$dc = $g.GetHdc(); [EdenShot]::PrintWindow($h, $dc, 2) | Out-Null; $g.ReleaseHdc($dc)
$path = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $Root $Out }
$bmp.Save($path); $bmp.Dispose()
"capture: $path"
