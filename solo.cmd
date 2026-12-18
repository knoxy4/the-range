@echo off
rem Solo: rifle seat alone (solo.cmd 2 = spotter seat). Debug readout on. Set OW_PRESET=play for the lighter preset.
setlocal
call "%~dp0tools\ow_env.cmd" || exit /b 1
set ROLE=%1
if "%ROLE%"=="" set ROLE=1
"%UE%\Engine\Binaries\Win64\UnrealEditor.exe" "%PROJ%" %MODE% -game -fullscreen -ResX=2560 -ResY=1440 -LiveCoding=false -dpcvars=%Q%,ow.Role=%ROLE%,ow.Debug=1,roll.Cam=2 -log
