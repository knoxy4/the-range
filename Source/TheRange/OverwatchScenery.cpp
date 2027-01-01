#include "OverwatchGame.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "OverwatchBallistics.h"
#include "OverwatchFx.h"
#include "OverwatchMaterials.h"
#include "TheRange.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "StaticMeshResources.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"

/**
 * The valley dressed: everything that is not a target and not the hide. Built on every machine from the seed (the range
 * actor is replicated; this runs in its Build), so host and client see the same bush in the same place. Nothing here is
 * gameplay - the scrub has no collision and the compound walls are off every shot line - except the wind tells: the smoke
 * column, the drifting dust, and the mirage, which are the spotter's read when the sock is out of the glass.
 *
 * Assets are what is already in the project: StarterContent (bush, rock, heat distortion, basic shapes), the Vehicle
 * Variety Pack, ROLL's block master for the mud walls. No Fab landscape yet - that needs a pack in Content/Fab and an
 * editor import; the heightfield in OverwatchGame.cpp stays the ground.
 */
namespace
{
	TAutoConsoleVariable<float> CvScenery(TEXT("ow.Scenery"), 1.f, TEXT("Vegetation and boulder density scale (0 = bare valley, the M1 look)."));
	TAutoConsoleVariable<float> CvMirage(TEXT("ow.Mirage"), 1.f, TEXT("Heat shimmer strength (post-process boil on everything past 300 m, scaled to the scope's FOV so it is an angle: 1 = ~0.2 mil at full depth). 0 = off."));
	TAutoConsoleVariable<float> CvSunPitch(TEXT("ow.SunPitch"), -24.f, TEXT("Sun elevation, degrees (negative = above the horizon, UE light pitch). -24 is mid-morning."));
	TAutoConsoleVariable<float> CvSunYaw(TEXT("ow.SunYaw"), 35.f, TEXT("Sun azimuth, degrees: 0 = behind the hide lighting the targets' faces, 90 = from the right."));
	TAutoConsoleVariable<float> CvHaze(TEXT("ow.Haze"), 1.f, TEXT("Aerial perspective scale: fog density at 1 = clear high desert; 2 = dusty afternoon."));
	TAutoConsoleVariable<float> CvHour(TEXT("ow.Hour"), 16.5f, TEXT("Local solar time 5-19; drives sun height, bearing, colour and strength, and the mirage's heat. 16.5 = the hero hour: sun ~21 deg up from the right rear, long relief shadows, the ground still hot. -1 = use ow.SunPitch / ow.SunYaw as set."));
	TAutoConsoleVariable<float> CvAerial(TEXT("ow.Aerial"), 1.5f, TEXT("Sky-atmosphere aerial perspective distance scale (1 = physical; higher = the blue veil of a dusty valley comes in sooner)."));
	TAutoConsoleVariable<float> CvAerialDesat(TEXT("ow.AerialDesat"), 0.35f, TEXT("Colour lost to the air at 2 km (0..1): far ground goes grey-blue, the near bay keeps its colour."));
	TAutoConsoleVariable<float> CvMirageHeat(TEXT("ow.MirageHeat"), -1.f, TEXT("Ground heat 0..1 for the mirage; -1 = from the clock (ow.Hour): the ground lags the sun, peaking ~13:30 and still hot at 16:30, so a low raking sun keeps a working boil. Dawn is crisp, a strong wind mixes it out."));
	TAutoConsoleVariable<int32> CvExposureLock(TEXT("ow.ExposureLock"), 1, TEXT("1 = the valley's exposure is fixed at ow.ExposureLevel (the sand never pumps as the view crosses sky and shadow; the bullet-cam grades from a known base); 0 = histogram auto-exposure 0.6-3.0."));
	TAutoConsoleVariable<float> CvExposureLevel(TEXT("ow.ExposureLevel"), 1.2f, TEXT("With ow.ExposureLock 1: the scene luminance mapped to mid-grey (auto-exposure min = max). Lower = brighter frame. [UNTESTED: tune on the hero frames]"));
	TAutoConsoleVariable<float> CvContact(TEXT("ow.ContactShadow"), 0.04f, TEXT("Sun contact-shadow length, fraction of the screen (0 = off): rocks and bodies sit on the ground instead of floating."));
	TAutoConsoleVariable<int32> CvFab(TEXT("ow.Fab"), 1, TEXT("1 = dress the valley with the scanned Fab/Megascans meshes and ground when they are in the project; 0 = StarterContent and block textures only."));
	TAutoConsoleVariable<int32> CvFabMaxTex(TEXT("ow.FabMaxTex"), 2048, TEXT("Largest mip the scanned Fab textures may stream (8K scans: 8192). 2048 = a 6.5 m ground tile at ~315 px/m, a cliff at 2K; 0 = no cap. Their 8K mips were most of the VRAM overrun."));
	TAutoConsoleVariable<int32> CvVramSaver(TEXT("ow.VramSaver"), 1, TEXT("1 = trim the renderer's fixed GPU pools for the valley (memreport 2026-11-22: shadow page pool 1 GB, volumetric fog 2x240 MB, TSR history 460 MB, Nanite pool 528 MB); 0 = engine/scalability defaults."));
	TAutoConsoleVariable<float> CvMemReport(TEXT("ow.MemReportAt"), 0.f, TEXT("Seconds into the run to write a memreport -full (Saved/Profiling/MemReports); 0 = never."));
	TAutoConsoleVariable<float> CvWallYaw(TEXT("ow.WallYaw"), 0.f, TEXT("Extra yaw on every wall piece, degrees (180 if the faces come in turned into the hill)."));
	TAutoConsoleVariable<int32> CvFabWalls(TEXT("ow.FabWalls"), 0, TEXT("1 = scanned Fab cliffs, ledges and toe rocks set into the walls when they are in the project; 0 = none (ow.Walls keeps the built faces)."));
	TAutoConsoleVariable<int32> CvWalls(TEXT("ow.Walls"), 0, TEXT("1 = set the sculpted rock-face meshes (Content/Overwatch/Walls) into the side and far walls; 0 = bare heightfield walls. Off: on 2026-12-17 the 304 pieces drew as flat untextured slabs standing out of the cliffs; the eroded heightfield is the wall until they get their paint."));
	TAutoConsoleVariable<FString> CvLookCam(TEXT("ow.LookCam"), TEXT(""), TEXT("Look-dev camera: 'x:y:z:pitch:yaw:fov' (metres, degrees) takes the local view from the seat; empty = the seat. For frames of places the rifle never faces."));
	TAutoConsoleVariable<float> CvLookCamHold(TEXT("ow.LookCamHold"), 8.f, TEXT("Seconds each ow.LookCam shot is held when several are given ('|'-separated)."));
	TAutoConsoleVariable<float> CvLookCamStart(TEXT("ow.LookCamStart"), 0.f, TEXT("Seconds after the valley is dressed before the first ow.LookCam shot of a sequence."));
	TAutoConsoleVariable<float> CvSway(TEXT("ow.FoliageSway"), 1.f, TEXT("Scrub sway in the session wind (0 = still)."));

	/** Sun from the clock: a high-desert autumn day, noon ~55 deg up. Pitch is UE light pitch (negative = above). */
	void SunFromHour(float& Pitch, float& Yaw, float& Elev)
	{
		const float H = CvHour.GetValueOnGameThread();
		if (H < 0.f)
		{
			Pitch = CvSunPitch.GetValueOnGameThread();
			Yaw = CvSunYaw.GetValueOnGameThread();
			Elev = -Pitch;
			return;
		}
		const float T = FMath::Clamp((H - 6.f) / 12.f, 0.f, 1.f);
		Elev = FMath::Max(55.f * FMath::Sin(T * PI), 2.f);
		Pitch = -Elev;
		Yaw = 15.f + (H - 12.f) * 10.f;   // mostly over the shooter's shoulder, swinging right through the afternoon: the right wall's shadow stays off the wadi
	}
}

namespace OverwatchScenery
{
	float SunElevation() { float P, Y, E; SunFromHour(P, Y, E); return E; }

	float GroundHeat()
	{
		// The mirage is the ground heating the air above it, and the ground lags the sun by a couple of hours: it peaks after
		// midday and is still cooking in the late afternoon while the light is already low and raking. On the clock, a bump
		// over 07:00-20:00 peaking ~13:30; with the sun set by hand (ow.Hour -1), the old reading off the sun's height.
		const float H = CvHour.GetValueOnGameThread();
		if (H < 0.f) { return FMath::Lerp(0.15f, 1.f, FMath::Clamp(SunElevation() / 45.f, 0.f, 1.f)); }
		const float Bump = FMath::Max(FMath::Sin((H - 7.f) / 13.f * PI), 0.f);
		return 0.15f + 0.85f * FMath::Pow(Bump, 0.7f);
	}
}

namespace
{

	const FColor MudColor(156, 130, 96);
	const FColor MudDark(118, 96, 68);
	const FColor TrackColor(124, 104, 78);
	const FColor Rust(110, 70, 40);

	UStaticMesh* Mesh(const TCHAR* Path) { return LoadObject<UStaticMesh>(nullptr, Path); }
}

