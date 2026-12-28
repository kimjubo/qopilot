#!/bin/sh
# 리눅스에서 윈도우용 Qopilot.exe를 만든다. 필요: clang, lld, mingw-w64, Jubo 0.2.1
# 쓰는 법: ./build.sh        배포용
#          ./build.sh dev    시험용(가짜 서버 주소를 환경 변수로 받음)
set -e
cd "$(dirname "$0")"
JUBO=${JUBO:-jubo}
mkdir -p dist build
W=x86_64-w64-mingw32
DEF=; OUT=dist/Qopilot.exe
if [ "$1" = dev ]; then DEF=-DQOPILOT_DEV; OUT=build/Qopilot-dev.exe; fi
$W-gcc -O2 -Wall $DEF -c host/host.c -o build/host.o
$W-windres -I host host/app.rc -O coff -o build/res.o
# 묶기는 lld로 한다. GNU ld는 스레드별 저장소 주소를 재배치 표에 잘못 넣어서, 실제 윈도우에서 켜자마자 죽는다.
# Jubo는 clang 하나로 컴파일하고 묶는다. 윈도우용으로 돌리고, 마지막 묶기에 장치층을 끼운다.
cat > build/clang <<'S'
#!/bin/sh
case "$*" in
  --version) exec clang --version;;
  *.ll*) exec clang --target=x86_64-w64-mingw32 "$@" "$QO/build/host.o" "$QO/build/res.o" -fuse-ld=lld -static -s -mwindows \
    -Wl,--wrap=jubo_read_file -Wl,--wrap=jubo_write_file -Wl,--dynamicbase,--nxcompat,--high-entropy-va \
    -lwinhttp -lwinmm -lcrypt32 -lcomctl32 -lgdi32 -lole32 -lshell32 -ladvapi32 -luuid;;
  *) exec clang --target=x86_64-w64-mingw32 "$@";;
esac
S
chmod +x build/clang
QO=$PWD JUBO_CLANG=$PWD/build/clang JUBO_CACHE=$PWD/build/cache "$JUBO" build src/main.jubo --cpu x86-64-v2 -o $OUT
ls -l $OUT
python3 check.py $OUT
