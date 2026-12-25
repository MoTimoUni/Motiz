#!/bin/bash
# Motiz für den Browser bauen und die fertige Seite nach bau/seite legen. Einmal vorher: mupdf.py
# NAMEN=1 lässt die Funktionsnamen im Programm, für lesbare Messungen im Browser.
set -e
source "$(dirname "$0")/umgebung.sh"
W=$MOTIZ_WEB; B=$W/bau/motiz; Z=$W/bau/seite
[ -f $B/build.ninja ] || cmake -S $MOTIZ -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DNB_TESTS=OFF \
  -DCMAKE_TOOLCHAIN_FILE=$W/werkzeuge/qt/lib/cmake/Qt6/qt.toolchain.cmake \
  -DQT_CHAINLOAD_TOOLCHAIN_FILE=$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake \
  -DQT_HOST_PATH=C:/msys64/ucrt64 -DQT_HOST_PATH_CMAKE_DIR=C:/msys64/ucrt64/lib/cmake -DPython3_EXECUTABLE=$EMSDK_PYTHON \
  -DNB_MUPDF=$W/bau/mupdf -DNB_MUPDF_INCLUDE=$W/laden/mupdf/mupdf-1.28.7-source/include
[ -z "$NAMEN" ] || sed -i "s/ -lidbfs.js/ --profiling-funcs -lidbfs.js/" $B/build.ninja
r=0; ninja -C $B motiz || r=$?
[ -z "$NAMEN" ] || sed -i "s/ --profiling-funcs -lidbfs.js/ -lidbfs.js/" $B/build.ninja
[ $r = 0 ] || exit $r

rm -rf $Z; mkdir -p $Z
cp $MOTIZ/packaging/web/{index.html,start.js} $MOTIZ/packaging/motiz.svg $B/motiz.{js,wasm,data} $W/werkzeuge/qt/plugins/platforms/qtloader.js $Z/
F=$(cat $B/motiz.wasm $B/motiz.js $B/motiz.data $Z/start.js | sha256sum | cut -c1-12)
echo "window.motizFassung = '$F';
window.motizTeile = { 'motiz.wasm': $(stat -c %s $B/motiz.wasm), 'motiz.data': $(stat -c %s $B/motiz.data) };" > $Z/fassung.js
sed -i "s/\(src=\"[a-z]*\.js\)\"/\1?$F\"/" $Z/index.html
# Zur AGPL gehört der Quelltext genau dieser Fassung. Er liegt neben dem Programm.
git -C $MOTIZ diff --quiet HEAD || echo "Achtung: nicht alles eingetragen, quelltext.tar.gz ist älter als das Programm"
git -C $MOTIZ archive --prefix=motiz/ -o $Z/quelltext.tar.gz HEAD
ls -l $Z
