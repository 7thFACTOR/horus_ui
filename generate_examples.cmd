@echo off
setlocal EnableExtensions

set "GENERATOR=Visual Studio 17 2022"

rem Prefer Visual Studio 2026 (v18) when it is installed and CMake knows it.
if not defined VSWHERE set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

if exist "%VSWHERE%" (
	for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -version "[18.0,19.0)" -products * -property installationPath`) do set "VS2026_DIR=%%i"
)

if defined VS2026_DIR (
	cmake --help 2>nul | findstr /C:"Visual Studio 18 2026" >nul
	if not errorlevel 1 set "GENERATOR=Visual Studio 18 2026"
)

if not exist "%~dp0build" md "%~dp0build"
cd /d "%~dp0build"
cmake -G "%GENERATOR%" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DOpenGL_GL_PREFERENCE=GLVND ../examples

endlocal
