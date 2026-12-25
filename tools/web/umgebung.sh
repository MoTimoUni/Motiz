# source umgebung.sh – Pfade und Werkzeuge für die Webversion (Git Bash unter Windows)
# In $MOTIZ_WEB, sonst im Ordner über dem Quelltext, liegen laden/ (Quellen), werkzeuge/ (Emscripten, Qt) und bau/.
MOTIZ=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -W)
export MOTIZ_WEB=${MOTIZ_WEB:-${MOTIZ%/*}}
export EMSDK=$MOTIZ_WEB/werkzeuge/emsdk EM_CONFIG=$MOTIZ_WEB/werkzeuge/emsdk/.emscripten EMCC_SKIP_SANITY_CHECK=0
export EMSDK_PYTHON=${EMSDK_PYTHON:-$(cygpath -m "$LOCALAPPDATA")/Programs/Python/Python311/python.exe}
export PATH=/c/msys64/ucrt64/bin:$PATH
unset PYTHONHOME PYTHONPATH VIRTUAL_ENV
