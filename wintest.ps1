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
$good=(Get-FileHash dist/Qopilot.exe -Algorithm SHA256).Hash
$r=Invoke-WebRequest https://api.github.com/repos/kimjubo/qopilot/contents/dist/update.txt -Headers @{Accept='application/vnd.github.raw+json'} -SkipHttpErrorCheck; "anonymous api $($r.StatusCode)"
$n=if ($env:HOW -eq 'npm') {'v120'} else {'v130'}
"=== $n token in env: $([bool]$env:TOKEN)"
$dir="$pwd/run"; New-Item -ItemType Directory $dir | Out-Null; Copy-Item "$n.exe" "$dir/Qopilot.exe"
[IO.File]::WriteAllText("$d/config.txt","who=5`nai=0`nsize=1`nspeak=0`nfollow=0`nroam=0`nchatty=0`n")
$p=Start-Process "$dir/Qopilot.exe" -PassThru; Start-Sleep 20; Shot 'a'
[W]::Go(); Start-Sleep -m 100; [W]::Btn(2); Start-Sleep -m 80; [W]::Btn(4)
Start-Sleep 11; Shot 'b'; $p.Refresh(); "old alive=$(!$p.HasExited)"
"hash is 1.3.1=$((Get-FileHash "$dir/Qopilot.exe" -Algorithm SHA256).Hash -eq $good)"
Get-Process Qopilot -ErrorAction SilentlyContinue | ForEach-Object { "running v$($_.FileVersion)" }
Get-Content "$d/error.txt" -Encoding utf8; Get-ChildItem $d | ForEach-Object Name
exit 0
