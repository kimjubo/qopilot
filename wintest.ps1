New-Item -ItemType Directory -Force out | Out-Null
$c="${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64\cdb.exe"
"cdb $(Test-Path $c)"
& $c -g -G -c ".lastevent; r; ? qopilot; dq qopilot+6450c L1; ~*k 12; dq @rcx L4; dq rsp L30; !teb; lm; u @rip-30 @rip+8; q" (Resolve-Path ./dist/Qopilot.exe).Path
exit 0
