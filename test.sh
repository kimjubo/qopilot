#!/bin/sh
cd "$(dirname "$0")"
bad=0
for f in m json sound chat pet animals soul speech update; do "${JUBO:-jubo}" test src/$f.jubo || bad=1; done
"${JUBO:-jubo}" run src/edge.jubo || bad=1
exit $bad
