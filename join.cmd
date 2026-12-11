@echo off
rem Set UE to your UE 5.8 install if it is not the default path.
if "%UE%"=="" set UE=C:\Program Files\Epic Games\UE_5.8
set PROJ=%~dp0TheRange.uproject
set MODE=/Engine/Maps/Templates/Template_Default?game=/Script/TheRange.OverwatchGameMode
set Q=sg.ResolutionQuality=100,sg.ViewDistanceQuality=4,sg.AntiAliasingQuality=4,sg.ShadowQuality=4,sg.GlobalIlluminationQuality=4,sg.ReflectionQuality=4,sg.PostProcessQuality=4,sg.TextureQuality=4,sg.EffectsQuality=4,sg.FoliageQuality=4,sg.ShadingQuality=4,r.ScreenPercentage=100,r.ViewDistanceScale=4,r.SkeletalMeshLODBias=-1,r.StaticMeshLODDistanceScale=0.5,r.MotionBlurQuality=0,r.Shadow.DistanceScale=3,r.Lumen.ScreenProbeGather.RadianceCache=1,r.Lumen.Reflections.Allow=1,r.Streaming.PoolSize=2500,r.Tonemapper.Sharpen=0.6
rem Join: join.cmd <host ip>  (127.0.0.1 for a second window on the same machine). You get the spotting scope.
set HOST=%1
if "%HOST%"=="" set HOST=127.0.0.1
"%UE%\Engine\Binaries\Win64\UnrealEditor.exe" "%PROJ%" %HOST% -game -windowed -ResX=1920 -ResY=1080 -LiveCoding=false -dpcvars=%Q% -log