namespace
{
	/** The way a rock face looks (XY, unit): the mean of its LOD0 vertex normals, which a one-sided scan of a cliff leans hard
	 *  toward its open side. Lumps with no clear face return zero; callers then spin them freely. */
	FVector2D ScanFacing(UStaticMesh* M)
	{
		static TMap<UStaticMesh*, FVector2D> Cache;
		if (const FVector2D* Hit = Cache.Find(M)) { return *Hit; }
		FVector Sum = FVector::ZeroVector;
		if (const FStaticMeshRenderData* R = M ? M->GetRenderData() : nullptr)
		{
			if (R->LODResources.Num() > 0)
			{
				const FStaticMeshVertexBuffer& V = R->LODResources[0].VertexBuffers.StaticMeshVertexBuffer;
				const uint32 N = V.GetNumVertices();
				const uint32 Step = FMath::Max<uint32>(1, N / 20000);
				for (uint32 I = 0; I < N; I += Step) { Sum += FVector(V.VertexTangentZ(I)); }
			}
		}
		const FVector2D Xy(Sum.X, Sum.Y);
		const double Len = Xy.Size(), Tot = FMath::Max(Sum.Size(), 1.0);
		const FVector2D Out = (Len / Tot > 0.25) ? Xy / Len : FVector2D::ZeroVector;
		Cache.Add(M, Out);
		UE_LOG(LogTheRange, Display, TEXT("OW scenery: %s faces (%.2f, %.2f), lean %.2f."), M ? *M->GetName() : TEXT("?"), Out.X, Out.Y, Len / Tot);
		return Out;
	}
}
void AOverwatchRange::ApplySway(UMeshComponent* C, bool bRigid)
{
	UStaticMeshComponent* Sm = Cast<UStaticMeshComponent>(C);
	if (!Sm || !Sm->GetStaticMesh() || (!bRigid && CvSway.GetValueOnGameThread() <= 0.f)) { return; }
	const float Height = FMath::Max(float(Sm->GetStaticMesh()->GetBounds().BoxExtent.Z * 2.0), 20.f);
	for (int32 Slot = 0; Slot < Sm->GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* Orig = Sm->GetMaterial(Slot);
		if (!Orig) { continue; }
		// Pick the plant's own maps out of whatever its material uses: base colour and normal by the usual naming.
		TArray<UTexture*> Used;
		Orig->GetUsedTextures(Used);
		UTexture* Alb = nullptr; UTexture* Nrm = nullptr;
		for (UTexture* T : Used)
		{
			if (!T) { continue; }
			const FString N = T->GetName().ToLower();
			const bool bN = N.EndsWith(TEXT("_n")) || N.Contains(TEXT("normal"));
			const bool bA = N.EndsWith(TEXT("_d")) || N.EndsWith(TEXT("_b")) || N.Contains(TEXT("basecolor")) || N.Contains(TEXT("albedo")) || N.Contains(TEXT("diffuse"));
			if (bN && !Nrm) { Nrm = T; }
			else if (bA && !Alb) { Alb = T; }
		}
		UMaterialInterface* SwayMat = OverwatchMaterials::Sway(Alb, Nrm, bRigid);
		if (!SwayMat) { return; }
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(SwayMat, this);
		Paint->SetScalarParameterValue(TEXT("Height"), Height);
		Paint->SetScalarParameterValue(TEXT("InvHeight"), 1.f / Height);   // rock: the toe band where soil creeps up
		Paint->SetVectorParameterValue(TEXT("Tint"), bRigid ? FLinearColor(1.f, 1.f, 1.f) : FLinearColor(0.55f, 0.5f, 0.42f));   // dry scrub reads as dark specks on pale ground from the hide (the bleached tint vanished into the floor)
		Sm->SetMaterial(Slot, Paint);
		if (!bRigid) { SwayPaints.Add(Paint); }
		UE_LOG(LogTheRange, Display, TEXT("OW scenery: sway on %s slot %d (albedo %s, normal %s, %.0f cm)."), *Sm->GetStaticMesh()->GetName(), Slot, Alb ? *Alb->GetName() : TEXT("-"), Nrm ? *Nrm->GetName() : TEXT("-"), Height);
	}
	Sm->bEvaluateWorldPositionOffset = true;
	Sm->SetWorldPositionOffsetDisableDistance(60000);
}

