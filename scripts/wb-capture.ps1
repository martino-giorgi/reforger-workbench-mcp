# Captures one Workbench window (default: the World Editor) into a PNG with PrintWindow.
# It reads the window's own content, never the screen: whatever covers the window is not captured.
#   wb-capture.ps1 -Out C:\tmp\shot.png [-Title "World Editor"]
param([Parameter(Mandatory = $true)][string]$Out, [string]$Title = "World Editor")

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public class EmcpCap {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint f);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct RECT { public int L, T, R, B; }
  public static string Text(IntPtr h) { var sb = new StringBuilder(512); GetWindowText(h, sb, 512); return sb.ToString(); }
  public static List<IntPtr> Top(uint pid) {
    var list = new List<IntPtr>();
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) list.Add(h); return true; }, IntPtr.Zero);
    return list;
  }
}
"@
[void][EmcpCap]::SetProcessDPIAware()

$target = [IntPtr]::Zero; $caption = ""
foreach ($proc in (Get-Process ArmaReforgerWorkbenchSteamDiag, ArmaReforgerWorkbenchSteam -ErrorAction SilentlyContinue)) {
  foreach ($h in [EmcpCap]::Top([uint32]$proc.Id)) {
    $t = [EmcpCap]::Text($h)
    if ($t -like "*$Title*") { $target = $h; $caption = $t; break }
  }
  if ($target -ne [IntPtr]::Zero) { break }
}
if ($target -eq [IntPtr]::Zero) { @{ ok = $false; error = "No Workbench window with '$Title' in its title" } | ConvertTo-Json -Compress; exit 0 }
if ([EmcpCap]::IsIconic($target)) { @{ ok = $false; error = "The window '$caption' is minimized: restore it first" } | ConvertTo-Json -Compress; exit 0 }

$r = New-Object EmcpCap+RECT
[void][EmcpCap]::GetWindowRect($target, [ref]$r)
$w = $r.R - $r.L; $h = $r.B - $r.T
$bmp = New-Object System.Drawing.Bitmap $w, $h
$g = [System.Drawing.Graphics]::FromImage($bmp)
$hdc = $g.GetHdc()
$printed = [EmcpCap]::PrintWindow($target, $hdc, 2)   # PW_RENDERFULLCONTENT
$g.ReleaseHdc($hdc); $g.Dispose()
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
@{ ok = [bool]$printed; path = $Out; width = $w; height = $h; window = $caption } | ConvertTo-Json -Compress
