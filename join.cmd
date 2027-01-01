@echo off
rem Join: join.cmd <host's LAN ip>. You get the spotting scope. Set OW_PRESET=play for the lighter preset.
setlocal
if "%~1"=="" (
  echo Usage: join.cmd ^<host's LAN ip^>   for example  join.cmd 192.168.1.20
  echo For a second window on the same machine use that machine's LAN ip too: 127.0.0.1 fails on some setups.
  exit /b 1
)
call "%~dp0tools\ow_env.cmd" || exit /b 1
"%UE%\Engine\Binaries\Win64\UnrealEditor.exe" "%PROJ%" %~1 -game -windowed -ResX=1920 -ResY=1080 -LiveCoding=false -dpcvars=%Q% -log