void AOverwatchRange::Dress()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	const float Density = FMath::Clamp(CvScenery.GetValueOnGameThread(), 0.f, 3.f);
	// VRAM, renderer side: the fixed pools, not the textures, were most of the 7.9 GB (rhi.DumpResourceMemory). Each cut is
	// sized to what this scene uses: one sun, a static valley, 1440p.
	if (CvVramSaver.GetValueOnGameThread() != 0)
	{
		auto Set = [](const TCHAR* Name, int32 V) { if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) { C->Set(V, ECVF_SetByCode); } };
		Set(TEXT("r.Shadow.Virtual.MaxPhysicalPages"), 2048);        // 1 GB -> 512 MB; one directional light over open ground
		Set(TEXT("r.VolumetricFog.GridPixelSize"), 12);               // 2 x 240 MB -> ~2 x 80 MB; the fog is soft at any grid
		Set(TEXT("r.VolumetricFog.GridSizeZ"), 96);
		Set(TEXT("r.TSR.History.ScreenPercentage"), 150);             // 460 MB -> ~260 MB; 200 is the Epic default
		Set(TEXT("r.Nanite.Streaming.StreamingPoolSize"), 384);       // 528 MB -> 384 MB; two scanned rocks and the scree
		UE_LOG(LogTheRange, Display, TEXT("OW scenery: VRAM saver on (VSM pages 2048, fog grid 12/96, TSR history 150, Nanite pool 384)."));
	}
	// VRAM: cap every scanned Fab texture's top mip before anything uses it. Megascans ship 8K (64 MB+ per BC map at the top
	// mip alone, three maps per scan); from the hide the ground and the walls never need more than 2K, and the scope sees them
	// at 1 km+. Runtime LOD bias only: nothing on disk changes, ow.FabMaxTex 0 restores full resolution.
	if (const int32 MaxTex = CvFabMaxTex.GetValueOnGameThread(); MaxTex > 0)
	{
		int32 Capped = 0;
		int64 Saved = 0;
		for (UObject* O : OverwatchMaterials::FindFab(UTexture2D::StaticClass(), { TEXT("Megascans") }))
		{
			UTexture2D* T = Cast<UTexture2D>(O);
			if (!T) { continue; }
			const FIntPoint Imp = T->GetImportedSize();   // the source size: GetSizeX can read 0 before a streamed texture has its platform data
			const int32 Size = FMath::Max3(Imp.X, Imp.Y, FMath::Max(T->GetSizeX(), T->GetSizeY()));
			if (Capped == 0 && Saved == 0) { UE_LOG(LogTheRange, Display, TEXT("OW scenery: Fab texture %s %dx%d (imported %dx%d) vt=%d lodbias=%d"), *T->GetName(), T->GetSizeX(), T->GetSizeY(), Imp.X, Imp.Y, T->VirtualTextureStreaming ? 1 : 0, T->LODBias); }
			int32 Bias = 0;
			while ((Size >> Bias) > MaxTex) { ++Bias; }
			if (Bias <= T->LODBias) { continue; }
			Saved += (int64(Size) * Size - int64(Size >> Bias) * (Size >> Bias)) * 4 / 3;   // ~1 B/texel BC7, mip chain
			T->LODBias = Bias;
			T->UpdateCachedLODBias();
			T->UpdateResource();
			++Capped;
		}
		UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d Fab textures capped at %d (top mips worth ~%lld MB dropped)."), Capped, MaxTex, Saved / (1024 * 1024));
		if (Capped == 0) { UE_LOG(LogTheRange, Display, TEXT("OW scenery: Fab texture search found %d."), OverwatchMaterials::FindFab(UTexture::StaticClass(), { TEXT("Megascans") }).Num()); }
	}
	FRandomStream R(Seed * 11 + 5);

	UMaterialInstanceDynamic* Mud = Chip(MudColor, TEXT("T_dirt"), 0.006f, 0.9f, 0.95f);
	UMaterialInstanceDynamic* MudD = Chip(MudDark, TEXT("T_dirt"), 0.006f, 0.9f, 0.95f);
	UMaterialInstanceDynamic* Track = Chip(TrackColor, TEXT("T_dirt"), 0.004f, 1.0f, 0.95f);
	UMaterialInstanceDynamic* Ink = Chip(FColor(10, 9, 8), TEXT("T_fine"), 0.02f, 0.f, 0.8f);
	UMaterialInstanceDynamic* Wood = Chip(FColor(92, 72, 50), TEXT("T_bark"), 0.01f, 0.9f, 0.9f);
	UMaterialInstanceDynamic* Metal = Chip(Rust, TEXT("T_fine"), 0.02f, 0.3f, 0.7f);

	auto NoBay = [this](float X, float Y) -> bool
	{
		// Keep the shot lines and the near bay clean: nothing within 25 m along / 12 m across a plate, nothing in the zoo lanes.
		for (const FPlate& P : PlateList) { if (FMath::Abs(X - P.Center.X) < 2500.f && FMath::Abs(Y - P.Center.Y) < 1400.f) { return false; } }
		if (X > 30000.f && X < 62000.f && FMath::Abs(Y) < 5000.f) { return false; }
		if (X < 2000.f) { return false; }
		return true;
	};

	// ---------------------------------------------------------------------------------------------------- light and air
	{
		float SunPitch = 0.f, SunYaw = 0.f, SunElev = 0.f;
		SunFromHour(SunPitch, SunYaw, SunElev);
		// Low sun: warmer, weaker, longer shadows, rim light on the bodies. High sun: white and flat (the game look).
		const float Up = FMath::Clamp(SunElev / 40.f, 0.f, 1.f);
		ADirectionalLight* Sun = nullptr;
		for (TActorIterator<ADirectionalLight> It(World); It; ++It) { Sun = *It; break; }
		if (!Sun) { Sun = World->SpawnActor<ADirectionalLight>(FVector(0.f, 0.f, HideTopZ + 1000.f), FRotator(SunPitch, SunYaw, 0.f)); }
		if (Sun)
		{
			Sun->SetActorRotation(FRotator(SunPitch, SunYaw, 0.f));
			if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				L->SetMobility(EComponentMobility::Movable);
				L->SetIntensity(FMath::Lerp(6.f, 10.f, Up));
				L->SetUseTemperature(true);
				L->SetTemperature(FMath::Lerp(4300.f, 5600.f, FMath::Sqrt(Up)));
				L->ContactShadowLength = FMath::Clamp(CvContact.GetValueOnGameThread(), 0.f, 0.2f);
				L->ContactShadowLengthInWS = false;
				L->ContactShadowCastingIntensity = 1.f;
				L->ContactShadowNonCastingIntensity = 0.f;
				L->SetLightColor(FLinearColor(1.f, 0.97f, 0.92f));
				L->SetAtmosphereSunLight(true);
				L->SetEnableLightShaftBloom(true);
				L->SetBloomScale(0.12f);
				L->SetVolumetricScatteringIntensity(1.6f);
				L->SetLightSourceAngle(0.6f);
				L->SetDynamicShadowDistanceMovableLight(40000.f);
				L->SetDynamicShadowCascades(4);
				L->SetCascadeDistributionExponent(2.2f);
				L->SetShadowDistanceFadeoutFraction(0.1f);
				L->FarShadowDistance = 300000.f;
				L->FarShadowCascadeCount = 2;
				L->MarkRenderStateDirty();
			}
		}

		AExponentialHeightFog* Fog = nullptr;
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It) { Fog = *It; break; }
		if (!Fog) { Fog = World->SpawnActor<AExponentialHeightFog>(FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator); }
		if (Fog && Fog->GetComponent())
		{
			UExponentialHeightFogComponent* F = Fog->GetComponent();
			const float Haze = FMath::Clamp(CvHaze.GetValueOnGameThread(), 0.f, 4.f);
			F->SetFogDensity(0.005f * Haze);   // 0.011 was a white wall at naked eye once the sky atmosphere's own aerial perspective was on
			F->SetFogHeightFalloff(0.08f);
			F->SetFogInscatteringColor(FLinearColor(0.78f, 0.74f, 0.66f));
			F->SetDirectionalInscatteringColor(FLinearColor(1.f, 0.92f, 0.78f));
			F->SetDirectionalInscatteringExponent(8.f);
			F->SetDirectionalInscatteringStartDistance(20000.f);
			F->SetStartDistance(3000.f);
			F->SetFogMaxOpacity(0.92f);
			F->SetVolumetricFog(true);
			F->SetVolumetricFogScatteringDistribution(0.35f);
			F->SetVolumetricFogAlbedo(FColor(235, 225, 205));
			F->SetVolumetricFogExtinctionScale(0.9f);
			F->SetVolumetricFogDistance(60000.f);
			F->MarkRenderStateDirty();
		}

		// Aerial perspective: the template's sky atmosphere does the physical blue shift with distance; scale it so 1500 m
		// reads as far, not as a small 400 m. The post material below takes the colour out on top (OwAerial).
		for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
		{
			if (USkyAtmosphereComponent* A = It->GetComponent())
			{
				A->SetAerialPespectiveViewDistanceScale(FMath::Clamp(CvAerial.GetValueOnGameThread(), 0.f, 20.f));
				A->SetHeightFogContribution(1.f);
				A->MarkRenderStateDirty();
			}
		}

		ASkyLight* Sky = nullptr;
		for (TActorIterator<ASkyLight> It(World); It; ++It) { Sky = *It; break; }
		if (!Sky) { Sky = World->SpawnActor<ASkyLight>(FVector(0.f, 0.f, HideTopZ), FRotator::ZeroRotator); }
		if (Sky && Sky->GetLightComponent())
		{
			USkyLightComponent* S = Sky->GetLightComponent();
			S->SetMobility(EComponentMobility::Movable);
			S->bRealTimeCapture = true;
			S->SetIntensity(1.f);
			S->SetLowerHemisphereColor(FLinearColor(0.32f, 0.27f, 0.2f));
			S->MarkRenderStateDirty();
		}

		// The grade: a touch of bloom, a slow eye, a vignette the tube already implies, grain and fringe at the edge like glass.
		if (APostProcessVolume* Pp = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Pp->bUnbound = true;
			Pp->Priority = 5.f;
			FPostProcessSettings& P = Pp->Settings;
			P.bOverride_BloomIntensity = true; P.BloomIntensity = 0.45f;
			P.bOverride_BloomThreshold = true; P.BloomThreshold = 1.2f;
			P.bOverride_AutoExposureMethod = true; P.AutoExposureMethod = AEM_Histogram;
			// Exposure locked by default (ow.ExposureLock): min = max pins the histogram's target, so the frame never pumps and
			// the sand holds one value from the hide to the glass; the bullet-cam's grade then starts from a known base.
			const bool bLock = CvExposureLock.GetValueOnGameThread() != 0;
			const float Level = FMath::Clamp(CvExposureLevel.GetValueOnGameThread(), 0.05f, 20.f);
			P.bOverride_AutoExposureMinBrightness = true; P.AutoExposureMinBrightness = bLock ? Level : 0.6f;
			P.bOverride_AutoExposureMaxBrightness = true; P.AutoExposureMaxBrightness = bLock ? Level : 3.0f;
			P.bOverride_AutoExposureSpeedUp = true; P.AutoExposureSpeedUp = 4.f;
			P.bOverride_AutoExposureSpeedDown = true; P.AutoExposureSpeedDown = 1.2f;
			P.bOverride_AutoExposureBias = true; P.AutoExposureBias = 0.3f;
			P.bOverride_VignetteIntensity = true; P.VignetteIntensity = 0.38f;
			P.bOverride_FilmGrainIntensity = true; P.FilmGrainIntensity = 0.12f;
			P.bOverride_SceneFringeIntensity = true; P.SceneFringeIntensity = 0.25f;
			P.bOverride_WhiteTemp = true; P.WhiteTemp = 6100.f;
			P.bOverride_ColorSaturation = true; P.ColorSaturation = FVector4(0.94f, 0.94f, 0.94f, 1.f);
			P.bOverride_ColorContrast = true; P.ColorContrast = FVector4(1.06f, 1.06f, 1.06f, 1.f);
			P.bOverride_ColorGainShadows = true; P.ColorGainShadows = FVector4(1.0f, 0.98f, 0.95f, 1.f);
			P.bOverride_AmbientOcclusionIntensity = true; P.AmbientOcclusionIntensity = 0.55f;
			P.bOverride_LensFlareIntensity = true; P.LensFlareIntensity = 0.f;
			P.bOverride_MotionBlurAmount = true; P.MotionBlurAmount = 0.f;
			P.bOverride_DepthOfFieldFstop = true; P.DepthOfFieldFstop = 22.f;
			// Lumen is the project's GI (DefaultEngine.ini); push its quality here so the ground bounce under a low sun fills
			// the shadow sides of rocks and walls with warm dirt light instead of flat sky blue.
			P.bOverride_DynamicGlobalIlluminationMethod = true; P.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::Lumen;
			P.bOverride_LumenSceneLightingQuality = true; P.LumenSceneLightingQuality = 2.f;
			P.bOverride_LumenFinalGatherQuality = true; P.LumenFinalGatherQuality = 2.f;
			P.bOverride_LumenSceneViewDistance = true; P.LumenSceneViewDistance = 40000.f;
			P.bOverride_LumenMaxTraceDistance = true; P.LumenMaxTraceDistance = 40000.f;
			if (UMaterialInterface* AerialMat = OverwatchMaterials::Aerial())
			{
				AerialPaint = UMaterialInstanceDynamic::Create(AerialMat, this);
				AerialPaint->SetScalarParameterValue(TEXT("Desat"), FMath::Clamp(CvAerialDesat.GetValueOnGameThread(), 0.f, 1.f));
				P.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, AerialPaint));
			}
			if (UMaterialInterface* MirageMat = OverwatchMaterials::Mirage())
			{
				MiragePaint = UMaterialInstanceDynamic::Create(MirageMat, this);
				P.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, MiragePaint));
			}
		}

		// Clouds: the template's volumetric layer if it has one, else our own - high, thin, the kind that throws no shadow on the floor.
		{
			AVolumetricCloud* Cloud = nullptr;
			for (TActorIterator<AVolumetricCloud> It(World); It; ++It) { Cloud = *It; break; }
			if (!Cloud) { Cloud = World->SpawnActor<AVolumetricCloud>(FVector::ZeroVector, FRotator::ZeroRotator); }
			if (UVolumetricCloudComponent* C = Cloud ? Cloud->FindComponentByClass<UVolumetricCloudComponent>() : nullptr)
			{
				C->SetLayerBottomAltitude(4.5f);
				C->SetLayerHeight(5.f);
				C->SetTracingStartMaxDistance(350.f);
				C->SetTracingMaxDistance(80.f);
				C->SetbUsePerSampleAtmosphericLightTransmittance(true);
				C->MarkRenderStateDirty();
			}
		}
	}

	// ---------------------------------------------------------------------------------------------- scrub and boulders
	UStaticMesh* BushMesh = Mesh(TEXT("/Game/StarterContent/Props/SM_Bush.SM_Bush"));
	UStaticMesh* RockMesh = Mesh(TEXT("/Game/StarterContent/Props/SM_Rock.SM_Rock"));
	auto Field = [&](const TCHAR* Name, UStaticMesh* M, bool bCollide) -> UHierarchicalInstancedStaticMeshComponent*
	{
		if (!M) { return nullptr; }
		UHierarchicalInstancedStaticMeshComponent* H = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, Name);
		H->SetupAttachment(RootComponent);
		H->SetStaticMesh(M);
		H->SetCastShadow(true);
		H->bAffectDistanceFieldLighting = false;
		H->SetCullDistances(0, 0);
		H->SetCollisionEnabled(bCollide ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
		if (bCollide) { H->SetCollisionProfileName(TEXT("BlockAll")); }
		H->RegisterComponent();
		Extras.Add(H);
		return H;
	};
	// Scanned Fab meshes when the pack is in the project (Megascans desert set), StarterContent otherwise. One field per mesh;
	// instances are sized to a target in cm from the mesh's own bounds, so a 4 m scanned cliff and a 1 m starter rock both land right.
	auto Pick = [](std::initializer_list<const TCHAR*> Keys) -> TArray<UStaticMesh*>
	{
		TArray<FString> K; for (const TCHAR* S : Keys) { K.Add(S); }
		TArray<UStaticMesh*> Out;
		for (UObject* O : OverwatchMaterials::FindFab(UStaticMesh::StaticClass(), K)) { if (UStaticMesh* M = Cast<UStaticMesh>(O)) { Out.Add(M); } }
		return Out;
	};
	const TArray<UStaticMesh*> FabRocks = CvFab.GetValueOnGameThread() != 0 ? Pick({ TEXT("Rock"), TEXT("Boulder"), TEXT("Ledge"), TEXT("Cliff"), TEXT("Mound") }) : TArray<UStaticMesh*>();
	const TArray<UStaticMesh*> FabShrubs = CvFab.GetValueOnGameThread() != 0 ? Pick({ TEXT("Shrub"), TEXT("Bush"), TEXT("Tumbleweed"), TEXT("Dead_Plant"), TEXT("Grass_Clump") }) : TArray<UStaticMesh*>();
	UE_LOG(LogTheRange, Display, TEXT("OW scenery: Fab rocks %d, Fab shrubs %d (0 = StarterContent)."), FabRocks.Num(), FabShrubs.Num());
	if (Density > 0.f && (FabRocks.Num() > 0 || FabShrubs.Num() > 0))
	{
		FRandomStream RF(Seed * 13 + 9);   // its own stream: the layout after it does not move when the pack comes or goes
		auto Size = [](UStaticMesh* M) { const FVector E = M->GetBounds().BoxExtent * 2.0; return FMath::Max3(float(E.X), float(E.Y), float(E.Z)); };
		TArray<UHierarchicalInstancedStaticMeshComponent*> RockFields, ShrubFields;
		for (int32 I = 0; I < FabRocks.Num(); ++I) { RockFields.Add(Field(*FString::Printf(TEXT("FabRock%d"), I), FabRocks[I], true)); }
		for (int32 I = 0; I < FabShrubs.Num(); ++I) { ShrubFields.Add(Field(*FString::Printf(TEXT("FabShrub%d"), I), FabShrubs[I], false)); }
		if (FabShrubs.Num() > 0) { BushMesh = nullptr; }
		if (FabRocks.Num() > 0) { RockMesh = nullptr; }
		int32 MadeS = 0, MadeR = 0, MadeScree = 0;
		// Scrub follows water: none in the wadi bed, thick on its banks and strips (and greener there: per-instance custom
		// data 0 = how lush, read by the sway material), sparse and dry across the open floor, moderate under the far slopes.
		for (UHierarchicalInstancedStaticMeshComponent* H : ShrubFields) { H->SetNumCustomDataFloats(1); }
		for (int32 N = 0; FabShrubs.Num() > 0 && N < 4500 * Density * 4 && MadeS < 4500 * Density; ++N)
		{
			const float X = RF.FRandRange(3000.f, 260000.f), Y = RF.FRandRange(-100000.f, 100000.f);
			const double On = OverwatchWadi::On(X), Wd = OverwatchWadi::Dist(X, Y);
			const float Lush = float((1.0 - FMath::SmoothStep(2000.0, 8000.0, Wd)) * On);
			float P = 0.22f;
			if (Wd < 1200.0 && On > 0.5) { P = 0.f; }
			else { P = FMath::Max(P, 0.95f * Lush); }
			if (X > 170000.f) { P = FMath::Max(P, 0.6f); }
			if (FMath::Abs(Y) > 60000.f) { P = FMath::Max(P, 0.5f); }
			if (RF.FRand() > P || !NoBay(X, Y)) { continue; }
			const int32 Which = RF.RandRange(0, FabShrubs.Num() - 1);
			const float Want = (RF.FRand() < 0.3f ? RF.FRandRange(40.f, 80.f) : RF.FRandRange(90.f, 220.f)) * (1.f + 0.4f * Lush);
			const float S = Want / FMath::Max(Size(FabShrubs[Which]), 1.f);
			const int32 Idx = ShrubFields[Which]->AddInstance(FTransform(FRotator(0.f, RF.FRandRange(0.f, 360.f), 0.f), FVector(X, Y, float(GroundZ(X, Y)) - 3.f), FVector(S * RF.FRandRange(0.85f, 1.15f), S * RF.FRandRange(0.85f, 1.15f), S * RF.FRandRange(0.75f, 1.1f))), false);
			ShrubFields[Which]->SetCustomDataValue(Idx, 0, Lush * RF.FRandRange(0.7f, 1.f), false);
			++MadeS;
		}
		// Rock goes where the ground is rock (slope, convex crest, height: SurfaceMix's R), never on the open floor's shot lines.
		// Scanned cliffs, big, on the steepest stone of the side and far walls so the heightfield never shows a smooth face;
		// at each one, a fan of scree from the pile scans spilling downhill; small stones scattered on the floor.
		TArray<int32> Cliffs, Piles;
		for (int32 I = 0; I < FabRocks.Num(); ++I) { (FabRocks[I]->GetPathName().Contains(TEXT("Cliff")) ? Cliffs : Piles).Add(I); }
		for (int32 I : Cliffs) { const FVector E = FabRocks[I]->GetBounds().BoxExtent * 2.0; UE_LOG(LogTheRange, Display, TEXT("OW scenery: cliff mesh %s %.0f x %.0f x %.0f cm."), *FabRocks[I]->GetName(), E.X, E.Y, E.Z); }
		if (Piles.Num() == 0) { Piles = Cliffs; }
		if (Cliffs.Num() == 0) { Cliffs = Piles; }
		auto Place = [&](int32 Which, float X, float Y, float Want, float Tilt)
		{
			const float S = Want / FMath::Max(Size(FabRocks[Which]), 1.f);
			const float Sink = float(FabRocks[Which]->GetBounds().BoxExtent.Z) * 2.f * S * 0.25f;
			RockFields[Which]->AddInstance(FTransform(FRotator(RF.FRandRange(-Tilt, Tilt), RF.FRandRange(0.f, 360.f), RF.FRandRange(-Tilt, Tilt)), FVector(X, Y, float(GroundZ(X, Y)) - Sink), FVector(S)), false);
		};
		for (int32 N = 0; FabRocks.Num() > 0 && N < 4000 * Density && MadeR < 260 * Density; ++N)
		{
			const float X = RF.FRandRange(4000.f, 300000.f), Y = RF.FRandRange(-105000.f, 105000.f);
			const bool bWall = FMath::Abs(Y) > 58000.f || X > 205000.f;
			if (!NoBay(X, Y)) { continue; }
			if (!bWall)
			{
				if (RF.FRand() > 0.08f) { continue; }
				Place(Piles[RF.RandRange(0, Piles.Num() - 1)], X, Y, RF.FRandRange(30.f, 200.f), 12.f);
				++MadeR;
				continue;
			}
			if (CvFabWalls.GetValueOnGameThread() == 0) { continue; }   // Knox: the sculpted ground is the wall; no rocks pasted on it
			const float RockW = SurfaceMix(X, Y).R;
			if (RF.FRand() > RockW * RockW) { continue; }
			Place(Cliffs[RF.RandRange(0, Cliffs.Num() - 1)], X, Y, RF.FRandRange(3500.f, 9000.f) * (0.6f + 0.4f * RockW), 8.f);   // a few big outcrops read as rock; 700 small ones read as dark slabs
			++MadeR;
			// Scree: downhill of the outcrop, toward the floor (the floor is at y = 0 and x small).
			const FVector2D Down = FMath::Abs(Y) < 58000.f ? FVector2D(-1.f, 0.f) : FVector2D(0.f, Y > 0.f ? -1.f : 1.f);
			const int32 Count = RF.RandRange(3, 7);
			for (int32 K = 0; K < Count; ++K)
			{
				const float Out = RF.FRandRange(1500.f, 6000.f);
				const FVector2D P = FVector2D(X, Y) + Down * Out + FVector2D(Down.Y, -Down.X) * RF.FRandRange(-1200.f, 1200.f);
				Place(Piles[RF.RandRange(0, Piles.Num() - 1)], P.X, P.Y, RF.FRandRange(200.f, 900.f), 15.f);
				++MadeScree;
			}
		}
		for (UHierarchicalInstancedStaticMeshComponent* H : ShrubFields) { ApplySway(H); }
		// The scans' own material instances lack the instanced-mesh usage flag (the engine drew them in its default grey-and-white
		// checker: the 'flat slabs' in Knox's frame), so the rocks get the same code-built path on their own maps, opaque and still.
		for (UHierarchicalInstancedStaticMeshComponent* H : RockFields) { ApplySway(H, true); }
		UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d Fab shrubs, %d Fab rocks (+%d scree)."), MadeS, MadeR, MadeScree);
	}

	// ------------------------------------------------------------------------------------------------------- the walls
	// Real rock faces (tools/overwatch_blender/build_walls.py: layered sandstone beds, gullies, buttresses, a ragged skyline;
	// Nanite, complex collision) set into the side and far walls in two tiers, each facing the valley, leaning back into the
	// hill with its toe sunk, so the heightfield's smooth sweep turns into stepped cliff bands. Painted with the cliff scan.
	if (CvWalls.GetValueOnGameThread() != 0)
	{
		TArray<UStaticMesh*> Pieces;
		for (const TCHAR* N : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D"), TEXT("E"), TEXT("F") })
		{
			if (UStaticMesh* M = Mesh(*FString::Printf(TEXT("/Game/Overwatch/Walls/SM_OW_Wall_%s.SM_OW_Wall_%s"), N, N))) { Pieces.Add(M); }
		}
		UMaterialInstanceDynamic* WallPaint = nullptr;
		{
			UTexture* CA = nullptr; UTexture* CN = nullptr;
			for (UObject* O : OverwatchMaterials::FindFab(UTexture::StaticClass(), { TEXT("Cliff") }))
			{
				const FString Nm = O->GetName().ToLower();
				if (!CA && Nm.EndsWith(TEXT("_b"))) { CA = Cast<UTexture>(O); }
				else if (!CN && Nm.EndsWith(TEXT("_n"))) { CN = Cast<UTexture>(O); }
			}
			if (UMaterialInterface* WM = OverwatchMaterials::Sway(CA, CN, true))
			{
				WallPaint = UMaterialInstanceDynamic::Create(WM, this);
				WallPaint->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f));
				WallPaint->SetScalarParameterValue(TEXT("InvHeight"), 1.f / 5000.f);
			}
		}
		if (Pieces.Num() > 0)
		{
			FRandomStream RW(Seed * 17 + 3);   // its own stream
			TArray<UHierarchicalInstancedStaticMeshComponent*> WallFields;
			for (int32 I = 0; I < Pieces.Num(); ++I)
			{
				UHierarchicalInstancedStaticMeshComponent* H = Field(*FString::Printf(TEXT("Wall%d"), I), Pieces[I], true);
				if (H && WallPaint) { H->SetMaterial(0, WallPaint); }
				WallFields.Add(H);
			}
			int32 Made = 0;
			const float WallYawFix = CvWallYaw.GetValueOnGameThread();
			// Side walls: the slope term starts at |y| = 600 m and is ~40 m up by 700 m, ~160 m by 800 m: tiers at ~45 and ~120 m.
			auto SetIn = [&](float X, float Y, float Yaw)
			{
				const int32 W = RW.RandRange(0, Pieces.Num() - 1);
				if (!WallFields[W]) { return; }
				const float S = RW.FRandRange(0.8f, 1.35f);
				const float H = float(Pieces[W]->GetBounds().BoxExtent.Z) * 2.f * S;
				const float G = float(GroundZ(X, Y));
				WallFields[W]->AddInstance(FTransform(FRotator(0.f, Yaw + RW.FRandRange(-12.f, 12.f), 0.f), FVector(X, Y, G - H * 0.35f), FVector(S, S, S * RW.FRandRange(0.85f, 1.2f))), false);
				++Made;
			};
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				for (const float Tier : { 68000.f, 76000.f, 84000.f, 93000.f, 102000.f })   // up the whole visible slope, not just its toe
				{
					for (float X = 15000.f + RW.FRandRange(0.f, 6000.f); X < 300000.f; X += RW.FRandRange(7000.f, 12000.f))
					{
						const float Y = Side * (Tier + RW.FRandRange(-2500.f, 2500.f));
						if (RW.FRand() < 0.2f || !NoBay(X, Y)) { continue; }
						SetIn(X, Y, Side > 0 ? 180.f + WallYawFix : WallYawFix);   // the imported face looks down +Y (FBX flips Blender's Y): left wall as is, right wall turned round
					}
				}
			}
			// The far wall beyond 2100 m: face looks back down the valley (-X).
			for (const float Tier : { 222000.f, 234000.f, 248000.f, 264000.f })
			{
				for (float Y = -95000.f + RW.FRandRange(0.f, 6000.f); Y < 95000.f; Y += RW.FRandRange(7000.f, 12000.f))
				{
					if (RW.FRand() < 0.2f) { continue; }
					SetIn(Tier + RW.FRandRange(-6000.f, 6000.f), Y, 90.f + WallYawFix);   // staggered: one straight row read as a fence
				}
			}
			UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d wall pieces from %d meshes set into the walls (paint %s)."), Made, Pieces.Num(), WallPaint ? TEXT("cliff scan") : TEXT("default"));
		}
		else
		{
			UE_LOG(LogTheRange, Display, TEXT("OW scenery: no wall meshes in /Game/Overwatch/Walls (tools/overwatch_blender/build_walls.py + import_walls.py)."));
		}
	}

	// The walls again, from Fab: scanned Megascans cliffs on the upper slopes between the built tiers (each turned so its
	// scanned face looks into the valley - ScanFacing), layered ledge rocks along the tier lips where the built pieces roll
	// flat, clusters and mud mounds at the toes so the walls run into the floor. Found by folder name; nothing until imported.
	if (CvFabWalls.GetValueOnGameThread() != 0 && CvFab.GetValueOnGameThread() != 0)
	{
		auto Find = [](std::initializer_list<const TCHAR*> Keys)
		{
			TArray<FString> K; for (const TCHAR* S : Keys) { K.Add(S); }
			TArray<UStaticMesh*> Out;
			for (UObject* O : OverwatchMaterials::FindFab(UStaticMesh::StaticClass(), K)) { if (UStaticMesh* M = Cast<UStaticMesh>(O)) { Out.Add(M); } }
			return Out;
		};
		const TArray<UStaticMesh*> FCliffs = Find({ TEXT("Cliff"), TEXT("Formation"), TEXT("Spire") });
		const TArray<UStaticMesh*> FLedges = Find({ TEXT("Ledge") });
		const TArray<UStaticMesh*> FToes = Find({ TEXT("Cluster"), TEXT("Mound"), TEXT("Pile_Rock_Small") });
		TMap<UStaticMesh*, UHierarchicalInstancedStaticMeshComponent*> Fields;
		FRandomStream RV(Seed * 19 + 7);
		int32 Made = 0;
		auto Put = [&](UStaticMesh* M, float X, float Y, const FVector2D& Into, float Want, float SinkFrac)
		{
			UHierarchicalInstancedStaticMeshComponent*& H = Fields.FindOrAdd(M);
			if (!H) { H = Field(*FString::Printf(TEXT("FabWall_%s"), *M->GetName()), M, true); if (H) { ApplySway(H, true); } }
			if (!H) { return; }
			const FVector E = M->GetBounds().BoxExtent * 2.0;
			const float S = Want / FMath::Max3(float(E.X), float(E.Y), float(E.Z));
			const FVector2D Face = ScanFacing(M);
			const float Yaw = Face.IsZero() ? RV.FRandRange(0.f, 360.f) : FMath::RadiansToDegrees(FMath::Atan2(Into.Y, Into.X) - FMath::Atan2(Face.Y, Face.X)) + RV.FRandRange(-15.f, 15.f);
			H->AddInstance(FTransform(FRotator(0.f, Yaw, 0.f), FVector(X, Y, float(GroundZ(X, Y)) - float(E.Z) * S * SinkFrac), FVector(S)), false);
			++Made;
		};
		auto Any = [&](const TArray<UStaticMesh*>& L) { return L[RV.RandRange(0, L.Num() - 1)]; };
		// Placed by the ground, not by fixed rings: wherever the wall is steep stone (cliff risers, canyon sides, spur noses) a
		// scanned cliff goes in facing straight down the fall line; ledge rocks where the stone is gentler (bench lips); toe
		// rocks where the wall meets the floor. The fall line is the ground's own gradient, so canyon walls face each other.
		auto Downhill = [&](float X, float Y)
		{
			const double D = 600.0;
			const FVector2D Gr(float(GroundZ(X + D, Y) - GroundZ(X - D, Y)), float(GroundZ(X, Y + D) - GroundZ(X, Y - D)));
			return Gr.IsNearlyZero() ? FVector2D::ZeroVector : -Gr.GetSafeNormal();
		};
		int32 Tries = 0;
		for (int32 N = 0; N < 26000 && Made < 380; ++N)
		{
			const float X = RV.FRandRange(10000.f, 330000.f), Y = RV.FRandRange(-108000.f, 108000.f);
			if (!(FMath::Abs(Y) > 50000.f || X > 200000.f) || !NoBay(X, Y)) { continue; }
			++Tries;
			const FLinearColor Mx = SurfaceMix(X, Y);
			const FVector2D Into = Downhill(X, Y);
			if (Into.IsZero()) { continue; }
			const float Rk = Mx.R;
			const double Lift = GroundZ(X, Y) - GroundZ(X + Into.X * 3000.f, Y + Into.Y * 3000.f);   // drop over 30 m downhill
			if (Rk > 0.75f && Lift > 1500.0 && FCliffs.Num() > 0 && RV.FRand() < 0.5f)
			{
				Put(Any(FCliffs), X, Y, Into, RV.FRandRange(3500.f, 8500.f), 0.45f);
			}
			else if (Rk > 0.5f && Lift > 400.0 && Lift < 1500.0 && FLedges.Num() > 0 && RV.FRand() < 0.35f)
			{
				Put(Any(FLedges), X, Y, Into, RV.FRandRange(1500.f, 3500.f), 0.45f);
			}
			else if (Rk > 0.2f && Rk < 0.5f && Lift < 400.0 && FToes.Num() > 0 && RV.FRand() < 0.12f)
			{
				Put(Any(FToes), X, Y, Into, RV.FRandRange(500.f, 1600.f), 0.5f);
			}
		}		UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d Fab wall pieces (%d cliffs, %d ledges, %d toe meshes)."), Made, FCliffs.Num(), FLedges.Num(), FToes.Num());
	}	if (Density > 0.f)
	{
		// Scrub: thick along the wadi on the left of the floor and under the far slopes, thin across the open; small tufts everywhere.
		if (UHierarchicalInstancedStaticMeshComponent* Scrub = Field(TEXT("Scrub"), BushMesh, false))
		{
			const int32 Want = FMath::RoundToInt(2600.f * Density);
			int32 Made = 0;
			for (int32 N = 0; N < Want * 3 && Made < Want; ++N)
			{
				const float X = R.FRandRange(3000.f, 260000.f);
				const float Y = R.FRandRange(-100000.f, 100000.f);
				// Density map: wadi band y -320..-180 m dense, far slopes beyond 1700 m dense, open floor sparse.
				float P = 0.18f;
				if (Y > -32000.f && Y < -18000.f) { P = 1.f; }
				if (X > 170000.f) { P = FMath::Max(P, 0.7f); }
				if (FMath::Abs(Y) > 60000.f) { P = FMath::Max(P, 0.55f); }
				if (R.FRand() > P) { continue; }
				if (!NoBay(X, Y)) { continue; }
				const float S = R.FRand() < 0.35f ? R.FRandRange(0.3f, 0.6f) : R.FRandRange(0.7f, 1.9f);
				const float G = float(GroundZ(X, Y));
				Scrub->AddInstance(FTransform(FRotator(0.f, R.FRandRange(0.f, 360.f), 0.f), FVector(X, Y, G - 4.f), FVector(S * R.FRandRange(0.85f, 1.15f), S * R.FRandRange(0.85f, 1.15f), S * R.FRandRange(0.6f, 1.0f))), false);
				++Made;
			}
			UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d scrub."), Made);
			ApplySway(Scrub);
		}
		// Boulders: proper rock meshes with collision, big on the slopes, fist-to-car size on the floor.
		if (UHierarchicalInstancedStaticMeshComponent* Boulders = Field(TEXT("Boulders"), RockMesh, true))
		{
			const int32 Want = FMath::RoundToInt(700.f * Density);
			int32 Made = 0;
			for (int32 N = 0; N < Want * 3 && Made < Want; ++N)
			{
				const float X = R.FRandRange(4000.f, 300000.f);
				const float Y = R.FRandRange(-105000.f, 105000.f);
				const bool bSlope = FMath::Abs(Y) > 55000.f || X > 200000.f;
				if (!bSlope && R.FRand() > 0.35f) { continue; }
				if (!NoBay(X, Y)) { continue; }
				const float S = bSlope ? R.FRandRange(1.5f, 6.f) : R.FRandRange(0.4f, 2.2f);
				const float G = float(GroundZ(X, Y));
				Boulders->AddInstance(FTransform(FRotator(R.FRandRange(-12.f, 12.f), R.FRandRange(0.f, 360.f), R.FRandRange(-12.f, 12.f)), FVector(X, Y, G - 20.f * S), FVector(S * R.FRandRange(0.8f, 1.3f), S, S * R.FRandRange(0.6f, 1.1f))), false);
				++Made;
			}
			UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d boulders."), Made);
		}
	}

	// The track itself is painted into the ground's vertex colour (TrackPoint / TrackDistance in OverwatchGame.cpp): the
	// layered terrain material darkens along it. Ruts: a few ridges of displaced dirt where it crosses the washes.
	{
		for (int32 I = 0; I < 12; ++I)
		{
			const FVector2D P = TrackPoint(0.05f + I * 0.08f);
			const FVector2D Q = TrackPoint(0.05f + I * 0.08f + 0.01f);
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Q.Y - P.Y, Q.X - P.X));
			Box(TEXT("Rut"), FVector(P.X, P.Y, float(GroundZ(P.X, P.Y)) + 2.f), FVector(900.f, 30.f, 10.f), Track, false, FRotator(0.f, Yaw, 0.f));
		}
	}

	// ----------------------------------------------------------------------------------------------------- the compound
	// Mud-walled: a perimeter 60 x 46 m, three flat-roofed buildings, a corner tower, a gate in the south wall facing the
	// track, a well, a cook fire on the big house's roof. 1480 m out and 210 m right of the plate lines: a landmark and the
	// spotter's reference, never a backstop.
	{
		const float CX = OverwatchCompoundX, CY = OverwatchCompoundY;
		const float G = float(GroundZ(CX, CY));
		// Level the yard so the walls sit true.
		Box(TEXT("Yard"), FVector(CX, CY, G - 190.f), FVector(6400.f, 5000.f, 400.f), MudD, true);   // deep: the old 80 cm slab hung in the air over the slope
		const float WallH = 280.f, WallT = 55.f, Half = 3000.f, HalfY = 2300.f;
		Box(TEXT("WallN"), FVector(CX + Half, CY, G + WallH * 0.5f), FVector(WallT, HalfY * 2.f, WallH), Mud, true);
		Box(TEXT("WallE"), FVector(CX, CY + HalfY, G + WallH * 0.5f), FVector(Half * 2.f, WallT, WallH), Mud, true);
		Box(TEXT("WallW"), FVector(CX, CY - HalfY, G + WallH * 0.5f), FVector(Half * 2.f, WallT, WallH), Mud, true);
		// South wall with the gate: two runs and a lintel.
		Box(TEXT("WallS1"), FVector(CX - Half, CY - HalfY * 0.5f - 250.f, G + WallH * 0.5f), FVector(WallT, HalfY - 500.f, WallH), Mud, true);
		Box(TEXT("WallS2"), FVector(CX - Half, CY + HalfY * 0.5f + 250.f, G + WallH * 0.5f), FVector(WallT, HalfY - 500.f, WallH), Mud, true);
		Box(TEXT("Lintel"), FVector(CX - Half, CY, G + WallH + 20.f), FVector(WallT + 20.f, 560.f, 60.f), MudD, true);
		Box(TEXT("GateL"), FVector(CX - Half + 40.f, CY - 140.f, G + 120.f), FVector(10.f, 230.f, 240.f), Wood, true, FRotator(0.f, -70.f, 0.f));
		// Tower on the NE corner.
		Box(TEXT("Tower"), FVector(CX + Half - 200.f, CY + HalfY - 200.f, G + 360.f), FVector(420.f, 420.f, 720.f), Mud, true);
		Box(TEXT("TowerCap"), FVector(CX + Half - 200.f, CY + HalfY - 200.f, G + 740.f), FVector(480.f, 480.f, 40.f), MudD, true);
		for (int32 K = 0; K < 4; ++K) { Box(TEXT("TowerSlit"), FVector(CX + Half - 200.f + (K == 0 ? 211.f : K == 1 ? -211.f : 0.f), CY + HalfY - 200.f + (K == 2 ? 211.f : K == 3 ? -211.f : 0.f), G + 560.f), FVector(K < 2 ? 4.f : 40.f, K < 2 ? 40.f : 4.f, 90.f), Ink, false); }
		// Buildings: each a block, a parapet lip, a dark door and two windows on the face toward the gate.
		struct FHouse { float X, Y, L, W, H; };
		const FHouse Houses[3] = { { CX + 900.f, CY - 700.f, 1000.f, 700.f, 340.f }, { CX + 1600.f, CY + 900.f, 800.f, 600.f, 310.f }, { CX - 1200.f, CY + 1100.f, 600.f, 600.f, 290.f } };
		for (int32 I = 0; I < 3; ++I)
		{
			const FHouse& Hs = Houses[I];
			Box(TEXT("House"), FVector(Hs.X, Hs.Y, G + Hs.H * 0.5f), FVector(Hs.L, Hs.W, Hs.H), I == 1 ? MudD : Mud, true);
			Box(TEXT("Parapet"), FVector(Hs.X, Hs.Y, G + Hs.H + 25.f), FVector(Hs.L + 30.f, Hs.W + 30.f, 50.f), MudD, true);
			Box(TEXT("Door"), FVector(Hs.X - Hs.L * 0.5f - 2.f, Hs.Y, G + 100.f), FVector(4.f, 90.f, 200.f), Ink, false);
			Box(TEXT("Win"), FVector(Hs.X - Hs.L * 0.5f - 2.f, Hs.Y - Hs.W * 0.3f, G + 170.f), FVector(4.f, 60.f, 70.f), Ink, false);
			Box(TEXT("Win"), FVector(Hs.X - Hs.L * 0.5f - 2.f, Hs.Y + Hs.W * 0.3f, G + 170.f), FVector(4.f, 60.f, 70.f), Ink, false);
			// Roof beams poking out of the wall, the way they do.
			for (int32 B = 0; B < 5; ++B) { Box(TEXT("Beam"), FVector(Hs.X - Hs.L * 0.5f - 15.f, Hs.Y - Hs.W * 0.4f + B * Hs.W * 0.2f, G + Hs.H - 30.f), FVector(40.f, 14.f, 14.f), Wood, false); }
		}
		// The cook fire: a stub chimney on the big house, smoke from it (TickScenery).
		Box(TEXT("Chimney"), FVector(Houses[0].X + 300.f, Houses[0].Y, G + Houses[0].H + 70.f), FVector(60.f, 60.f, 90.f), MudD, true);
		ChimneyTop = FVector(Houses[0].X + 300.f, Houses[0].Y, G + Houses[0].H + 120.f);
		// A well: a ring and a crossbar.
		Box(TEXT("Well"), FVector(CX - 200.f, CY - 1500.f, G + 45.f), FVector(160.f, 160.f, 90.f), MudD, true);
		Box(TEXT("WellPost"), FVector(CX - 200.f, CY - 1600.f, G + 150.f), FVector(10.f, 10.f, 220.f), Wood, false);
		Box(TEXT("WellPost"), FVector(CX - 200.f, CY - 1400.f, G + 150.f), FVector(10.f, 10.f, 220.f), Wood, false);
		Box(TEXT("WellBar"), FVector(CX - 200.f, CY - 1500.f, G + 255.f), FVector(8.f, 220.f, 8.f), Wood, false);
		// Fuel drums by the east wall, a stack of crates, a cloth awning on poles.
		for (int32 D = 0; D < 4; ++D) { Box(TEXT("Drum"), FVector(CX + 1200.f + (D % 2) * 70.f, CY + HalfY - 160.f - (D / 2) * 70.f, G + 44.f), FVector(60.f, 60.f, 88.f), Metal, true); }
		for (int32 C = 0; C < 3; ++C) { Box(TEXT("Crate"), FVector(CX - 600.f + C * 10.f, CY - 300.f, G + 40.f + C * 80.f), FVector(80.f, 110.f, 80.f), Wood, true, FRotator(0.f, C * 12.f, 0.f)); }
		for (int32 K = 0; K < 4; ++K) { Box(TEXT("AwnPole"), FVector(CX + 200.f + (K & 1) * 400.f, CY + 400.f + (K >> 1) * 300.f, G + 110.f), FVector(8.f, 8.f, 220.f), Wood, false); }
		{
			UMaterialInstanceDynamic* Cloth = Chip(FColor(190, 170, 130), TEXT("T_fine"), 0.02f, 0.f, 0.9f);
			USceneComponent* Pivot = NewObject<USceneComponent>(this, TEXT("AwnPivot"));
			Pivot->SetupAttachment(RootComponent);
			Pivot->SetRelativeLocation(FVector(CX + 400.f, CY + 550.f, G + 222.f));
			Pivot->RegisterComponent();
			UStaticMeshComponent* Awn = Box(TEXT("Awning"), FVector(0.f, 0.f, 0.f), FVector(460.f, 360.f, 3.f), Cloth, false);
			Awn->AttachToComponent(Pivot, FAttachmentTransformRules::KeepRelativeTransform);
			Extras.Add(Pivot);
			// A flag on the tower: the compound's own wind tell, 1480 m out.
			USceneComponent* FlagPivot = NewObject<USceneComponent>(this, TEXT("TowerFlagPivot"));
			FlagPivot->SetupAttachment(RootComponent);
			FlagPivot->SetRelativeLocation(FVector(CX + Half - 200.f, CY + HalfY - 200.f, G + 1000.f));
			FlagPivot->RegisterComponent();
			Box(TEXT("TowerFlagMast"), FVector(CX + Half - 200.f, CY + HalfY - 200.f, G + 880.f), FVector(6.f, 6.f, 280.f), Wood, false);
			UMaterialInstanceDynamic* FlagCloth = Chip(FColor(225, 225, 220), TEXT("T_fine"), 0.02f, 0.f, 0.9f);
			UStaticMeshComponent* Flag = Box(TEXT("TowerFlag"), FVector(70.f, 0.f, 0.f), FVector(140.f, 2.f, 90.f), FlagCloth, false);
			Flag->AttachToComponent(FlagPivot, FAttachmentTransformRules::KeepRelativeTransform);
			WindVanes.Add(FlagPivot);
			VanePhase.Add(2.9f);
		}

		// Vehicles from the pack: a pickup at the gate nose-out, a box truck inside, an SUV on the track at 820 m.
		auto Vehicle = [&](const TCHAR* Asset, const FVector& At, float Yaw)
		{
			UObject* O = LoadObject<UObject>(nullptr, Asset);
			if (!O) { TheRangeMissingOnce(FString::Printf(TEXT("vehicle %s"), Asset), TEXT("nothing")); return; }
			const FTransform T(FRotator(0.f, Yaw, 0.f), At);
			if (UStaticMesh* SM = Cast<UStaticMesh>(O))
			{
				UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("Vehicle")));
				C->SetupAttachment(RootComponent);
				C->SetStaticMesh(SM);
				C->SetRelativeTransform(T);
				C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				C->SetCollisionProfileName(TEXT("BlockAll"));
				C->SetCastShadow(true);
				C->RegisterComponent();
				Extras.Add(C);
			}
			else if (USkeletalMesh* SK = Cast<USkeletalMesh>(O))
			{
				USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(this, MakeUniqueObjectName(this, USkeletalMeshComponent::StaticClass(), TEXT("Vehicle")));
				C->SetupAttachment(RootComponent);
				C->SetSkeletalMeshAsset(SK);
				C->SetRelativeTransform(T);
				C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				C->SetCollisionProfileName(TEXT("BlockAll"));
				C->SetCastShadow(true);
				C->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
				C->RegisterComponent();
				Extras.Add(C);
			}
		};
		Vehicle(TEXT("/Game/VehicleVarietyPack/Meshes/SM_Pickup.SM_Pickup"), FVector(CX - Half - 700.f, CY - 350.f, float(GroundZ(CX - Half - 700.f, CY - 350.f))), 200.f);
		Vehicle(TEXT("/Game/VehicleVarietyPack/Meshes/SM_Truck_Box.SM_Truck_Box"), FVector(CX + 300.f, CY - 1500.f, G + 10.f), 80.f);
		{
			const FVector2D P = TrackPoint(0.49f), Q = TrackPoint(0.5f);
			Vehicle(TEXT("/Game/VehicleVarietyPack/Meshes/SM_SUV.SM_SUV"), FVector(P.X, P.Y + 120.f, float(GroundZ(P.X, P.Y))), FMath::RadiansToDegrees(FMath::Atan2(Q.Y - P.Y, Q.X - P.X)));
		}

		// Birds over the compound: five dark specks turning on the thermals, the thing every long-range shooter has watched.
		UMaterialInstanceDynamic* Feather = Chip(FColor(22, 18, 16), TEXT("T_fine"), 0.02f, 0.f, 0.9f);
		for (int32 B = 0; B < 5; ++B)
		{
			USceneComponent* Pivot = NewObject<USceneComponent>(this, MakeUniqueObjectName(this, USceneComponent::StaticClass(), TEXT("BirdPivot")));
			Pivot->SetupAttachment(RootComponent);
			Pivot->SetRelativeLocation(FVector(CX + R.FRandRange(-2000.f, 2000.f), CY + R.FRandRange(-2000.f, 2000.f), G + R.FRandRange(5000.f, 9000.f)));
			Pivot->RegisterComponent();
			const float Rad = R.FRandRange(2500.f, 6000.f);
			UStaticMeshComponent* Body = Box(TEXT("Bird"), FVector(Rad, 0.f, 0.f), FVector(60.f, 14.f, 7.f), Feather, false);
			Body->AttachToComponent(Pivot, FAttachmentTransformRules::KeepRelativeTransform);
			UStaticMeshComponent* Wings = Box(TEXT("Wings"), FVector(Rad, 0.f, 2.f), FVector(30.f, 190.f, 2.f), Feather, false, FRotator(0.f, 0.f, 14.f));
			Wings->AttachToComponent(Pivot, FAttachmentTransformRules::KeepRelativeTransform);
			BirdPivots.Add(Pivot);
			BirdPhase.Add(R.FRandRange(0.f, 360.f));
			BirdRadius.Add(Rad);
			BirdRate.Add(R.FRandRange(5.f, 9.f) * (R.FRand() < 0.5f ? 1.f : -1.f));
		}
	}

	// ------------------------------------------------------------------------------------------- the small compounds
	// Qalat-style homesteads out on the floor and foothills: a sun-baked mud wall round a yard, one flat-roofed house with a
	// parapet and roof beams, a squat corner tower, a gate toward its trail (PathDistance paints the trails). Off every shot
	// line; built on every machine from the fixed list, so host and client agree. Wall heights and footprints vary per site.
	{
		const TArray<FVector2D> Sites = SmallCompounds();
		for (int32 Si = 0; Si < Sites.Num(); ++Si)
		{
			FRandomStream Q(Seed * 31 + Si * 977);
			const float CX = float(Sites[Si].X), CY = float(Sites[Si].Y);
			const float G = float(GroundZ(CX, CY));
			const float HX = Q.FRandRange(1300.f, 1800.f), HY = Q.FRandRange(1000.f, 1400.f), WallH = Q.FRandRange(260.f, 340.f), WallT = 55.f;
			const float Yaw = Q.FRandRange(-20.f, 20.f);
			const FRotator R0(0.f, Yaw, 0.f);
			auto At = [&](float Lx, float Ly, float Z) { return FVector(CX, CY, 0.f) + R0.RotateVector(FVector(Lx, Ly, 0.f)) + FVector(0.f, 0.f, G + Z); };
			Box(TEXT("QYard"), At(0.f, 0.f, -190.f), FVector(HX * 2.f + 200.f, HY * 2.f + 200.f, 400.f), MudD, true, R0);
			Box(TEXT("QWallN"), At(HX, 0.f, WallH * 0.5f), FVector(WallT, HY * 2.f, WallH), Mud, true, R0);
			Box(TEXT("QWallE"), At(0.f, HY, WallH * 0.5f), FVector(HX * 2.f, WallT, WallH), Mud, true, R0);
			Box(TEXT("QWallW"), At(0.f, -HY, WallH * 0.5f), FVector(HX * 2.f, WallT, WallH), Mud, true, R0);
			// The gate wall faces the hide (and the trails): two runs and a dark gap.
			Box(TEXT("QWallS1"), At(-HX, -HY * 0.5f - 200.f, WallH * 0.5f), FVector(WallT, HY - 400.f, WallH), Mud, true, R0);
			Box(TEXT("QWallS2"), At(-HX, HY * 0.5f + 200.f, WallH * 0.5f), FVector(WallT, HY - 400.f, WallH), Mud, true, R0);
			// A coping of slightly darker, rounded-off mud along the wall tops; rain eats the corners first.
			Box(TEXT("QCope"), At(HX, 0.f, WallH + 8.f), FVector(WallT + 14.f, HY * 2.f, 16.f), MudD, false, R0);
			Box(TEXT("QCope"), At(0.f, HY, WallH + 8.f), FVector(HX * 2.f, WallT + 14.f, 16.f), MudD, false, R0);
			// The house against the back wall, the tower on a front corner.
			const float HL = Q.FRandRange(700.f, 1000.f), HW = Q.FRandRange(500.f, 700.f), HH = Q.FRandRange(280.f, 330.f);
			const float HXo = HX - HL * 0.5f - 60.f;
			Box(TEXT("QHouse"), At(HXo, Q.FRandRange(-300.f, 300.f), HH * 0.5f), FVector(HL, HW, HH), Mud, true, R0);
			Box(TEXT("QParapet"), At(HXo, 0.f, HH + 22.f), FVector(HL + 30.f, HW + 30.f, 44.f), MudD, true, R0);
			Box(TEXT("QDoor"), At(HXo - HL * 0.5f - 2.f, 0.f, 100.f), FVector(4.f, 90.f, 200.f), Ink, false, R0);
			Box(TEXT("QWin"), At(HXo - HL * 0.5f - 2.f, HW * 0.3f, 175.f), FVector(4.f, 55.f, 60.f), Ink, false, R0);
			for (int32 B = 0; B < 4; ++B) { Box(TEXT("QBeam"), At(HXo - HL * 0.5f - 15.f, -HW * 0.35f + B * HW * 0.23f, HH - 30.f), FVector(40.f, 14.f, 14.f), Wood, false, R0); }
			const float TS = Q.FRand() < 0.5f ? 1.f : -1.f;
			Box(TEXT("QTower"), At(-HX + 180.f, TS * (HY - 180.f), 330.f), FVector(380.f, 380.f, 660.f), Mud, true, R0);
			Box(TEXT("QTowerCap"), At(-HX + 180.f, TS * (HY - 180.f), 680.f), FVector(430.f, 430.f, 40.f), MudD, true, R0);
			Box(TEXT("QSlit"), At(-HX + 180.f - 192.f, TS * (HY - 180.f), 520.f), FVector(4.f, 36.f, 80.f), Ink, false, R0);
			// Yard life: a woodpile, a few drums, a bread oven's dome-ish lump.
			Box(TEXT("QWood"), At(0.f, -HY + 200.f, 40.f), FVector(220.f, 90.f, 80.f), Wood, true, R0);
			for (int32 D = 0; D < 2; ++D) { Box(TEXT("QDrum"), At(-200.f + D * 70.f, HY - 150.f, 44.f), FVector(60.f, 60.f, 88.f), Metal, true, R0); }
			Box(TEXT("QOven"), At(300.f, -HY + 260.f, 50.f), FVector(150.f, 150.f, 100.f), MudD, true, FRotator(0.f, Yaw + 45.f, 0.f));
		}
		UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d small compounds."), Sites.Num());
	}
	// --------------------------------------------------------------------------------------------- ruins at the near bay
	// A fallen house at 700 m on the left: broken walls and rubble for the near bay to sit against.
	{
		const float RX = 70000.f, RY = -14000.f;
		const float G = float(GroundZ(RX, RY));
		const TArray<UStaticMesh*> FabRuins = CvFab.GetValueOnGameThread() != 0 ? Pick({ TEXT("Ruin_Wall"), TEXT("RuinWall"), TEXT("Ruined_Wall"), TEXT("Desert_Ruin"), TEXT("Historic") }) : TArray<UStaticMesh*>();
		if (FabRuins.Num() > 0)
		{
			// Scanned ruin pieces in place of the boxes: up to three, set along the same footprint, sunk a little, collidable.
			for (int32 K = 0; K < FMath::Min(FabRuins.Num(), 3); ++K)
			{
				const FVector At(RX + K * 450.f, RY - 300.f + K * 200.f, 0.f);
				UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), TEXT("FabRuin")));
				C->SetupAttachment(RootComponent); C->SetStaticMesh(FabRuins[K]);
				C->SetRelativeTransform(FTransform(FRotator(0.f, 8.f + K * 70.f, 0.f), FVector(At.X, At.Y, float(GroundZ(At.X, At.Y)) - 15.f)));
				C->SetCollisionEnabled(ECollisionEnabled::QueryOnly); C->SetCollisionProfileName(TEXT("BlockAll")); C->SetCastShadow(true); C->RegisterComponent(); Extras.Add(C);
			}
			UE_LOG(LogTheRange, Display, TEXT("OW scenery: %d Fab ruin pieces at the near bay."), FMath::Min(FabRuins.Num(), 3));
		}
		else
		{
			Box(TEXT("RuinA"), FVector(RX, RY, G + 110.f), FVector(60.f, 900.f, 220.f), Mud, true, FRotator(0.f, 8.f, 0.f));
			Box(TEXT("RuinB"), FVector(RX + 450.f, RY - 450.f, G + 70.f), FVector(900.f, 60.f, 140.f), MudD, true, FRotator(0.f, 8.f, 0.f));
			Box(TEXT("RuinC"), FVector(RX + 900.f, RY + 100.f, G + 160.f), FVector(60.f, 500.f, 320.f), Mud, true, FRotator(0.f, -4.f, 0.f));
			Box(TEXT("RuinWin"), FVector(RX + 900.f - 32.f, RY + 100.f, G + 190.f), FVector(4.f, 80.f, 100.f), Ink, false, FRotator(0.f, -4.f, 0.f));
		}
		for (int32 K = 0; K < 14; ++K)
		{
			const float S = R.FRandRange(30.f, 110.f);
			Box(TEXT("Rubble"), FVector(RX + R.FRandRange(-200.f, 1100.f), RY + R.FRandRange(-700.f, 500.f), G + S * 0.3f), FVector(S, S * R.FRandRange(0.6f, 1.4f), S * 0.6f), (K & 1) ? Mud : MudD, true, FRotator(R.FRandRange(-20.f, 20.f), R.FRandRange(0.f, 180.f), R.FRandRange(-20.f, 20.f)));
		}
		// A wrecked hatchback beside it.
		const TArray<UStaticMesh*> FabWreck = CvFab.GetValueOnGameThread() != 0 ? Pick({ TEXT("Chassis") }) : TArray<UStaticMesh*>();
		UObject* O = FabWreck.Num() > 0 ? static_cast<UObject*>(FabWreck[0]) : LoadObject<UObject>(nullptr, TEXT("/Game/VehicleVarietyPack/Meshes/SM_Hatchback.SM_Hatchback"));
		if (UStaticMesh* SM = Cast<UStaticMesh>(O))
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, TEXT("Wreck"));
			C->SetupAttachment(RootComponent); C->SetStaticMesh(SM);
			C->SetRelativeTransform(FTransform(FRotator(0.f, 130.f, 6.f), FVector(RX - 700.f, RY + 900.f, G + 10.f)));
			C->SetCollisionEnabled(ECollisionEnabled::QueryOnly); C->SetCollisionProfileName(TEXT("BlockAll")); C->RegisterComponent(); Extras.Add(C);
		}
		else if (USkeletalMesh* SK = Cast<USkeletalMesh>(O))
		{
			USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(this, TEXT("Wreck"));
			C->SetupAttachment(RootComponent); C->SetSkeletalMeshAsset(SK);
			C->SetRelativeTransform(FTransform(FRotator(0.f, 130.f, 6.f), FVector(RX - 700.f, RY + 900.f, G + 10.f)));
			C->SetCollisionEnabled(ECollisionEnabled::QueryOnly); C->SetCollisionProfileName(TEXT("BlockAll")); C->RegisterComponent(); Extras.Add(C);
		}
	}

	DressedAt = World->GetTimeSeconds();
	UE_LOG(LogTheRange, Display, TEXT("OW scenery: dressed, %d extras, %d parts total."), Extras.Num(), Parts.Num());
}

