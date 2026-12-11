@echo off
setlocal EnableExtensions

rem the visual studio generator is multi configuration, the build type is chosen here
set "CONFIG=RelWithDebInfo"

if "%~1"=="" goto :have_config
if /i "%~1"=="--debug" (
	set "CONFIG=Debug"
) else if /i "%~1"=="--release" (
	set "CONFIG=Release"
) else if /i "%~1"=="--relwithdebinfo" (
	set "CONFIG=RelWithDebInfo"
) else if /i "%~1"=="--minsizerel" (
	set "CONFIG=MinSizeRel"
) else (
	echo Unknown build type: %~1
	echo Usage: build_examples.cmd [--debug^|--release^|--relwithdebinfo^|--minsizerel]
	exit /b 1
)
:have_config

echo Building %CONFIG%

call "%~dp0generate_examples.cmd"
cd /d "%~dp0"

rem VS contains vswhere.exe
if "%VSWHERE%"=="" set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -property installationPath`) do (
  set InstallDir=%%i
)

echo %InstallDir%

rem visual studio 2026 generates the new .slnx solution format
set "SOLUTION=.\build\horus_examples.sln"
if exist ".\build\horus_examples.slnx" set "SOLUTION=.\build\horus_examples.slnx"

if exist "%InstallDir%\MSBuild\Current\Bin\MSBuild.exe" (
	"%InstallDir%\MSBuild\Current\Bin\MSBuild.exe" "%SOLUTION%" /m:4 /property:Configuration=%CONFIG%
)

endlocal
