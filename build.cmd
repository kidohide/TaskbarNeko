@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0" || exit /b 1
rem Resolve the PATH fallback without implicitly searching the working directory.
for %%i in (cmake.exe) do set "cmake=%%~$PATH:i"
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%vswhere%" (
    for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "cmake=%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    )
)
if not defined cmake (
    echo CMake not found. Install Visual Studio C++ CMake tools or set PATH. 1>&2
    exit /b 1
)
"%cmake%" -P tools/Release.cmake
exit /b %errorlevel%
