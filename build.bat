@echo off
rem Build Contra Force Recomp: recompile the ROM to C, compile it, and put ContraForce.exe in this folder.
rem builder.exe runs this for you. usage: build.bat [path\to\Contra Force (USA).nes] [Release|Debug] [targets...]
setlocal
cd /d "%~dp0" || exit /b 1
set "ROM=%~1"
if "%ROM%"=="" if exist rom_path.txt set /p ROM=<rom_path.txt
if "%ROM%"=="" set "ROM=Contra Force (USA).nes"
if not exist "%ROM%" (echo ROM not found: "%ROM%" & exit /b 1)
>rom_path.txt echo %ROM%
set "CONFIG=%~2"
if "%CONFIG%"=="" set "CONFIG=Release"

rem ---- Python 3 (runs the recompiler)
if defined PYTHON goto have_python
py -3 --version >nul 2>&1
if not errorlevel 1 (set "PYTHON=py -3" & goto have_python)
python --version >nul 2>&1
if not errorlevel 1 (set "PYTHON=python" & goto have_python)
echo Python 3 not found. Install it from https://www.python.org/downloads/ and try again.
exit /b 1
:have_python

rem ---- Visual Studio C++ build tools
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vs
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if "%VSDIR%"=="" goto no_vs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%ProgramFiles%\LLVM\bin;%VSDIR%\VC\Tools\Llvm\x64\bin;%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"

rem clang-cl when installed (Visual Studio "C++ Clang tools" or LLVM), otherwise MSVC
set "CC=cl"
set "RCC=rc"
set "BUILD=build\%CONFIG%-msvc"
where clang-cl >nul 2>&1
if not errorlevel 1 (set "CC=clang-cl" & set "RCC=llvm-rc" & set "BUILD=build\%CONFIG%")
echo Compiler: %CC%

rem entry points discovered while playing (logged by the game next to ContraForce.exe) are folded
rem into config\entries.txt, so every rebuild recompiles more of the game
set "ENTRIES=--entries config\entries.txt"
if exist "%BUILD%\entries_found.txt" set "ENTRIES=%ENTRIES% --entries %BUILD%\entries_found.txt"
if exist "entries_found.txt" set "ENTRIES=%ENTRIES% --entries entries_found.txt"
%PYTHON% -I tools\recomp.py "%ROM%" gen --banks config\banks.txt %ENTRIES% --save-entries config\entries.txt || exit /b 1
if exist "%BUILD%\entries_found.txt" del "%BUILD%\entries_found.txt"
if exist "entries_found.txt" del "entries_found.txt"

if not exist "%BUILD%\build.ninja" cmake -S . -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% -DCMAKE_C_COMPILER=%CC% -DCMAKE_RC_COMPILER=%RCC% || exit /b 1
shift
shift
set "TARGETS="
:collect
if "%~1"=="" goto build
set "TARGETS=%TARGETS% %1"
shift
goto collect
:build
ninja -C "%BUILD%" %TARGETS% || exit /b 1

rem the game lives in this folder (its settings, save states and screenshots go here too)
if exist "%BUILD%\ContraForce.exe" (
  copy /y "%BUILD%\ContraForce.exe" . >nul || exit /b 1
  copy /y "%BUILD%\SDL2.dll" . >nul || exit /b 1
)
echo BUILD OK
exit /b 0

:no_vs
echo Visual Studio C++ build tools not found. Install "Build Tools for Visual Studio" from
echo https://visualstudio.microsoft.com/downloads/ with the "Desktop development with C++" workload.
exit /b 1
