@echo off
rem Host a listen server: you take the rifle, the second player in gets the spotting scope. Set OW_PRESET=play for the lighter preset.
setlocal
call "%~dp0tools\ow_env.cmd" || exit /b 1
"%UE%\Engine\Binaries\Win64\UnrealEditor.exe" "%PROJ%" %MODE%?listen -game -fullscreen -ResX=2560 -ResY=1440 -LiveCoding=false -dpcvars=%Q%,ow.Debug=0 -log
