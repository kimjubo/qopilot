#!/bin/sh
cd "$(dirname "$0")"
bad=0
for f in m json sound chat pet animals; do "${JUBO:-jubo}" test src/$f.jubo || bad=1; done
exit $bad
