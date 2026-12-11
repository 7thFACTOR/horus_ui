@echo off
setlocal EnableExtensions

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "CMAKE_EXE=cmake"
set "GENERATOR=Visual Studio 17 2022"
set "VS_DIR="
set "VS_MAJOR="

if exist "%VSWHERE%" (
	for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VS_DIR=%%i"
	for /f "usebackq tokens=1 delims=." %%i in (`"%VSWHERE%" -latest -products * -property installationVersion`) do set "VS_MAJOR=%%i"
)

rem prefer the cmake bundled with visual studio, it knows the newest generator
if defined VS_DIR if exist "%VS_DIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "CMAKE_EXE=%VS_DIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

rem pick the visual studio 2026 generator when the chosen cmake supports it
if "%VS_MAJOR%"=="18" (
	"%CMAKE_EXE%" --help 2>nul | findstr /C:"Visual Studio 18 2026" >nul
	if not errorlevel 1 set "GENERATOR=Visual Studio 18 2026"
)

rem use a separate build folder so the clang toolset never clashes with the
rem msvc cache, ClangCL compiles with clang but targets the msvc abi
if not exist "%~dp0build_clang" md "%~dp0build_clang"
cd /d "%~dp0build_clang"
"%CMAKE_EXE%" -G "%GENERATOR%" -T ClangCL -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DOpenGL_GL_PREFERENCE=GLVND ../examples

endlocal
