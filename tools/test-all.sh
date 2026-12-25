#!/bin/bash
# Alle Tests, danach die Oberflächentests noch einmal mit der Skalierung eines Surface (175 %, 180 % und 200 %).
D="$(dirname "$0")"; r=0
bash "$D/test.sh" "$1" || r=1
scaled() { echo "== Skalierung $1"; NB_KEEP= NB_RUN="x$1" QT_SCALE_FACTOR=$1 bash "$D/test.sh" "test_ui(_more|_pen|_touch|_text|_find|_size)?:"; }
# nacheinander, damit es auch auf dem Surface neben anderen Programmen in den Speicher passt
for s in 1.75 1.8 2; do scaled $s || r=1; done
exit $r
