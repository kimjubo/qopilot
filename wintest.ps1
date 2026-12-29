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

function Ask($t,$n,$w=7){ [W]::Go(); [W]::Btn(2);[W]::Btn(4);Start-Sleep -m 60;[W]::Btn(2);[W]::Btn(4); Start-Sleep 1; [System.Windows.Forms.SendKeys]::SendWait($t); Start-Sleep -m 300; [System.Windows.Forms.SendKeys]::SendWait("{ENTER}"); foreach($i in 1..$w){ Start-Sleep 1; Shot "$n$i" } }

$d="$env:LOCALAPPDATA/Qopilot"; New-Item -ItemType Directory -Force $d | Out-Null
Add-Type -AssemblyName System.Security
$k=[Security.Cryptography.ProtectedData]::Protect([Text.Encoding]::UTF8.GetBytes($env:TOKEN),$null,'CurrentUser')
$good=(Get-FileHash dist/Qopilot.exe -Algorithm SHA256).Hash
function Case($name,$ref,$token) {
 "=== $name"
 $dir="$pwd/run-$name"; New-Item -ItemType Directory $dir | Out-Null; Copy-Item old.exe "$dir/Qopilot.exe"
 [IO.File]::WriteAllText("$d/config.txt","who=5`nai=0`nsize=1`nspeak=0`nfollow=0`nroam=0`nchatty=0`n")
 if ($token) { [IO.File]::WriteAllBytes("$d/github.key",$k) } else { Remove-Item "$d/github.key" -ErrorAction SilentlyContinue }
 $env:QOPILOT_REF=$ref
 $p=Start-Process "$dir/Qopilot.exe" -PassThru; Start-Sleep 19; Shot "$name-1"
 if ($token) {
  [W]::Go(); Start-Sleep -m 100; [W]::Btn(2); Start-Sleep -m 80; [W]::Btn(4)
  foreach($i in 1..14){ Start-Sleep -m 700; $p.Refresh(); if ($i -in 2,6,10,14) { Shot "$name-c$i" } }
 }
 $p.Refresh(); "old alive=$(!$p.HasExited)"
 "hash is new=$((Get-FileHash "$dir/Qopilot.exe" -Algorithm SHA256).Hash -eq $good) is old=$((Get-FileHash "$dir/Qopilot.exe" -Algorithm SHA256).Hash -eq (Get-FileHash old.exe -Algorithm SHA256).Hash)"
 Get-ChildItem $dir | ForEach-Object { "$($_.Name) $($_.Length)" }
 $r=@(Get-Process Qopilot -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "*run-$name*" }); "running=$($r.Count) " + ($r | ForEach-Object { "pid $($_.Id) v$($_.FileVersion)" })
 [W]::Key(17,$false);[W]::Key(18,$false);[W]::Key(81,$false);[W]::Key(81,$true);[W]::Key(18,$true);[W]::Key(17,$true); Start-Sleep 2; Shot "$name-hot"
 Get-Content "$d/config.txt" | Select-String 'git|update'
 Get-Content "$d/error.txt" -Encoding utf8
 $r | Stop-Process; Start-Sleep 1
}
if ($env:HOW -eq 'npm') { Case 'good' 'wintest' $true; Case 'notoken' 'wintest' $false }
else { Case 'crash' '8ffca78d2c38160e93f29b349cf0f24d65f50d04' $true; Case 'hash' '4ae06ebd9bd999057394ba537ed74ba5ed74af59' $true; Case 'good' 'wintest' $true }
exit 0
