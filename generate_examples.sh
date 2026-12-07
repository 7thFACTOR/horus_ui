#!/bin/sh

BUILD_TYPE=RelWithDebInfo

case "$1" in
	"") ;;
	--debug) BUILD_TYPE=Debug ;;
	--release) BUILD_TYPE=Release ;;
	--relwithdebinfo) BUILD_TYPE=RelWithDebInfo ;;
	--minsizerel) BUILD_TYPE=MinSizeRel ;;
	*)
		echo "Unknown build type: $1"
		echo "Usage: sh ./generate_examples.sh [--debug|--release|--relwithdebinfo|--minsizerel]"
		exit 1
		;;
esac

echo "Configuring for $BUILD_TYPE"

mkdir -p build

cd ./build
cmake -G "Unix Makefiles" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=$BUILD_TYPE -DOpenGL_GL_PREFERENCE=GLVND -DSDL_X11_XSCRNSAVER=OFF ../examples
cd ..
