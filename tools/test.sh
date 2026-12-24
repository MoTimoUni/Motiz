#!/bin/bash
# Führt alle Testfunktionen parallel aus, jede in einem eigenen Prozess.
# Aufruf: tools/test.sh [Filter]     (Filter z. B. "test_pdf" oder "test_ui:lasso")
# Umgebung: V=1 zeigt Messwerte, NB_JOBS=Anzahl gleichzeitig, NB_KEEP=Ordner für Bilder,
#           NB_MONKEYS=Anzahl Zufallsläufe, NB_SEED=erster davon, NB_TIMEOUT=Sekunden je Test
WORK="${NB_WORK:-$HOME/notizblatt}"
export LOGS="$WORK/testlogs${NB_RUN:+-$NB_RUN}"
rm -rf "$LOGS"; mkdir -p "$LOGS"
# Bildschirm so groß wie beim Surface Pro (2880 x 1920)
echo '{"screens":[{"name":"surface","x":0,"y":0,"width":2880,"height":1920,"logicalDpi":96,"logicalBaseDpi":96,"dpr":1}]}' >"$LOGS/screen.json"
# Pfad ohne Laufwerk: Am Doppelpunkt trennt Qt die Angaben. MSYS2 soll nichts daran umschreiben.
cd "$WORK"; export MSYS2_ENV_CONV_EXCL=QT_QPA_PLATFORM
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-offscreen:configfile=${LOGS#"$WORK"/}/screen.json}"
list() {
  for t in "$WORK"/build/test_*; do
    [ -x "$t" ] && [ -f "$t" ] || continue
    for f in $("$t" -functions 2>/dev/null | tr -d '()\r'); do echo "$(basename "$t" .exe):$f"; done
  done | grep -E "${1:-.}"
}
run() {
  local t="${1%%:*}" f="${1##*:}" log="$LOGS/$1.log"
  if timeout ${NB_TIMEOUT:-200} "$WORK_BIN/$t" "$f" >"$log" 2>&1; then echo "ok   $1"; else echo "FAIL $1 ($?)"; fi
}
export -f run; export WORK_BIN="$WORK/build"
# je Prozess rund 250 MB, höchstens 6
JOBS=$(awk '/MemAvailable/{n=int($2/1024/250)-2; print (n>6 ? 6 : (n<1 ? 1 : n))}' /proc/meminfo); JOBS="${JOBS:-2}"
list "$1" | xargs -P "${NB_JOBS:-$JOBS}" -I{} bash -c 'run {}' 2>/dev/null | sort >"$LOGS/summary"
grep -c '^ok' "$LOGS/summary" | sed 's/$/ bestanden/'
[ -s "$LOGS/summary" ] || { echo "Es lief kein einziger Test."; exit 1; }
[ -n "$V" ] && cat "$LOGS"/*.log | grep -E 'QINFO|QWARN' | head -60
if grep -q FAIL "$LOGS/summary"; then
  grep FAIL "$LOGS/summary"
  for l in $(grep FAIL "$LOGS/summary" | awk '{print $2}'); do echo "--- $l"; grep -vE '^PASS|^Config|^\*\*\*|^Totals' "$LOGS/$l.log" | tail -${N:-14}; done
  exit 1
fi
