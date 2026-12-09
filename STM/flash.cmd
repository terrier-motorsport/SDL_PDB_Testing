@echo off
rem ===========================================================================
rem  flash.cmd - build the firmware and flash it over the ST-Link (SWD)
rem
rem    flash              build Debug, then flash
rem    flash release      build Release, then flash
rem    flash nobuild      flash the last Debug build without rebuilding
rem    flash list         list the connected ST-Links and exit
rem    flash sn=XXXX      use the ST-Link with that serial number (needed when
rem                       more than one ST-Link is plugged in)
rem
rem  Needs STM32CubeCLT (compiler, CMake, Ninja, STM32_Programmer_CLI).
rem  It is found on PATH, in C:\ST\STM32CubeCLT*, or wherever the CUBECLT
rem  environment variable points.
rem ===========================================================================
setlocal EnableDelayedExpansion
cd /d "%~dp0"

set "CONFIG=Debug"
set "BUILD=1"
set "SN="
set "LIST=0"
rem cmd splits "sn=XXXX" into "sn" "XXXX", so walk the arguments one by one
:args
if "%~1"=="" goto :argsdone
if /I "%~1"=="release" set "CONFIG=Release"
if /I "%~1"=="debug"   set "CONFIG=Debug"
if /I "%~1"=="nobuild" set "BUILD=0"
if /I "%~1"=="list"    set "LIST=1"
if /I "%~1"=="sn" (
    set "SN=%~2"
    shift
)
shift
goto :args
:argsdone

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

if "%LIST%"=="1" (
    "%PROG%" -l st
    call :maybe_pause
    exit /b 0
)
set "CONN=port=SWD mode=UR reset=HWrst"
if defined SN set "CONN=port=SWD sn=%SN% mode=UR reset=HWrst"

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
"%PROG%" -c %CONN% -w "%ELF%" -v -rst || goto :flashfail

echo.
echo === Flashed OK. Open the ST-Link COM port at 115200 and type 'info'. ===
call :maybe_pause
exit /b 0

:flashfail
echo.
echo Could not reach the chip. Check that the board is powered (the PDB needs
echo 12 V; the ST-Link does not power it), the cable is seated the right way,
echo and the right ST-Link is used. Connected ST-Links:
"%PROG%" -l st
echo If more than one is listed, run:  flash sn=SERIAL  (the serial number above)
goto :fail

:fail
echo.
echo === FAILED ===
call :maybe_pause
exit /b 1

rem Keep the window open when the script was double-clicked in Explorer
:maybe_pause
echo %cmdcmdline% | find /i "%~nx0" >nul && pause
exit /b 0
