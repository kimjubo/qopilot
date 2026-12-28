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
[IO.File]::WriteAllText("$d/config.txt", "who=5`nai=1`nsize=2`nspeak=1`nfollow=0`nroam=0`nchatty=0`n")
Remove-Item env:GITHUB_TOKEN,env:GH_TOKEN -ErrorAction SilentlyContinue
$env:COPILOT_PROVIDER_BASE_URL='http://127.0.0.1:8123/v1'; $env:COPILOT_MODEL='m'
$srv = Start-Process node srv.mjs -PassThru -NoNewWindow
"before: " + (Get-Command copilot -ErrorAction SilentlyContinue).Source
$p = Start-Process ./dist/Qopilot.exe -PassThru; Start-Sleep 5; Shot start
"== install while running"
if ($env:HOW -eq 'npm') { npm i -g @github/copilot 2>&1 | Select-Object -Last 2; npm prefix -g }
else { winget --version; winget install --id GitHub.Copilot -e --source winget --accept-package-agreements --accept-source-agreements --disable-interactivity 2>&1 | Select-Object -Last 6 }
"user PATH: " + ([Environment]::GetEnvironmentVariable('Path','User'))
Get-ChildItem "$env:LOCALAPPDATA/Microsoft/WinGet/Links","$env:APPDATA/npm" -ErrorAction SilentlyContinue | Select-Object -Expand FullName

function Time($n,$a,$in){ $c=(Get-Command copilot -ErrorAction SilentlyContinue).Source; $t=[Diagnostics.Stopwatch]::StartNew(); $r = $in | & $c @a 2>&1 | Out-String; "$n $($t.ElapsedMilliseconds)ms rc=$LASTEXITCODE " + $r.Trim().Substring(0,[Math]::Min(150,$r.Trim().Length)) }
$env:Path += ";$env:LOCALAPPDATA\GitHubCopilotCLI"
$args1 = '-s --stream on --reasoning-effort low --no-ask-user --no-color --no-custom-instructions --disable-builtin-mcps --available-tools= --deny-tool=shell --deny-tool=write --deny-tool=read --deny-tool=url --deny-tool=memory'.Split(' ')
Ask "hello" "real" 25
Get-Content srv.log -ErrorAction SilentlyContinue
Get-Content $d/speed.txt -Encoding utf8 -ErrorAction SilentlyContinue
Ask "again" "again" 10
Get-Content $d/speed.txt -Encoding utf8 -ErrorAction SilentlyContinue
Time "version" @('--version') ""
foreach($k in 1..2){ Time "mock" $args1 "hi" }
$b=$env:COPILOT_PROVIDER_BASE_URL; $m=$env:COPILOT_MODEL; Remove-Item env:COPILOT_PROVIDER_BASE_URL,env:COPILOT_MODEL
Time "nologin" $args1 "hi"; Time "nologin2" $args1 "hi"

Get-Content srv.log -ErrorAction SilentlyContinue
Get-Content $d/speed.txt,$d/error.txt -Encoding utf8 -ErrorAction SilentlyContinue
"alive=$(!$p.HasExited)"; Stop-Process $p; Start-Sleep 1
"== no login"
Remove-Item env:COPILOT_PROVIDER_BASE_URL,env:COPILOT_MODEL
$p = Start-Process ./dist/Qopilot.exe -PassThru; Start-Sleep 5; Ask "hello" "login" 15
[W]::Go(); [W]::Btn(2); Start-Sleep -m 80; [W]::Btn(4); Start-Sleep 5; Shot loginwin
[W]::Go(); [W]::Btn(2); Start-Sleep -m 1500; Shot hold; [W]::Btn(4); Start-Sleep 1; Shot hold2
Get-Content $d/speed.txt,$d/error.txt -Encoding utf8; "alive=$(!$p.HasExited)"
Stop-Process $srv,$p -ErrorAction SilentlyContinue
exit 0
