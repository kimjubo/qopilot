New-Item -ItemType Directory -Force out | Out-Null
Add-Type -AssemblyName System.Windows.Forms,System.Drawing
Add-Type @'
using System; using System.Text; using System.Runtime.InteropServices; using System.Collections.Generic;
public class W {
 public delegate bool P(IntPtr h, IntPtr l);
 [DllImport("user32.dll")] public static extern bool EnumWindows(P p, IntPtr l);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 public struct R { public int l,t,r,b; }
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
 [DllImport("shell32.dll")] public static extern int SHQueryUserNotificationState(out int q);
 public static string List(uint pid) { var o = new StringBuilder(); EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h,out p); if(p==pid){ var s=new StringBuilder(99); GetClassName(h,s,99); R r; GetWindowRect(h,out r); o.AppendLine(s+" visible="+IsWindowVisible(h)+" "+r.l+","+r.t+" "+(r.r-r.l)+"x"+(r.b-r.t)); } return true;}, IntPtr.Zero); return o.ToString(); }
}
'@
function Shot($n) { $b=[System.Windows.Forms.Screen]::PrimaryScreen.Bounds; $m=New-Object Drawing.Bitmap $b.Width,$b.Height; $g=[Drawing.Graphics]::FromImage($m); $g.CopyFromScreen(0,0,0,0,$b.Size); $m.Save("$pwd/out/$n.png") }
$q=0; [W]::SHQueryUserNotificationState([ref]$q) | Out-Null; "notification state = $q"
"session " + (Get-Process -Id $PID).SessionId
Shot before
$p = Start-Process ./dist/Qopilot.exe -PassThru
foreach ($i in 1..6) { Start-Sleep 2; $p.Refresh(); "t=$($i*2) exited=$($p.HasExited) code=$($p.ExitCode) cpu=$($p.TotalProcessorTime)"; if (!$p.HasExited) { [W]::List($p.Id) }; Shot "s$i"; if ($p.HasExited) { break } }
$d="$env:LOCALAPPDATA/Qopilot"; Get-ChildItem $d -ErrorAction SilentlyContinue | Format-Table Name,Length
Get-Content $d/error.txt,$d/config.txt -ErrorAction SilentlyContinue
"--- events"
Get-WinEvent -FilterHashtable @{LogName='Application';StartTime=(Get-Date).AddMinutes(-3)} -ErrorAction SilentlyContinue | Where-Object { $_.ProviderName -match 'Application Error|SideBySide|Windows Error' } | Format-List ProviderName,Message
"--- defender"
Get-MpComputerStatus -ErrorAction SilentlyContinue | Format-List AMServiceEnabled,RealTimeProtectionEnabled,AntivirusSignatureVersion
$mp="$env:ProgramFiles/Windows Defender/MpCmdRun.exe"; if (Test-Path $mp) { & $mp -Scan -ScanType 3 -File "$pwd/dist/Qopilot.exe" -DisableRemediation }
exit 0
