@echo off
setlocal
cd /d "%~dp0"

rem Locate the installed MSVC x64 tools, preferring vswhere.
set "VCVARS="
call :from_vswhere
call :probe "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles(x86)%\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call :probe "%ProgramFiles%\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS goto :novc

echo using %VCVARS%
call "%VCVARS%" >nul
if errorlevel 1 goto :fail

if not exist build mkdir build
if not exist dist mkdir dist

echo [1/2] compiling resources...
rc /nologo /fo build\app.res src\resource.rc
if errorlevel 1 goto :fail

echo [2/2] compiling and linking...
cl /nologo /utf-8 /O2 /GL /MT /EHsc /std:c++17 /DUNICODE /D_UNICODE /W4 /Fo:build\ /Fd:build\ src\main.cpp src\settings.cpp build\app.res /link /SUBSYSTEM:WINDOWS /MANIFEST:NO /OPT:REF /OPT:ICF /OUT:dist\MiniTomato.exe
if errorlevel 1 goto :fail
copy /y dist\MiniTomato.exe dist\MiniTomato-latest.exe >nul
if errorlevel 1 goto :fail
copy /y dist\MiniTomato.exe dist\MiniTomato-v2.0.0.exe >nul
if errorlevel 1 goto :fail

echo.
echo done: dist\MiniTomato.exe
for %%F in (dist\MiniTomato.exe) do echo size: %%~zF bytes
exit /b 0

:from_vswhere
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 0
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call :probe "%%i\VC\Auxiliary\Build\vcvars64.bat"
exit /b 0

:probe
if defined VCVARS exit /b 0
if exist %1 set "VCVARS=%~1"
exit /b 0

:novc
echo [error] vcvars64.bat not found
echo         install Visual Studio Build Tools with the "Desktop development with C++" workload
exit /b 1

:fail
echo [error] build failed
exit /b 1
