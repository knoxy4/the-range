@echo off
rem Set UE to your UE 5.8 install if it is not the default path.
if "%UE%"=="" set UE=C:\Program Files\Epic Games\UE_5.8
set PROJ=%~dp0TheRange.uproject
set MODE=/Engine/Maps/Templates/Template_Default?game=/Script/TheRange.OverwatchGameMode
set Q=sg.ResolutionQuality=100,sg.ViewDistanceQuality=4,sg.AntiAliasingQuality=4,sg.ShadowQuality=4,sg.GlobalIlluminationQuality=4,sg.ReflectionQuality=4,sg.PostProcessQuality=4,sg.TextureQuality=4,sg.EffectsQuality=4,sg.FoliageQuality=4,sg.ShadingQuality=4,r.ScreenPercentage=100,r.ViewDistanceScale=4,r.SkeletalMeshLODBias=-1,r.StaticMeshLODDistanceScale=0.5,r.MotionBlurQuality=0,r.Shadow.DistanceScale=3,r.Lumen.ScreenProbeGather.RadianceCache=1,r.Lumen.Reflections.Allow=1,r.Streaming.PoolSize=2500,r.Tonemapper.Sharpen=0.6
rem Solo: rifle seat alone (solo.cmd 2 = spotter seat). Debug readout on.
set ROLE=%1
if "%ROLE%"=="" set ROLE=1
"%UE%\Engine\Binaries\Win64\UnrealEditor.exe" "%PROJ%" %MODE% -game -fullscreen -ResX=2560 -ResY=1440 -LiveCoding=false -dpcvars=%Q%,ow.Role=%ROLE%,ow.Debug=1,roll.Cam=2 -log
