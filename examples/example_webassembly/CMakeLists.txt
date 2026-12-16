cmake_minimum_required(VERSION 3.5)
project(horus_examples_webassembly LANGUAGES C CXX)

if(NOT EMSCRIPTEN)
	message(FATAL_ERROR "Configure this project with emcmake cmake so Emscripten is used as the toolchain")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_definitions(-DHUI_STATIC)

# third-party libraries
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
add_subdirectory(../libs/freetype freetype_build)

set(JSONCPP_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(JSONCPP_WITH_POST_BUILD_UNITTEST OFF CACHE BOOL "" FORCE)
set(JSONCPP_WITH_EXAMPLE OFF CACHE BOOL "" FORCE)
set(JSONCPP_WITH_PKGCONFIG_SUPPORT OFF CACHE BOOL "" FORCE)
set(JSONCPP_WITH_CMAKE_PACKAGE OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(BUILD_OBJECT_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(../libs/jsoncpp jsoncpp_build)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(../libs/sdl sdl_build)

# horus sources
file(GLOB HUI_SRCS CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/../../src/*.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/../../include/*.h"
)

set(HUI_BACKEND_SRCS
	../../backends/opengl_graphics.cpp
	../../backends/opengl_graphics.h
	../../backends/sdl3_input.cpp
	../../backends/sdl3_input.h
	../../backends/freetype_fonts.cpp
	../../backends/freetype_fonts.h
	../../backends/json_theme_loader.cpp
	../../backends/json_theme_loader.h
	../../backends/json_docking_state.cpp
	../../backends/json_docking_state.h
	../../backends/json_flowgraph_state.cpp
	../../backends/json_flowgraph_state.h
	../../backends/stdio_fileio.cpp
	../../backends/stdio_fileio.h
	../../backends/stb_image_impl.cpp
	../../backends/stb_rectpack.cpp
	../../backends/stb_rectpack.h
	../../backends/utfcpp.cpp
	../../backends/utfcpp.h
)

set(WEB_SRCS
	main.cpp
	native_file_dialogs_web.cpp
	vulkan_stubs_web.cpp
	shell.html
)

add_executable(example_demo_web ${WEB_SRCS} ${HUI_SRCS} ${HUI_BACKEND_SRCS})

set_target_properties(example_demo_web PROPERTIES
	OUTPUT_NAME "example_webassembly"
	SUFFIX ".html"
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../../bin"
)

target_include_directories(example_demo_web PUBLIC
	../../include
	../../src
	../../backends
	../libs/sdl/include
	../libs/jsoncpp/include
	../libs/stb
	../libs/utfcpp/source
	../libs
	../libs/vulkan/Include
)

target_link_libraries(example_demo_web PRIVATE
	freetype
	jsoncpp_static
	SDL3::SDL3
)

# package only the assets used by the demo; embed everything so the generated
# html can be opened directly from disk without a web server
set(THEMES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../themes")
set(EMBED_FILES
	"${THEMES_DIR}/default.theme.json@/themes/default.theme.json"
	"${THEMES_DIR}/roundflat.theme.json@/themes/roundflat.theme.json"
	"${THEMES_DIR}/win94.theme.json@/themes/win94.theme.json"
	"${THEMES_DIR}/common@/themes/common"
	"${THEMES_DIR}/default@/themes/default"
	"${THEMES_DIR}/roundflat@/themes/roundflat"
	"${THEMES_DIR}/win94@/themes/win94"
	"${THEMES_DIR}/fonts/Inter-Regular.ttf@/themes/fonts/Inter-Regular.ttf"
	"${THEMES_DIR}/fonts/Inter-Bold.ttf@/themes/fonts/Inter-Bold.ttf"
	"${THEMES_DIR}/fonts/Roboto-Italic.ttf@/themes/fonts/Roboto-Italic.ttf"
	"${THEMES_DIR}/fonts/JetBrainsMono-Regular.ttf@/themes/fonts/JetBrainsMono-Regular.ttf"
	"${THEMES_DIR}/icons/material_icons.png@/themes/icons/material_icons.png"
	"${THEMES_DIR}/icons/material_icons.json@/themes/icons/material_icons.json"
)

set(EMBED_OPTIONS "")

foreach(entry IN LISTS EMBED_FILES)
	list(APPEND EMBED_OPTIONS "--embed-file=${entry}")
endforeach()

target_link_options(example_demo_web PRIVATE
	-sMIN_WEBGL_VERSION=2
	-sMAX_WEBGL_VERSION=2
	-sFULL_ES3=1
	-sALLOW_MEMORY_GROWTH=1
	-sINITIAL_MEMORY=134217728
	-sSTACK_SIZE=1048576
	-sSINGLE_FILE=1
	-sSINGLE_FILE_BINARY_ENCODE=0
	--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/shell.html
	${EMBED_OPTIONS}
)
