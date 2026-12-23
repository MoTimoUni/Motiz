#!/bin/bash
# Alle Tests, danach die Oberflächentests noch einmal mit der Skalierung eines Surface (175 % und 200 %).
D="$(dirname "$0")"; r=0
bash "$D/test.sh" "$1" || r=1
scaled() { echo "== Skalierung $1"; NB_KEEP= NB_RUN="x$1" NB_JOBS=5 QT_SCALE_FACTOR=$1 bash "$D/test.sh" "test_ui(_more|_pen|_touch)?:"; }
export -f scaled
scaled 1.75 >/tmp/nb-s1 & a=$!
scaled 2 >/tmp/nb-s2 & b=$!
wait $a || r=1; wait $b || r=1
cat /tmp/nb-s1 /tmp/nb-s2
exit $r
