@echo off
setlocal
if not defined VCToolsInstallDir (
    echo Run this from the x64 Native Tools Command Prompt for VS 2022.
    exit /b 1
)
cd /d "%~dp0..\.." || exit /b 1
if not defined GLFW_DIR set "GLFW_DIR=C:\glfw-3.5.1.bin.WIN64\glfw-3.5.1.bin.WIN64"
"%VCToolsInstallDir%bin\Hostx64\x64\nmake.exe" /A /Y /W /nologo /f Makefile.msc PREGENERATED=1 GLFW_DIR=%GLFW_DIR% OPT=/O2 LTCG= ussr.exe || exit /b 1
copy /Y "%GLFW_DIR%\lib-vc2022\glfw3.dll" . || exit /b 1
.\ussr.exe src\kazan\kazan.su
