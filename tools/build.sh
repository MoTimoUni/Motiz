#!/bin/bash
# Baut Notizblatt. Quellen werden ins Linux-Dateisystem gespiegelt, weil /mnt/c langsam ist.
# Aufruf: tools/build.sh [Ziel ...]
set -eo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${NB_WORK:-$HOME/notizblatt}"
mkdir -p "$WORK/src"
# Nach Inhalt vergleichen und keine Zeitstempel übernehmen: sonst gilt eine Datei, die während eines laufenden Baus
# geändert wurde, beim nächsten Mal als schon übersetzt.
rsync -rlpD --checksum --delete --exclude .git --exclude paket --exclude build-windows "$SRC/" "$WORK/src/"
[ -f "$WORK/build/build.ninja" ] || cmake -G Ninja -S "$WORK/src" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
# Auf Geräten mit wenig Speicher nicht alles gleichzeitig übersetzen (je Compiler rund 1 GB) und den Bau
# einsperren: Wird es trotzdem eng, bricht nur er ab und nicht ein anderes offenes Programm.
FREI=$(awk '/MemAvailable/{print int($2/1024)}' /proc/meminfo)
JOBS=$(( (FREI - 400) / 1000 )); KERNE=$(nproc)
[ "$JOBS" -gt "$KERNE" ] && JOBS=$KERNE; [ "$JOBS" -lt 1 ] && JOBS=1
JOBS="${NB_JOBS:-$JOBS}"
LIMIT=()
if systemd-run --user --scope -q true 2>/dev/null; then
  LIMIT=(systemd-run --user --scope -q -p MemoryMax=$(( FREI > 1500 ? FREI - 300 : 1200 ))M -p MemorySwapMax=2G nice -n 10)
fi
if "${LIMIT[@]}" cmake --build "$WORK/build" -- -j "$JOBS" "${@:-all}" >"$WORK/build.log" 2>&1; then
  grep -A6 'warning:' "$WORK/build.log" | head -60 || true
  echo "BAU OK"
else
  grep -E -A8 'error|FAILED|undefined reference' "$WORK/build.log" | head -"${NB_LINES:-80}"
  echo "BAU FEHLGESCHLAGEN"
  exit 1
fi
