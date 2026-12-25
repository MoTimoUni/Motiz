#!/bin/bash
# Baut, testet und verpackt Motiz unter Windows. Läuft in der UCRT64-Umgebung von MSYS2 (https://www.msys2.org),
# bei Bedarf auch auf GitHub über .github/workflows/windows.yml.
# Aufruf: tools/windows.sh [bauen] [testen] [packen]     (ohne Angabe alles)
#         tools/windows.sh store     danach: Paket für den Microsoft Store aus dem Ordner, den packen angelegt hat
# NB_ECHT=1 testet zusätzlich mit echten Eingaben: Das bewegt für eine Minute Finger und Stift auf dem Bildschirm.
set -eo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
export NB_WORK="${NB_WORK:-$SRC/build-windows}"
B="$NB_WORK/build"; APP="$NB_WORK/Motiz"
VERSION=$(sed -n 's/^project(Motiz VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")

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
  NB_RUN=x2 QT_SCALE_FACTOR=2 bash "$SRC/tools/test.sh" "test_ui(_more|_pen|_touch|_text|_find|_size)?:" || code=1
  [ -n "$CI$NB_ECHT" ] || return $code
  # Finger und Stift, die Windows selbst erzeugt, auf dem echten Bildschirm
  echo "== echte Eingaben"
  NB_RUN=echt V=1 NB_JOBS=1 NB_TIMEOUT=60 NB_STILL=1 QT_QPA_PLATFORM=windows bash "$SRC/tools/test.sh" "test_windows:" || code=1
  return $code
}
packen() {
  rm -rf "$APP"; mkdir -p "$APP" "$SRC/paket"
  cp "$B/motiz.exe" "$APP/"; strip "$APP/motiz.exe"
  windeployqt6 --release --no-compiler-runtime --no-opengl-sw --no-system-d3d-compiler --translations de "$APP/motiz.exe"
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
  lizenzen
  du -sh "$APP"; ls "$APP"
  (cd "$SRC/packaging/windows" && makensis -V2 "-DVERSION=$VERSION" "-DFILES=$(cygpath -w "$APP")" \
    "-DOUT=$(cygpath -w "$SRC/paket")\\Motiz-$VERSION-Setup.exe" motiz.nsi)
  ls -la "$SRC/paket"
}
# Zu jeder mitgelieferten Datei aus MSYS2 die Lizenztexte ihres Pakets und eine Liste der genauen Versionen
lizenzen() {
  local pakete p f ziel
  pakete=$( (find "$APP" -name '*.dll' -printf '%f\n'; echo rclone.exe) | sort -u | awk -F/ 'NR==FNR{da[$0]=1; next} $NF in da' - \
    <(find /ucrt64/bin /ucrt64/share/qt6/plugins -type f \( -name '*.dll' -o -name rclone.exe \)) | xargs pacman -Qqo | sort -u)
  # „Name Datei“ je Zeile; ICU legt seinen Text woanders ab als alle anderen
  pacman -Ql $pakete | sed 's/^mingw-w64-ucrt-x86_64-//' | grep -E '/share/licenses/.*[^/]$|/share/icu/[^/]*/LICENSE$' > "$NB_WORK/lizenzen.txt"
  while read -r p f; do
    ziel="$APP/Lizenzen/$p/${f##*/}"; mkdir -p "${ziel%/*}"
    [ ! -e "$ziel" ] || ziel="${ziel%/*}/$(basename "$(dirname "$f")")-${f##*/}" # zwei gleichnamige in einem Paket
    cp "$f" "$ziel"
  done < "$NB_WORK/lizenzen.txt"
  cp "$SRC/LICENSE" "$APP/Lizenzen/AGPL-3.0.txt"
  for p in $pakete; do [ -d "$APP/Lizenzen/${p#mingw-w64-ucrt-x86_64-}" ] || { echo "Kein Lizenztext gefunden: $p"; return 1; }; done
  { printf '\n----------------------------------------------------------------------------\n'
    echo "Mitgelieferte Bibliotheken, unverändert aus MSYS2 (https://www.msys2.org). Lizenztexte im Ordner „Lizenzen“,"
    echo "Quelltexte unter https://repo.msys2.org/mingw/sources/ und https://github.com/msys2/MINGW-packages"
    echo; LC_ALL=C pacman -Qi $pakete | awk -F' *: ' '/^Name/{n=$2} /^Version/{v=$2} /^Licenses/{print n" "v": "$2}' | sed 's/^mingw-w64-ucrt-x86_64-//'
  } >> "$APP/LIZENZEN.txt"
}
# Den Store-Eintrag und die Signatur macht Microsoft, hier entsteht nur das Paket zum Hochladen
store() {
  local kit d="$NB_WORK/store" q="$SRC/packaging/windows/store" f
  kit=$(ls -d "/c/Program Files (x86)/Windows Kits/10/bin/"10.*/x64 | sort -V | while read -r f; do [ ! -e "$f/makeappx.exe" ] || echo "$f"; done | tail -1)
  [ -n "$kit" ] || { echo "Das Windows SDK fehlt (makeappx, makepri)."; return 1; }
  [ -e "$APP/motiz.exe" ] || { echo "Erst: tools/windows.sh bauen packen"; return 1; }
  rm -rf "${d:?}"; mkdir -p "$d/quelle"
  cp -r "$APP" "$d/paket"
  cp -r "$q/Assets" "$q/Strings" "$d/quelle/"
  sed "s/@VERSION@/$VERSION/" "$q/AppxManifest.xml.in" > "$d/quelle/AppxManifest.xml"
  cp -r "$d/quelle/Assets" "$d/quelle/AppxManifest.xml" "$d/paket/"
  export MSYS2_ARG_CONV_EXCL='*' # sonst werden aus /d und /p Pfade
  "$kit/makepri.exe" createconfig /cf "$(cygpath -w "$d/pri.xml")" /dq en-US /pv 10.0.0 /o >/dev/null
  sed -i '/<packaging>/,/<\/packaging>/d' "$d/pri.xml" # alles in eine Datei statt einer je Sprache und Größe
  "$kit/makepri.exe" new /pr "$(cygpath -w "$d/quelle")" /cf "$(cygpath -w "$d/pri.xml")" /mn "$(cygpath -w "$d/quelle/AppxManifest.xml")" /of "$(cygpath -w "$d/paket/resources.pri")" /o | tail -3
  "$kit/makeappx.exe" pack /d "$(cygpath -w "$d/paket")" /p "$(cygpath -w "$SRC/paket/Motiz-$VERSION-Store.msix")" /o | tail -3
  ls -la "$SRC/paket/Motiz-$VERSION-Store.msix"
}
for schritt in "${@:-bauen testen packen}"; do for s in $schritt; do "$s"; done; done
