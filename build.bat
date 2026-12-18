@echo off
:: ============================================================================
:: Build MHW Hitbox & Frame Inspector (Stracker's Loader plugin, DX11 + DX12)
:: Output: build\mhw_hfi.dll -> nativePC\plugins\mhw_hfi.dll
:: ============================================================================

setlocal

set "VSDIR="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
)
if not defined VSDIR if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%ProgramFiles%\Microsoft Visual Studio\2022\Community"
if not defined VSDIR if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
if not defined VSDIR if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise"
if not defined VSDIR if exist "%ProgramFiles%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" set "VSDIR=%ProgramFiles%\Microsoft Visual Studio\2022\BuildTools"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" (
    echo ERROR: Visual Studio 2022 C++ Build Tools not found.
    exit /b 1
)

set "VSCMD_SKIP_SENDTELEMETRY=1"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

set "SRCDIR=%~dp0src"
set "HOOKDIR=%~dp0third_party\mhw_hook"
set "OUTDIR=%~dp0build"
if not exist "%OUTDIR%" mkdir "%OUTDIR%"

echo ===== Building MHW Hitbox ^& Frame Inspector (15.23 DX11+DX12) =====
echo Source: %SRCDIR%
echo Output: %OUTDIR%
echo.

cl.exe /nologo /std:c++17 /O2 /GL /GR- ^
    /W4 /WX- /EHsc /MT ^
    /D "WIN32" /D "NDEBUG" /D "_WINDOWS" /D "_USRDLL" /D "NOMINMAX" ^
    /utf-8 ^
    /I "%SRCDIR%" /I "%HOOKDIR%\include" ^
    "%SRCDIR%\dllmain.cpp" ^
    "%SRCDIR%\hook.cpp" ^
    "%SRCDIR%\log_config.cpp" ^
    "%SRCDIR%\game_freeze.cpp" ^
    "%SRCDIR%\scene_visibility.cpp" ^
    "%SRCDIR%\collision_collector.cpp" ^
    "%SRCDIR%\overlay_renderer.cpp" ^
    "%SRCDIR%\unified_overlay.cpp" ^
    "%HOOKDIR%\src\memory.cpp" ^
    "%HOOKDIR%\src\detour.cpp" ^
    /Fe:"%OUTDIR%\mhw_hfi.dll" ^
    /Fo:"%OUTDIR%\\" ^
    /LD ^
    /link kernel32.lib user32.lib uuid.lib /OPT:REF /OPT:ICF ^
    /OUT:"%OUTDIR%\mhw_hfi.dll"

if %ERRORLEVEL% NEQ 0 (
    echo.
    echo ===== BUILD FAILED =====
    exit /b 1
)

echo.
echo ===== BUILD SUCCESS =====
echo Output: %OUTDIR%\mhw_hfi.dll
exit /b 0
