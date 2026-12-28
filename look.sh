#!/bin/sh
# 개발용 미리보기. 결과는 $1/sheet.png
J=${JUBO:-jubo}
"$J" run "$(dirname "$0")/src/look.jubo" "$1" "${2:-240}" && montage "$1"/[0-4][0-3].ppm -tile 4x5 -geometry +2+2 "$1/sheet.png"
