#!/bin/bash
# Erzeugt alle Bilder für den Microsoft Store nach paket/store: Aufnahmen auf Deutsch und Englisch (3200 × 1800) und die Logos.
# Läuft wie tools/windows.sh in der UCRT64-Umgebung von MSYS2. Braucht dazu Python für Windows mit
# pymupdf, fonttools und numpy (anderes Python: NB_PYTHON) und Chrome oder Edge.
# Aufruf: tools/store/bilder.sh [Name der App]
set -eo pipefail
SRC="$(cd "$(dirname "$0")/../.." && pwd)"; NAME="${1:-Motiz}"
W="${NB_WORK:-$SRC/build-windows}"; B="$W/build"; OUT="$SRC/paket/store"
PY="${NB_PYTHON:-/c/Windows/py.exe -3}"
export PYTHONUTF8=1 PYTHONDONTWRITEBYTECODE=1
cmake -G Ninja -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Release >/dev/null 2>&1
cmake --build "$B" --target store_bilder | tail -1
# Ein Bildschirm, auf den das ganze Fenster passt
echo '{"screens":[{"name":"store","x":0,"y":0,"width":3840,"height":2400,"logicalDpi":96,"logicalBaseDpi":96,"dpr":1}]}' > "$W/store-screen.json"
export MSYS2_ENV_CONV_EXCL=QT_QPA_PLATFORM QT_QPA_PLATFORM=offscreen:configfile=store-screen.json QT_FORCE_STDERR_LOGGING=1
cd "$W"
aufnahmen() {
  mkdir -p "store-szenen/$1" "$OUT/$1"
  $PY "$(cygpath -m "$SRC/tools/store/szenen.py")" "$(cygpath -m "$W/store-szenen/$1")" "$1"
  QT_SCALE_FACTOR=2 timeout 120 build/store_bilder.exe "$(cygpath -m "$W/store-szenen/$1")" "$(cygpath -m "$OUT/$1")" "$1" "$NAME"
}
aufnahmen de > store-de.log 2>&1 & DE=$!
aufnahmen en > store-en.log 2>&1 & EN=$!
$PY "$(cygpath -m "$SRC/tools/store/grafik.py")" "$(cygpath -m "$OUT/grafik")" "$NAME"
wait $DE || { cat store-de.log; exit 1; }
wait $EN || { cat store-en.log; exit 1; }
ls "$OUT"/*
