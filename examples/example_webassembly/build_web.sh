#!/bin/sh
set -e

if [ -z "$EMSDK" ]; then
	echo "EMSDK is not set. Install and activate emsdk first, then set EMSDK to its folder."
	exit 1
fi

. "$EMSDK/emsdk_env.sh" >/dev/null

mkdir -p build
cd build

if command -v ninja >/dev/null 2>&1; then
	emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Release ..
else
	emcmake cmake -DCMAKE_BUILD_TYPE=Release ..
fi

cmake --build . --config Release

echo
echo "Built $(pwd)/../../../bin/example_webassembly.html"
echo "Open it directly in a WebGL2 capable browser (no server needed)."
