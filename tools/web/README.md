# Motiz im Browser

Derselbe Quelltext wie unter Windows und Linux, mit Emscripten übersetzt. Gerechnet wird nur auf dem Gerät, der Server liefert bloß Dateien aus.
Was nur den Browser betrifft, steht in `src/web/` und `packaging/web/`.

Gebraucht werden, im Ordner über diesem Quelltext (oder in `$MOTIZ_WEB`):

- `werkzeuge/emsdk`: Emscripten 5.0.5
- `werkzeuge/qt`: Qt 6.12.1, `wasm_multithread` (qtbase und qtsvg)
- `laden/mupdf/mupdf-1.28.7-source`: Quelltext von [MuPDF 1.28.7](https://mupdf.com/releases); `mupdf.py` trägt eine kleine Änderung in FreeType ein
- MSYS2 (UCRT64) mit demselben Qt, CMake und Ninja, dazu Python 3.11

Dann in Git Bash:

```bash
source tools/web/umgebung.sh && "$EMSDK_PYTHON" tools/web/mupdf.py   # einmal
bash tools/web/bauen.sh                                              # Ergebnis: bau/seite
"$EMSDK_PYTHON" tools/web/server.py "$MOTIZ_WEB/bau/seite"           # ausprobieren
```
