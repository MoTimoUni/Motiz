#!/bin/bash
# Baut, testet und verpackt Notizblatt unter Windows. Läuft in der UCRT64-Umgebung von MSYS2 (https://www.msys2.org),
# bei Bedarf auch auf GitHub über .github/workflows/windows.yml.
# Aufruf: tools/windows.sh [bauen] [testen] [packen]     (ohne Angabe alles)
# NB_ECHT=1 testet zusätzlich mit echten Eingaben: Das bewegt für eine Minute Finger und Stift auf dem Bildschirm.
set -eo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
export NB_WORK="${NB_WORK:-$SRC/build-windows}"
B="$NB_WORK/build"; APP="$NB_WORK/Notizblatt"
VERSION=$(sed -n 's/^project(Notizblatt VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")

bauen() {
  cmake -G Ninja -S "$SRC" -B "$B" -DCMAKE_BUILD_TYPE=Release
  cmake --build "$B" -- -k 0 # alle Fehler auf einmal zeigen
}
testen() {
  # Jeder Prozess braucht rund 250 MB; der letzte Lauf mit der Skalierung, die Windows auf Tablets vorschlägt
  export NB_JOBS="${NB_JOBS:-$(nproc)}"
  local code=0
  bash "$SRC/tools/test.sh" || code=1
  echo "== 200 %"
  NB_RUN=x2 QT_SCALE_FACTOR=2 bash "$SRC/tools/test.sh" "test_ui(_more|_pen|_touch)?:" || code=1
  [ -n "$CI$NB_ECHT" ] || return $code
  # Finger und Stift, die Windows selbst erzeugt, auf dem echten Bildschirm
  echo "== echte Eingaben"
  NB_RUN=echt V=1 NB_JOBS=1 NB_TIMEOUT=60 NB_STILL=1 QT_QPA_PLATFORM=windows bash "$SRC/tools/test.sh" "test_windows:" || code=1
  return $code
}
packen() {
  rm -rf "$APP"; mkdir -p "$APP" "$SRC/paket"
  cp "$B/notizblatt.exe" "$APP/"; strip "$APP/notizblatt.exe"
  windeployqt6 --release --no-compiler-runtime --no-opengl-sw --no-system-d3d-compiler --translations de "$APP/notizblatt.exe"
  # Übrige Bibliotheken aus MSYS2: so lange nachlegen, bis keine mehr fehlt
  local neu=1 f
  while [ "$neu" = 1 ]; do
    neu=0
    for f in $(find "$APP" -name '*.dll' -o -name '*.exe' | tr '\n' '\0' | xargs -0 ldd 2>/dev/null | awk '/=> \/ucrt64\//{print $3}' | sort -u); do
      [ -e "$APP/$(basename "$f")" ] || { cp "$f" "$APP/"; neu=1; }
    done
  done
  cp /ucrt64/bin/rclone.exe "$APP/"
  cp -r "$SRC/packaging/windows/fonts" "$APP/"
  cp "$SRC/packaging/copyright" "$APP/LIZENZEN.txt"
  du -sh "$APP"; ls "$APP"
  (cd "$SRC/packaging/windows" && makensis -V2 "-DVERSION=$VERSION" "-DFILES=$(cygpath -w "$APP")" \
    "-DOUT=$(cygpath -w "$SRC/paket")\\Notizblatt-$VERSION-Setup.exe" notizblatt.nsi)
  ls -la "$SRC/paket"
}
for schritt in "${@:-bauen testen packen}"; do for s in $schritt; do "$s"; done; done
