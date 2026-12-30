@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1

set "config=Release"
if /i "%~1"=="Debug" set "config=Debug"
if not "%~1"=="" if /i not "%~1"=="%config%" (
    echo Usage: build-msvc.bat [Release^|Debug]
    goto failed
)

set "finder=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "vs="
if exist "%finder%" for /f "usebackq delims=" %%I in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
set "cmake=cmake.exe"
if exist "%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "cmake=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
"%cmake%" --version >nul 2>&1
if errorlevel 1 (
    echo Install CMake through Visual Studio Installer or add cmake.exe to PATH.
    goto failed
)

set "generator=Visual Studio 17 2022"
if defined vs for /f "usebackq tokens=1 delims=." %%V in (`"%finder%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion`) do if "%%V"=="18" set "generator=Visual Studio 18 2026"

echo Preparing Dear ImGui and stb from GitHub...
"%cmake%" -S . -B build-msvc -G "%generator%" -A x64 -DODFF_OPENGL=OFF
if errorlevel 1 goto failed
"%cmake%" --build build-msvc --config %config% --target ODFF --parallel
if errorlevel 1 goto failed
if not exist "build-msvc\%config%\ODFF.exe" goto failed
echo Built "%CD%\build-msvc\%config%\ODFF.exe"
popd
exit /b 0

:failed
echo ODFF build failed. Check the messages above.
popd
exit /b 1
