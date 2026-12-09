@echo off
rem ===========================================================================
rem  flash.cmd - build the firmware and flash it over the ST-Link (SWD)
rem
rem    flash              build Debug, then flash
rem    flash release      build Release, then flash
rem    flash nobuild      flash the last Debug build without rebuilding
rem
rem  Needs STM32CubeCLT (compiler, CMake, Ninja, STM32_Programmer_CLI).
rem  It is found on PATH, in C:\ST\STM32CubeCLT*, or wherever the CUBECLT
rem  environment variable points.
rem ===========================================================================
setlocal EnableDelayedExpansion
cd /d "%~dp0"

set "CONFIG=Debug"
set "BUILD=1"
for %%A in (%*) do (
    if /I "%%~A"=="release" set "CONFIG=Release"
    if /I "%%~A"=="debug"   set "CONFIG=Debug"
    if /I "%%~A"=="nobuild" set "BUILD=0"
)

rem --- locate STM32CubeCLT and put its tools on PATH for this script --------
if not defined CUBECLT (
    for /d %%D in ("C:\ST\STM32CubeCLT*") do set "CUBECLT=%%~fD"
)
if defined CUBECLT (
    set "PATH=!CUBECLT!\GNU-tools-for-STM32\bin;!CUBECLT!\CMake\bin;!CUBECLT!\Ninja\bin;!CUBECLT!\STM32CubeProgrammer\bin;!PATH!"
)

set "PROG="
for %%P in (STM32_Programmer_CLI.exe) do set "PROG=%%~$PATH:P"
if not defined PROG if exist "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe" set "PROG=C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
if not defined PROG (
    echo ERROR: STM32_Programmer_CLI.exe not found.
    echo        Install STM32CubeCLT, or set CUBECLT to its install folder.
    goto :fail
)

rem --- build -----------------------------------------------------------------
if "%BUILD%"=="1" (
    where cmake >nul 2>&1 || (echo ERROR: cmake not found. Install STM32CubeCLT. & goto :fail)
    where arm-none-eabi-gcc >nul 2>&1 || (echo ERROR: arm-none-eabi-gcc not found. Install STM32CubeCLT. & goto :fail)
    if not exist "build\%CONFIG%\build.ninja" (
        echo === Configuring %CONFIG% ===
        cmake --preset %CONFIG% || goto :fail
    )
    echo === Building %CONFIG% ===
    cmake --build "build\%CONFIG%" || goto :fail
)

set "ELF=build\%CONFIG%\SDL_PDB_Fall2026.elf"
if not exist "%ELF%" (
    echo ERROR: %ELF% not found. Run without "nobuild" first.
    goto :fail
)

rem --- flash: connect under reset, write, verify, run ---------------------------
echo === Flashing %ELF% ===
"%PROG%" -c port=SWD mode=UR reset=HWrst -w "%ELF%" -v -rst || goto :fail

echo.
echo === Flashed OK. Open the ST-Link COM port at 115200 and type 'info'. ===
call :maybe_pause
exit /b 0

:fail
echo.
echo === FAILED ===
call :maybe_pause
exit /b 1

rem Keep the window open when the script was double-clicked in Explorer
:maybe_pause
echo %cmdcmdline% | find /i "%~nx0" >nul && pause
exit /b 0
