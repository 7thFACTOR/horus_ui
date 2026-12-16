@echo off
setlocal

if not defined EMSDK (
	echo EMSDK is not set. Install and activate emsdk first, then set EMSDK to its folder.
	exit /b 1
)

call "%EMSDK%\emsdk_env.bat" >nul
if errorlevel 1 exit /b 1

if not exist "%~dp0build" md "%~dp0build"
cd /d "%~dp0build"

where ninja >nul 2>nul
if not errorlevel 1 (
	call emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Release ..
) else (
	call emcmake cmake -DCMAKE_BUILD_TYPE=Release ..
)
if errorlevel 1 exit /b 1

cmake --build . --config Release
if errorlevel 1 exit /b 1

echo.
echo Built %~dp0..\..\bin\example_webassembly.html
echo Open it directly in a WebGL2 capable browser (no server needed).
endlocal
