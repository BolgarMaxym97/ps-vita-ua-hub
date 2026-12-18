#!/bin/sh
# Builds xdwasm.c with the app's own xdelta3 (app/vendor/xdelta3) into ../src/builder/xdwasm.mjs:
# one ES module with the wasm inside, for the upload page's Web Worker (and node, for the tests). The result is committed,
# so neither the site's build nor the deploy needs emscripten; run this only after changing
# xdwasm.c or xdelta3. Needs Docker (or emcc on PATH: EMCC=emcc sh build.sh).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../../.." && pwd)
OUT=worker/web/src/builder/xdwasm.mjs
FLAGS="-O3 -std=gnu11 -I app/vendor/xdelta3 \
  -DXD3_ENCODER=1 -DSECONDARY_DJW=1 -DSECONDARY_FGK=0 -DSECONDARY_LZMA=0 -DXD3_MAIN=0 -DREGRESSION_TEST=0 \
  -DSHELL_TESTS=0 -DEXTERNAL_COMPRESSION=0 -DVCDIFF_TOOLS=0 -DXD3_USE_LARGEFILE64=1 -DSIZEOF_SIZE_T=4 \
  -DSIZEOF_UNSIGNED_LONG_LONG=8 -DXD3_DEBUG=0 -Wno-everything \
  -sMODULARIZE=1 -sEXPORT_ES6=1 -sSINGLE_FILE=1 -sENVIRONMENT=worker,node -sALLOW_MEMORY_GROWTH=1 \
  -sINITIAL_MEMORY=64MB -sMAXIMUM_MEMORY=4GB -sFILESYSTEM=0 \
  -sEXPORTED_FUNCTIONS=_xd_encode,_xd_decode,_xd_sha256,_xd_error,_malloc,_free \
  -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF64,UTF8ToString"
SRC="worker/web/xdelta/xdwasm.c app/vendor/xdelta3/xdelta3.c"
if [ "${EMCC:-}" ]; then
  cd "$REPO" && $EMCC $FLAGS $SRC -o $OUT
else
  docker run --rm --platform linux/amd64 -v "$REPO:/src" -w /src -u "$(id -u):$(id -g)" emscripten/emsdk:4.0.10 emcc $FLAGS $SRC -o $OUT
fi
ls -l "$REPO/$OUT"