void AOverwatchRange::TickScenery(float DeltaSeconds)
{
	const float Now = GetWorld()->GetTimeSeconds();
	float Speed = 0.f, Dir = 0.f, Gust = 1.f;
	OverwatchBallistics::GetWind(Speed, Dir, Gust);
	const float S = Speed * Gust;

	// Birds: slow circles, a little height breathing, banked into the turn.
	for (int32 I = 0; I < BirdPivots.Num(); ++I)
	{
		USceneComponent* P = BirdPivots[I];
		if (!P) { continue; }
		const float Yaw = BirdPhase[I] + Now * BirdRate[I];
		P->SetRelativeRotation(FRotator(0.f, Yaw, BirdRate[I] > 0.f ? 10.f : -10.f));
		FVector L = P->GetRelativeLocation();
		L.Z += FMath::Sin(Now * 0.3f + BirdPhase[I]) * 0.6f;
		P->SetRelativeLocation(L);
	}

	// Mirage: the boil is an angle. 0.012 deg (~0.2 mil) of displacement at full depth and strength 1, divided by the camera's
	// FOV to make screen UV - nothing at 1x, a real shimmer at 25x. It streams with the cross wind (positive = left to right
	// as the shooter sees it), and it is stronger with the sun up: a cool evening would not boil like this.
	if (MiragePaint)
	{
		float Fov = 90.f;
		if (APlayerController* Pc = GetWorld()->GetFirstPlayerController()) { if (Pc->PlayerCameraManager) { Fov = FMath::Max(Pc->PlayerCameraManager->GetFOVAngle(), 0.5f); } }
		// Heat: the ground cooks with the sun's height (noon ~1, dawn/dusk ~0.15). Wind: a light breeze carries the boil, a
		// strong one mixes the layer out - flat below 3 m/s, down to 0.35 by 8 m/s.
		float Heat = CvMirageHeat.GetValueOnGameThread();
		if (Heat < 0.f) { Heat = OverwatchScenery::GroundHeat(); }
		const float Mix = FMath::Lerp(1.f, 0.35f, FMath::Clamp((S - 3.f) / 5.f, 0.f, 1.f));
		const float Strength = FMath::Max(CvMirage.GetValueOnGameThread(), 0.f) * FMath::Clamp(Heat, 0.f, 2.f) * Mix * 1.4f;
		MiragePaint->SetScalarParameterValue(TEXT("Amp"), 0.012f / Fov * Strength);
		const float Cross = S * FMath::Sin(FMath::DegreesToRadians(Dir));   // the wind's component across the line of fire
		MiragePaint->SetScalarParameterValue(TEXT("Run"), Cross * 1.3f);
		MiragePaint->SetScalarParameterValue(TEXT("Cells"), FMath::Clamp(70.f * (90.f / Fov) * 0.08f + 20.f, 24.f, 140.f));
	}

	// Look-dev camera (ow.LookCam): a free camera the frame scripts can aim, without touching the seats.
	{
		// Several shots in one run: specs separated by '|' are held ow.LookCamHold seconds each, in order, then the last stays.
		FString Spec = CvLookCam.GetValueOnGameThread();
		{
			TArray<FString> Shots;
			Spec.ParseIntoArray(Shots, TEXT("|"));
			if (Shots.Num() > 1)
			{
				const float Hold = FMath::Max(IConsoleManager::Get().FindConsoleVariable(TEXT("ow.LookCamHold")) ? IConsoleManager::Get().FindConsoleVariable(TEXT("ow.LookCamHold"))->GetFloat() : 8.f, 1.f);
				const float Start = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.LookCamStart")) ? IConsoleManager::Get().FindConsoleVariable(TEXT("ow.LookCamStart"))->GetFloat() : 0.f;
				Spec = Shots[FMath::Clamp(int32(FMath::Max(Now - DressedAt - Start, 0.f) / Hold), 0, Shots.Num() - 1)];   // timed from the valley being dressed, which the frame script watches for in the log
			}
		}
		APlayerController* Pc = GetWorld()->GetFirstPlayerController();
		if (!Spec.IsEmpty() && Pc)
		{
			TArray<FString> P;
			Spec.ParseIntoArray(P, TEXT(":"));
			if (P.Num() >= 6)
			{
				if (!LookCam)
				{
					LookCam = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator);
					if (LookCam && LookCam->GetCameraComponent()) { LookCam->GetCameraComponent()->bConstrainAspectRatio = false; }
				}
				if (LookCam)
				{
					LookCam->SetActorLocationAndRotation(FVector(FCString::Atof(*P[0]), FCString::Atof(*P[1]), FCString::Atof(*P[2])) * 100.f, FRotator(FCString::Atof(*P[3]), FCString::Atof(*P[4]), 0.f));
					if (UCameraComponent* Cc = LookCam->GetCameraComponent()) { Cc->SetFieldOfView(FCString::Atof(*P[5])); }
					if (Pc->GetViewTarget() != LookCam) { Pc->SetViewTarget(LookCam); }
				}
			}
		}
	}
	if (const float At = CvMemReport.GetValueOnGameThread(); At > 0.f && !bMemReported && Now > At && GEngine)
	{
		bMemReported = true;
		GEngine->Exec(GetWorld(), TEXT("memreport -full"));
	}

	// Scrub sway: the same session wind the bullet flies through, so the brush is a wind read like the flags.
	if (SwayPaints.Num() > 0)
	{
		const float Rad = FMath::DegreesToRadians(Dir);
		const FLinearColor W(FMath::Cos(Rad) * S, FMath::Sin(Rad) * S, Gust, 1.f);
		const float SwayK = FMath::Max(CvSway.GetValueOnGameThread(), 0.f);
		for (UMaterialInstanceDynamic* P : SwayPaints) { if (P) { P->SetVectorParameterValue(TEXT("Wind"), W); P->SetScalarParameterValue(TEXT("Sway"), SwayK); } }
	}

	AOverwatchFx* Fx = AOverwatchFx::Get(GetWorld());
	if (!Fx) { return; }

	// The cook fire: a puff every third of a second; the column leans the way the air goes and lies down in a real wind.
	if (!ChimneyTop.IsZero())
	{
		SmokeTimer -= DeltaSeconds;
		if (SmokeTimer <= 0.f)
		{
			SmokeTimer = 0.33f;
			Fx->Smoke(ChimneyTop, 1.f, FLinearColor(0.55f, 0.56f, 0.60f));
		}
	}

	// Blown dust: nothing under 2.5 m/s; by 7 m/s a wisp every half second somewhere on the floor between 200 and 1600 m.
	if (S > 2.5f)
	{
		DustTimer -= DeltaSeconds;
		if (DustTimer <= 0.f)
		{
			DustTimer = FMath::Lerp(1.4f, 0.45f, FMath::Clamp((S - 2.5f) / 4.5f, 0.f, 1.f));
			FRandomStream R(int32(Now * 1000.f) ^ Seed);
			const float X = R.FRandRange(20000.f, 160000.f);
			const float Y = R.FRandRange(-45000.f, 45000.f);
			Fx->Dust(FVector(X, Y, float(GroundZ(X, Y))), FMath::Lerp(0.8f, 1.6f, FMath::Clamp(S / 8.f, 0.f, 1.f)));
		}
	}
}
