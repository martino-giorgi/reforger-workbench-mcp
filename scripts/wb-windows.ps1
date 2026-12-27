# Lists the top-level windows of the running Workbench process(es). Dialogs (native message boxes
# and Qt modal windows) are reported with their texts and buttons, read through UI Automation,
# and one of their buttons can be pressed. Output: one JSON document.
#
#   wb-windows.ps1                       list windows and dialogs
#   wb-windows.ps1 -Click OK             press the button "OK" of the first dialog that has it
#   wb-windows.ps1 -Click OK -Title Foo  ... only in dialogs whose title contains "Foo"
param([string]$Click = "", [string]$Title = "")

Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public class EmcpWin {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint cmd);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, StringBuilder l);
  public static string CtrlText(IntPtr h) { var sb = new StringBuilder(8192); SendMessage(h, 0x000D, (IntPtr)8190, sb); return sb.ToString(); }
  public static List<IntPtr> Children(IntPtr parent) {
    var list = new List<IntPtr>();
    EnumChildWindows(parent, (h, l) => { list.Add(h); return true; }, IntPtr.Zero);
    return list;
  }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  public static string Text(IntPtr h) { var sb = new StringBuilder(512); GetWindowText(h, sb, 512); return sb.ToString(); }
  public static string Class(IntPtr h) { var sb = new StringBuilder(256); GetClassName(h, sb, 256); return sb.ToString(); }
  public static bool Owned(IntPtr h) { return GetWindow(h, 4) != IntPtr.Zero; } // GW_OWNER
  public static List<IntPtr> Top(uint pid) {
    var list = new List<IntPtr>();
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) list.Add(h); return true; }, IntPtr.Zero);
    return list;
  }
}
"@

$A = [System.Windows.Automation.AutomationElement]
$CT = [System.Windows.Automation.ControlType]
$result = @{ processes = @(); windows = @(); dialogs = @(); clicked = $null }
$procs = Get-Process ArmaReforgerWorkbenchSteamDiag, ArmaReforgerWorkbenchSteam -ErrorAction SilentlyContinue
foreach ($proc in $procs) {
  $result.processes += @{ pid = $proc.Id; title = $proc.MainWindowTitle; responding = $proc.Responding; started = $proc.StartTime.ToString("s") }
  foreach ($h in [EmcpWin]::Top([uint32]$proc.Id)) {
    $class = [EmcpWin]::Class($h)
    $caption = [EmcpWin]::Text($h)
    $native = $class -eq '#32770'
    # A dialog is a native message box, or a titled Qt window owned by another window
    $isDialog = $native -or ([EmcpWin]::Owned($h) -and $caption -ne "" -and $class -like 'Qt*QWindow*' -and $class -notlike '*ToolSaveBits*' -and $class -notlike '*Popup*')
    if (-not $isDialog) {
      if ($caption -ne "") { $result.windows += @{ pid = $proc.Id; title = $caption; enabled = [EmcpWin]::IsWindowEnabled($h) } }
      continue
    }
    $texts = @(); $buttons = @()
    try {
      $el = $A::FromHandle($h)
      $all = $el.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
      foreach ($e in $all) {
        $name = $e.Current.Name; $type = $e.Current.ControlType
        if ($name -eq "") { continue }
        if ($type -eq $CT::Button) {
          $label = $name.Replace("&", "")
          $buttons += $label
          if ($Click -ne "" -and $null -eq $result.clicked -and $label -eq $Click -and ($Title -eq "" -or $caption -like "*$Title*")) {
            $pattern = $null
            if ($e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$pattern)) {
              $pattern.Invoke()
              $result.clicked = @{ dialog = $caption; button = $label }
            }
          }
        } elseif ($type -eq $CT::Text -or $type -eq $CT::Edit -or $type -eq $CT::Document -or $type -eq $CT::TreeItem -or $type -eq $CT::ListItem -or $type -eq $CT::DataItem -or $type -eq $CT::CheckBox) {
          if ($texts.Count -lt 40) { $texts += $name }
        }
      }
    } catch { $texts += "(UI Automation failed: $($_.Exception.Message))" }
    # Native message boxes (asserts, "Missing Addon"): UI Automation often returns nothing for
    # them while the process sits in the modal loop, the plain Win32 controls always answer.
    if ($native -and $buttons.Count -eq 0) {
      $texts = @()
      foreach ($c in [EmcpWin]::Children($h)) {
        if (-not [EmcpWin]::IsWindowVisible($c)) { continue }
        $cc = [EmcpWin]::Class($c); $ct = [EmcpWin]::CtrlText($c)
        if ($ct -eq "") { continue }
        if ($cc -eq "Button") {
          $label = $ct.Replace("&", "")
          $buttons += $label
          if ($Click -ne "" -and $null -eq $result.clicked -and $label -eq $Click -and ($Title -eq "" -or $caption -like "*$Title*")) {
            [void][EmcpWin]::PostMessage($c, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)   # BM_CLICK
            $result.clicked = @{ dialog = $caption; button = $label }
          }
        } else {
          # Keep the message, drop the native stack trace of an assert
          $keep = ($ct -split "?
" | Where-Object { $_.Trim() -ne "" -and $_ -notmatch 'addr:0x' }) -join " | "
          if ($keep.Length -gt 900) { $keep = $keep.Substring(0, 900) + "..." }
          $texts += $keep
        }
      }
    }
    # A window nobody can answer (no button) is not a dialog: Workbench shows such a
    # titled progress window while it reloads scripts or loads a world.
    if ($buttons.Count -eq 0) {
      $result.windows += @{ pid = $proc.Id; title = $caption; enabled = [EmcpWin]::IsWindowEnabled($h); busy = $true }
      continue
    }
    $result.dialogs += @{ pid = $proc.Id; title = $caption; native = [bool]$native; text = $texts; buttons = $buttons }
  }
}
$result | ConvertTo-Json -Depth 5 -Compress
