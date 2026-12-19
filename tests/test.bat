@echo off
rem builds and runs the checks (obj\tests): no elevation, no bcdedit, no registry
setlocal
cd /d "%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%I"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist obj\tests\lang mkdir obj\tests\lang
copy /y lang\*.ini obj\tests\lang >nul
cl /nologo /MP /std:c++17 /utf-8 /W4 /MT /EHsc /DUNICODE /D_UNICODE /DWINVER=0x0603 /D_WIN32_WINNT=0x0603 /Foobj\tests\ /Fe:obj\tests\test.exe ^
    tests\main.cpp tests\helper_test.cpp tests\window_test.cpp src\cli.cpp src\filedlg.cpp src\lang.cpp src\menu.cpp src\settings.cpp src\ui.cpp src\util.cpp ^
    kernel32.lib user32.lib gdi32.lib shell32.lib comctl32.lib uxtheme.lib dwmapi.lib ole32.lib propsys.lib advapi32.lib mpr.lib shlwapi.lib ^
    /link /MANIFEST:EMBED /MANIFESTINPUT:app.manifest
if errorlevel 1 exit /b 1
"%~dp0..\obj\tests\test.exe"
