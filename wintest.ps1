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
 [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,int x,int y,int d,IntPtr e);
 [DllImport("user32.dll")] public static extern void keybd_event(byte k,byte s,uint f,IntPtr e);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string c,string n);
 public static void Key(byte k,bool up){ keybd_event(k,0,up?2u:0u,IntPtr.Zero); }
 public static void Go(){ R r; GetWindowRect(FindWindow("QopilotPet","Qopilot"),out r); SetCursorPos((r.l+r.r)/2, r.t+(r.b-r.t)*3/4); }
 public static void Btn(uint f){ mouse_event(f,0,0,0,IntPtr.Zero); }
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
if (!$p.HasExited) {
 "== click"; [W]::Go(); Start-Sleep -m 200; [W]::Btn(2); [W]::Btn(4); Start-Sleep 1; Shot click; [W]::List($p.Id)
 "== drag"; Start-Sleep 3; [W]::Go(); [W]::Btn(2); foreach($i in 1..15){ [W]::SetCursorPos(300+$i*20,200); Start-Sleep -m 30 }; Shot drag; [W]::List($p.Id); [W]::Btn(4); Start-Sleep 3
 "== double"; [W]::Go(); [W]::Btn(2);[W]::Btn(4);Start-Sleep -m 60;[W]::Btn(2);[W]::Btn(4); Start-Sleep 1; [System.Windows.Forms.SendKeys]::SendWait("dance"); Start-Sleep -m 300; Shot ask; [W]::List($p.Id); [System.Windows.Forms.SendKeys]::SendWait("{ENTER}"); Start-Sleep 2; Shot answer
 "== menu"; Start-Sleep 1; [W]::Go(); [W]::Btn(8); [W]::Btn(16); Start-Sleep 1; Shot menu; [W]::List($p.Id); [W]::Key(27,$false); [W]::Key(27,$true); Start-Sleep 1
 "== hotkey"; [W]::Key(17,$false);[W]::Key(18,$false);[W]::Key(81,$false);[W]::Key(81,$true);[W]::Key(18,$true);[W]::Key(17,$true); Start-Sleep 2; Shot hotkey; [W]::List($p.Id)
 $p.Refresh(); "alive=$(!$p.HasExited) cpu=$($p.TotalProcessorTime)"
 "== second"; $z = Start-Process ./dist/Qopilot.exe -PassThru; Start-Sleep 2; "second exited=$($z.HasExited) code=$($z.ExitCode)"
}
$d="$env:LOCALAPPDATA/Qopilot"; Get-ChildItem $d -ErrorAction SilentlyContinue | Format-Table Name,Length
Get-Content $d/error.txt,$d/config.txt -ErrorAction SilentlyContinue
"--- events"
Get-WinEvent -FilterHashtable @{LogName='Application';StartTime=(Get-Date).AddMinutes(-3)} -ErrorAction SilentlyContinue | Where-Object { $_.ProviderName -match 'Application Error|SideBySide|Windows Error' } | Format-List ProviderName,Message
"--- defender"
Get-MpComputerStatus -ErrorAction SilentlyContinue | Format-List AMServiceEnabled,RealTimeProtectionEnabled,AntivirusSignatureVersion
$mp="$env:ProgramFiles/Windows Defender/MpCmdRun.exe"; if (Test-Path $mp) { & $mp -Scan -ScanType 3 -File "$pwd/dist/Qopilot.exe" -DisableRemediation }
exit 0
