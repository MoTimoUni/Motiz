#!/bin/bash
# Erzeugt alle Bilder für den Microsoft Store nach paket/store:
#   bilder/de, bilder/en   fertige Store-Bilder mit Überschrift (3840 × 2160), zum Hochladen
#   grafik                 Titelbild und Logos, zum Hochladen
#   de, en                 ganze Fenster ohne alles (3200 × 1800), daraus macht motiz-website seine Bilder
# Läuft wie tools/windows.sh in der UCRT64-Umgebung von MSYS2. Braucht dazu Python für Windows mit
# pymupdf, fonttools, numpy, Pillow und scikit-image (anderes Python: NB_PYTHON) und Chrome oder Edge.
# Aufruf: tools/store/bilder.sh [Name der App]
set -eo pipefail
SRC="$(cd "$(dirname "$0")/../.." && pwd)"; NAME="${1:-Motiz}"
W="${NB_WORK:-$SRC/build-windows}"; B="$W/build"; OUT="$SRC/paket/store"
PY="${NB_PYTHON:-/c/Windows/py.exe -3}"
export PYTHONUTF8=1 PYTHONDONTWRITEBYTECODE=1
export USERPROFILE="${USERPROFILE:-$(cygpath -w "/c/Users/$USER")}" # ccache braucht es
cmake -G Ninja -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Release >/dev/null 2>&1
cmake --build "$B" --target store_bilder | tail -1
# Ein Bildschirm, auf den das ganze Fenster passt
echo '{"screens":[{"name":"store","x":0,"y":0,"width":3840,"height":2400,"logicalDpi":96,"logicalBaseDpi":96,"dpr":1}]}' > "$W/store-screen.json"
export MSYS2_ENV_CONV_EXCL=QT_QPA_PLATFORM QT_QPA_PLATFORM=offscreen:configfile=store-screen.json QT_FORCE_STDERR_LOGGING=1
cd "$W"
m() { cygpath -m "$1"; }
fenster() { mkdir -p "$OUT/$1"; QT_SCALE_FACTOR=2 timeout 120 build/store_bilder.exe "$(m "$W/store-szenen/$1")" "$(m "$OUT/$1")" "$1" "$NAME"; }
plakat() { # Sprache, Bilder …: Aufnahmen, noch ohne Überschrift
  local s=$1; shift
  QT_SCALE_FACTOR=3 timeout 120 build/store_bilder.exe "$(m "$W/store-szenen/$s")" "$(m "$W/store-szenen/$s/plakat")" "$s" "$NAME" plakat "$@"
}
# Alles nebeneinander, das Protokoll nur bei Fehlern
JOBS=()
los() { "${@:2}" > "store-$1.log" 2>&1 & JOBS+=("$!:$1"); }
warten() {
  local j schlecht=0
  for j in "${JOBS[@]}"; do wait "${j%%:*}" || { echo "== ${j#*:}"; cat "store-${j#*:}.log"; schlecht=1; }; done
  JOBS=(); return $schlecht
}
for s in de en; do
  mkdir -p "store-szenen/$s/plakat"
  los "szenen-$s" $PY "$(m "$SRC/tools/store/szenen.py")" "$(m "$W/store-szenen/$s")" "$s"
done
los grafik $PY "$(m "$SRC/tools/store/grafik.py")" "$(m "$OUT/grafik")" "$NAME"
warten
for s in de en; do
  los "fenster-$s" fenster "$s"
  los "plakat1-$s" plakat "$s" breiter schreiben folien stifte
  los "plakat2-$s" plakat "$s" formen infinity startseite suche
done
warten
for s in de en; do
  los "bilder-$s" $PY "$(m "$SRC/tools/store/plakate.py")" "$(m "$W/store-szenen/$s/plakat")" "$(m "$OUT/bilder/$s")" "$s"
done
warten
ls "$OUT"/bilder/* "$OUT/grafik"
