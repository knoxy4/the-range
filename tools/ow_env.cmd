@echo off
rem Shared by solo/host/join.cmd: finds the engine and picks the scalability preset. Sets UE, PROJ, MODE and Q, or exits 1.
rem Engine: %UE% if set, else the Epic launcher's registry entry for 5.8, else the launcher's install list, else the default path.
if not "%UE%"=="" goto haveue
for /f "tokens=2,*" %%A in ('reg query "HKLM\SOFTWARE\EpicGames\Unreal Engine\5.8" /v InstalledDirectory 2^>nul ^| find "InstalledDirectory"') do set "UE=%%B"
if "%UE%"=="" for /f "usebackq delims=" %%A in (`powershell -NoProfile -Command "try { (Get-Content -Raw \"$env:ProgramData\Epic\UnrealEngineLauncher\LauncherInstalled.dat\" | ConvertFrom-Json).InstallationList | Where-Object { $_.AppName -eq 'UE_5.8' } | Select-Object -First 1 -ExpandProperty InstallLocation } catch {}"`) do set "UE=%%A"
if "%UE%"=="" set "UE=C:\Program Files\Epic Games\UE_5.8"
:haveue
if not exist "%UE%\Engine\Binaries\Win64\UnrealEditor.exe" (
  echo UnrealEditor.exe not found under "%UE%".
  echo Set UE to your UE 5.8 folder first, for example:  set UE=D:\Epic Games\UE_5.8
  exit /b 1
)
set "PROJ=%~dp0..\TheRange.uproject"
set "MODE=/Engine/Maps/Templates/Template_Default?game=/Script/TheRange.OverwatchGameMode"
rem Presets: look (default) = everything at max, the README frames; play = scalability 3 and engine LOD defaults.
if /i "%OW_PRESET%"=="play" (
  set "Q=sg.ResolutionQuality=100,sg.ViewDistanceQuality=3,sg.AntiAliasingQuality=3,sg.ShadowQuality=3,sg.GlobalIlluminationQuality=3,sg.ReflectionQuality=3,sg.PostProcessQuality=3,sg.TextureQuality=3,sg.EffectsQuality=3,sg.FoliageQuality=3,sg.ShadingQuality=3,r.MotionBlurQuality=0,r.Tonemapper.Sharpen=0.6"
) else (
  set "Q=sg.ResolutionQuality=100,sg.ViewDistanceQuality=4,sg.AntiAliasingQuality=4,sg.ShadowQuality=4,sg.GlobalIlluminationQuality=4,sg.ReflectionQuality=4,sg.PostProcessQuality=4,sg.TextureQuality=4,sg.EffectsQuality=4,sg.FoliageQuality=4,sg.ShadingQuality=4,r.ScreenPercentage=100,r.ViewDistanceScale=4,r.SkeletalMeshLODBias=-1,r.StaticMeshLODDistanceScale=0.5,r.MotionBlurQuality=0,r.Shadow.DistanceScale=3,r.Lumen.ScreenProbeGather.RadianceCache=1,r.Lumen.Reflections.Allow=1,r.Streaming.PoolSize=2500,r.Tonemapper.Sharpen=0.6"
)
exit /b 0
