#include "OverwatchPawn.h"
#include "OverwatchWindCall.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "OverwatchBallistics.h"
#include "OverwatchFx.h"
#include "OverwatchTargets.h"
#include "RollCam.h"
#include "RollOpp.h"
#include "RollSfx.h"
#include "OverwatchLoadoutStudio.h"
#include "OverwatchLoadoutScreen.h"
#include "OverwatchBulletCam.h"
#include "OverwatchAnatomy.h"
#include "OverwatchHdOpp.h"
#include "OverwatchWound.h"
#include "OverwatchShotLog.h"
#include "TheRange.h"
#include "TimerManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

namespace
{
	TAutoConsoleVariable<float> CvScopeCa(TEXT("ow.ScopeCA"), 0.3f, TEXT("Chromatic fringe toward the rim of the rifle scope (0 = clean, 1 = a cheap scope; the spotting scope stays clean). 1 fringed every object hard in the 2026-12-18 captures."));
	TAutoConsoleVariable<float> CvScopeFstop(TEXT("ow.ScopeFstop"), 2.8f, TEXT("Depth of field behind the glass as a camera f-stop (2.8 at 25x: sharp ~650-2100 m when focused at 1 km; 0 = everything sharp)."));
	TAutoConsoleVariable<float> CvBaseFov(TEXT("ow.BaseFov"), 90.f, TEXT("Naked-eye horizontal field of view, degrees. The glass divides it by the magnification."));
	TAutoConsoleVariable<float> CvSens(TEXT("ow.Sens"), 0.08f, TEXT("Mouse sensitivity, degrees per count at 1x; behind the glass it is divided by the magnification."));
	TAutoConsoleVariable<int32> CvInvert(TEXT("ow.Invert"), 0, TEXT("1 = mouse up looks down."));
	TAutoConsoleVariable<float> CvSway(TEXT("ow.Sway"), 0.25f, TEXT("Breathing sway amplitude, mils. Space holds the breath (x0.25 for four seconds)."));
	TAutoConsoleVariable<float> CvRecoil(TEXT("ow.Recoil"), 4.5f, TEXT("Sight-picture jump on the shot, mils up (prone, bipod, brake: 3-6 is honest). The reason the spotter exists."));
	TAutoConsoleVariable<float> CvRecoilK(TEXT("ow.RecoilK"), 160.f, TEXT("Recoil spring stiffness (1/s^2). Lower = slower return."));
	TAutoConsoleVariable<float> CvRecoilZeta(TEXT("ow.RecoilZeta"), 0.55f, TEXT("Recoil damping ratio: <1 overshoots back through the target before settling."));
	TAutoConsoleVariable<float> CvShotVol(TEXT("ow.ShotVol"), 1.f, TEXT("Report volume (scaled by the loadout's loudness)."));
	TAutoConsoleVariable<float> CvReportReach(TEXT("ow.ReportReach"), 2500.f, TEXT("Metres a bare .338's report carries to the bodies: the chance one hears it falls from loudness at the hide to 0 here (a suppressor cuts the loudness). 0 = bodies ignore the report."));
	TAutoConsoleVariable<int32> CvAiRifle(TEXT("ow.AiRifle"), 1, TEXT("1 = with nobody on the rifle, each spotter lase gets a shot from the server's own shooter (solo spotter). 0 = off."));
	TAutoConsoleVariable<float> CvCrackRadius(TEXT("ow.CrackRadius"), 40.f, TEXT("Metres from the impact inside which every living body hears the crack and moves. 0 = off."));
	TAutoConsoleVariable<float> CvBolt(TEXT("ow.Bolt"), 0.9f, TEXT("Seconds to cycle the bolt."));
	TAutoConsoleVariable<float> CvZero(TEXT("ow.Zero"), 100.f, TEXT("Zero range, metres."));
	TAutoConsoleVariable<int32> CvTrace(TEXT("ow.Trace"), 0, TEXT("1 = draw the flown path for a few seconds (development builds)."));
	TAutoConsoleVariable<float> CvEye(TEXT("ow.Eye"), 62.f, TEXT("Eye height above the pad, prone behind the parapet, cm."));
	TAutoConsoleVariable<FString> CvLookDevCam(TEXT("ow.LookDevCam"), TEXT(""), TEXT("Showcase frames: \"X Y Z [pitch] [fov]\" puts the camera that far off the eye in look space (cm; X forward, Y right, Z up), tilted by pitch degrees, at fov; empty = the eye."));
	TAutoConsoleVariable<float> CvLookDevCamHold(TEXT("ow.LookDevCamHold"), 15.f, TEXT("Seconds each ow.LookDevCam framing is held when several are given."));
	TAutoConsoleVariable<float> CvLookDevCamStart(TEXT("ow.LookDevCamStart"), 30.f, TEXT("Real seconds into the game before the first ow.LookDevCam framing of a sequence ends."));
	TAutoConsoleVariable<int32> CvAimPlate(TEXT("ow.AimPlate"), 0, TEXT("Showcase frames: hold the view on the plate at this range (1000/1200/1500/1800) with the dope card's elevation for it dialled; 0 = off."));
	TAutoConsoleVariable<float> CvAimMag(TEXT("ow.AimMag"), 0.f, TEXT("Showcase frames: with ow.AimPlate, the magnification to hold (clamped to the optic); 0 = leave it."));
	TAutoConsoleVariable<int32> CvAutoTest(TEXT("ow.AutoTest"), 0, TEXT("Validation: 1 = the rifle solves and fires one round at each plate in turn (server, 4 s apart). The 'OW shot' log lines are the table."));

	const FLinearColor BodyColor(0.22f, 0.24f, 0.17f);
	const FLinearColor HeadColor(0.55f, 0.42f, 0.33f);
	const FLinearColor GunColor(0.10f, 0.10f, 0.11f);
	const FLinearColor GlassColor(0.08f, 0.09f, 0.10f);
	const FLinearColor DustColor(0.52f, 0.44f, 0.31f);
	const FLinearColor SparkColor(0.95f, 0.85f, 0.6f);

	constexpr float MilToDeg = 0.0572957795f;

	TAutoConsoleVariable<float> CvScopeSens(TEXT("ow.ScopeSens"), 1.f, TEXT("Mouse sensitivity multiplier behind the glass."));
	TAutoConsoleVariable<float> CvScopeSensExp(TEXT("ow.ScopeSensExp"), 0.5f, TEXT("Behind the glass the sensitivity is divided by power^this (1 = by the full power, the old feel; 0.5 = by its square root)."));
	TAutoConsoleVariable<int32> CvForceGlass(TEXT("ow.ForceGlass"), 0, TEXT("Test: 1 = behind the glass as if RMB were held (frame captures of the scope view)."));
	TAutoConsoleVariable<float> CvKillCamSlow(TEXT("ow.KillCamSlow"), 6.f, TEXT("OVERWATCH sets ROLL's roll.CamSlow to this at the start of a round (2.5 = ROLL's tuning; higher = slower). Knox: not slow enough at 2.5."));

	/** OVERWATCH's x-ray glass for the kill-cam: unlit, translucent, a blue rim brightest where the body turns away. Built in
	 *  code at first use (the game runs from the editor binary); null elsewhere, and ROLL's own glass stays. */
	UMaterialInterface* OwXrayGlass()
	{
#if WITH_EDITOR
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwXrayGlass"), RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->BlendMode = BLEND_Translucent;
		M->SetShadingModel(MSM_Unlit);
		M->bUsedWithSkeletalMesh = true;
		auto* Col = NewObject<UMaterialExpressionVectorParameter>(M); Col->ParameterName = TEXT("Color"); Col->DefaultValue = FLinearColor(0.42f, 0.66f, 1.f);
		auto* Fres = NewObject<UMaterialExpressionFresnel>(M); Fres->Exponent = 2.5f; Fres->BaseReflectFraction = 0.04f;
		auto* Glow = NewObject<UMaterialExpressionMultiply>(M); Glow->A.Connect(0, Fres); Glow->ConstB = 2.4f;
		auto* Base = NewObject<UMaterialExpressionAdd>(M); Base->A.Connect(0, Glow); Base->ConstB = 0.18f;
		auto* Emis = NewObject<UMaterialExpressionMultiply>(M); Emis->A.Connect(0, Col); Emis->B.Connect(0, Base);
		auto* Op = NewObject<UMaterialExpressionMultiply>(M); Op->A.Connect(0, Fres); Op->ConstB = 0.55f;
		auto* OpB = NewObject<UMaterialExpressionAdd>(M); OpB->A.Connect(0, Op); OpB->ConstB = 0.12f;
		for (UMaterialExpression* E : TArray<UMaterialExpression*>{ Col, Fres, Glow, Base, Emis, Op, OpB }) { M->GetExpressionCollection().AddExpression(E); }
		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->EmissiveColor.Connect(0, Emis);
		Ed->Opacity.Connect(0, OpB);
		M->PostEditChange();
		Cached.Reset(M);
		return M;
#else
		return TheRangeBakedMaterial(TEXT("OwXrayGlass"));   // a game build: the asset -run=OverwatchBakeMaterials saved
#endif
	}
}

// -------------------------------------------------------------------------------------------------------------------- base

AOverwatchPawn::AOverwatchPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	Seat = CreateDefaultSubobject<USceneComponent>(TEXT("Seat"));
	RootComponent = Seat;
	Head = CreateDefaultSubobject<USceneComponent>(TEXT("Head"));
	Head->SetupAttachment(Seat);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Head);
	Camera->bUsePawnControlRotation = false;
	Camera->SetFieldOfView(90.f);
}

void AOverwatchPawn::BeginPlay()
{
	Super::BeginPlay();
	// a slower kill-cam for the long shot (ROLL's cvar, set from OVERWATCH's own so ROLL keeps its tuning)
	if (IConsoleVariable* Slow = IConsoleManager::Get().FindConsoleVariable(TEXT("roll.CamSlow"))) { Slow->Set(CvKillCamSlow.GetValueOnGameThread(), ECVF_SetByCode); }
	OverwatchXrayGlass(); OverwatchPaintMaster();   // build the bullet-cam's paints now, not on the first kill (a shader compile mid-shot)
	Head->SetRelativeLocation(FVector(0.f, 0.f, CvEye.GetValueOnGameThread()));
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	// The body the partner sees: prone, boots behind, head where the eye is.
	if (UStaticMeshComponent* Torso = MakeBox(TEXT("Torso"), Seat, FVector(-70.f, 0.f, 16.f), FVector(90.f, 44.f, 30.f), BodyColor)) { Torso->SetOwnerNoSee(true); }
	if (UStaticMeshComponent* Legs = MakeBox(TEXT("Legs"), Seat, FVector(-150.f, 0.f, 12.f), FVector(80.f, 36.f, 22.f), BodyColor)) { Legs->SetOwnerNoSee(true); }
	if (UStaticMeshComponent* Skull = MakeBox(TEXT("Skull"), Head, FVector(-8.f, 0.f, -2.f), FVector(20.f, 17.f, 22.f), HeadColor)) { Skull->SetOwnerNoSee(true); }

	float Lo, Hi; MagRange(Lo, Hi);
	Mag = Lo;
	// Start looking down at the 500 m line, where the near bay is: the hide is on a ridge and everything is below the horizon.
	Pitch = FMath::Clamp(-FMath::RadiansToDegrees(FMath::Atan2(GetActorLocation().Z, 50000.f)), PitchDown, PitchUp);
	SetupSeat();
}

UStaticMeshComponent* AOverwatchPawn::MakeTube(const TCHAR* Name, USceneComponent* Parent, float X0, float X1, float Dia, const FLinearColor& Color, const FVector& At)
{
	static UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Cyl) { return nullptr; }
	// a box first for the paint and the bookkeeping, then the cylinder mesh on it, stood along X
	UStaticMeshComponent* C = MakeBox(Name, Parent, At + FVector((X0 + X1) * 0.5f, 0.f, 0.f), FVector(Dia, Dia, X1 - X0), Color);
	if (!C) { return nullptr; }
	C->SetStaticMesh(Cyl);
	C->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
	return C;
}

UStaticMeshComponent* AOverwatchPawn::MakeBox(const TCHAR* Name, USceneComponent* Parent, const FVector& Center, const FVector& Size, const FLinearColor& Color)
{
	if (!CubeMesh) { return nullptr; }
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), FName(Name)));
	C->SetupAttachment(Parent);
	C->SetStaticMesh(CubeMesh);
	C->SetRelativeLocation(Center);
	C->SetRelativeScale3D(Size / 100.f);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(true);
	if (BaseMaterial)
	{
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		Paint->SetVectorParameterValue(TEXT("Color"), Color);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), Color);
		C->SetMaterial(0, Paint);
		Paints.Add(Paint);
	}
	C->RegisterComponent();
	Parts.Add(C);
	return C;
}

FVector AOverwatchPawn::EyeLocation() const
{
	return Camera ? Camera->GetComponentLocation() : GetActorLocation();
}

float AOverwatchPawn::CurrentFov() const
{
	const float Base = CvBaseFov.GetValueOnGameThread();
	return FMath::Lerp(Base, Base / FMath::Max(Mag, 1.f), GlassT);
}

float AOverwatchPawn::PixelsPerMil(float ViewportW) const
{
	const float HalfFov = FMath::DegreesToRadians(CurrentFov() * 0.5f);
	return (ViewportW * 0.5f) / FMath::Tan(HalfFov) * 0.001f;
}

FString AOverwatchPawn::LastCallText() const
{
	if (const AOverwatchGameState* GS = GetWorld() ? GetWorld()->GetGameState<AOverwatchGameState>() : nullptr)
	{
		if (!GS->LastCall.IsEmpty()) { return FString::Printf(TEXT("%s   (rounds %d, plates %d)"), *GS->LastCall, GS->RoundsFired, GS->PlateHits); }
	}
	return FString();
}

void AOverwatchPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AOverwatchPawn, RepYaw, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AOverwatchPawn, RepPitch, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AOverwatchPawn, bRepGlass, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(AOverwatchPawn, RepMag, COND_SkipOwner);
}

void AOverwatchPawn::ServerLook_Implementation(float InYaw, float InPitch, bool bInGlass, float InMag)
{
	RepYaw = InYaw; RepPitch = InPitch; bRepGlass = bInGlass; RepMag = InMag;
}

void AOverwatchPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.1f);
	const float Now = GetWorld()->GetTimeSeconds();

	APlayerController* PC = Cast<APlayerController>(Controller);
	if (IsLocallyControlled() && PC)
	{
		float Dx = 0.f, Dy = 0.f;
		PC->GetInputMouseDelta(Dx, Dy);
		// behind the glass the turn rate drops with the power, but by its square root (Knox: dividing by the full power was far too slow at 20x)
		const float Sens = CvSens.GetValueOnGameThread() * (bGlass ? CvScopeSens.GetValueOnGameThread() / FMath::Pow(FMath::Max(Mag, 1.f), FMath::Clamp(CvScopeSensExp.GetValueOnGameThread(), 0.f, 1.f)) : 1.f);
		Yaw = FMath::Clamp(Yaw + Dx * Sens, -YawLimit, YawLimit);
		Pitch = FMath::Clamp(Pitch + Dy * Sens * (CvInvert.GetValueOnGameThread() ? -1.f : 1.f), PitchDown, PitchUp);

		// The kill-cam takes you off the glass (Knox's playtest); you are back on it only after letting go of RMB and pressing again.
		const bool bRmb = PC->IsInputKeyDown(EKeys::RightMouseButton) || CvForceGlass.GetValueOnGameThread() != 0;
		const bool bCam = ARollKillCam::IsRunning(GetWorld()) || AOverwatchBulletCam::IsRunning(GetWorld());
		if (bCam) { bCamUnscoped = true; }
		else if (bCamUnscoped && !bRmb) { bCamUnscoped = false; }
		bGlass = bRmb && !bCam && !bCamUnscoped;
		if (bCam) { TickKillCamXray(); }
		// The skip is the host's call: the bullet-cam slows the server's world for both seats, so a local skip would leave this
		// machine at full speed against a host still in slow motion. Ask the server; it ends the cam everywhere.
		if (bCam && AOverwatchBulletCam::IsRunning(GetWorld()) && (PC->WasInputKeyJustPressed(EKeys::X) || PC->WasInputKeyJustPressed(EKeys::Gamepad_Special_Right)))
		{
			ServerSkipCam();
		}
		OverwatchAnatomyTickCam(GetWorld());   // HD anatomy in the glassed body while a cam runs, hidden after
		if (!bCam && Now >= NextRepaint) { NextRepaint = Now + 1.f; TickRepaintOpps(); }
		// The body under the glass gets its anatomy built in the background, a few parts a frame, so a killing round's cam
		// doesn't build it all on the frame it starts. HD opps did this already; the mannequins didn't.
		if (!bCam && bGlass && Camera && Now >= NextPrewarm)
		{
			NextPrewarm = Now + 0.25f;
			const FVector Eye = Camera->GetComponentLocation(), Fwd = Camera->GetForwardVector();
			// One body only, the one nearest the crosshair: Prewarm keeps a single spare anatomy and drops the last one, so
			// warming every body in the cone would have each of them throw out the one before it, four times a second.
			float Best = FMath::Cos(FMath::DegreesToRadians(1.5f));
			ARollOpp* Under = nullptr;
			for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It)
			{
				if (It->IsDead() || !It->GetMesh()) { continue; }
				const float Dot = FVector::DotProduct((It->GetActorLocation() + FVector(0.f, 0.f, 120.f) - Eye).GetSafeNormal(), Fwd);
				if (Dot > Best) { Best = Dot; Under = *It; }
			}
			if (Under) { UOverwatchAnatomyComponent::Prewarm(Under, Under->GetMesh()); }
		}
		float Lo, Hi; MagRange(Lo, Hi);
		Mag = FMath::Clamp(Mag, Lo, Hi);   // a new optic's range applies at once (a 7-35 opened at the old 5x)
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Mag = FMath::Clamp(Mag * 1.25f, Lo, Hi); }
		if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Mag = FMath::Clamp(Mag / 1.25f, Lo, Hi); }

		// A held breath costs one: 4 s steady, then 3 s of bigger sway before the next hold (fun-factor audit, 2026-12-18:
		// tapping Space every 4 s made the sway disappear).
		if (PC->WasInputKeyJustPressed(EKeys::C) && !bCam && !SOverwatchLoadout::IsOpen()) { ServerCourse(); }
		if (PC->WasInputKeyJustPressed(EKeys::SpaceBar) && BreathHold <= 0.f && BreathRecover <= 0.f) { BreathHold = 4.f; }
		if (BreathHold > 0.f) { BreathHold = FMath::Max(BreathHold - Dt, 0.f); if (BreathHold <= 0.f) { BreathRecover = 3.f; } }
		else { BreathRecover = FMath::Max(BreathRecover - Dt, 0.f); }

		// Breathing: a slow figure-of-eight in mils, damped while the breath is held, gone with the glass down.
		SwayT += Dt;
		const float Amp = CvSway.GetValueOnGameThread() * SwayScale() * (BreathHold > 0.f ? 0.25f : (BreathRecover > 0.f ? 1.5f : 1.f));
		Sway = FVector2D(FMath::Sin(SwayT * 1.3f) * Amp * 0.7f, FMath::Sin(SwayT * 0.8f) * Amp);

		if (Now >= NextLookSend)
		{
			NextLookSend = Now + 0.05f;
			if (!HasAuthority()) { ServerLook(Yaw, Pitch, bGlass, Mag); }
			else { RepYaw = Yaw; RepPitch = Pitch; bRepGlass = bGlass; RepMag = Mag; }
		}
	}
	else
	{
		Yaw = RepYaw; Pitch = RepPitch; bGlass = bRepGlass; Mag = RepMag;
		Sway = FVector2D::ZeroVector;
	}

	GlassT = FMath::FInterpConstantTo(GlassT, bGlass ? 1.f : 0.f, Dt, 5.f);
	Head->SetRelativeRotation(FRotator(Pitch, Yaw, 0.f));

	TickSeat(Dt, PC);

	if (IsLocallyControlled() && Camera)
	{
		Camera->SetFieldOfView(CurrentFov());
		if (LookDevCamOn())
		{
			// several framings in one run: '|'-separated, each held ow.LookDevCamHold real seconds from ow.LookDevCamStart
			TArray<FString> Shots, V;
			CvLookDevCam.GetValueOnGameThread().ParseIntoArray(Shots, TEXT("|"));
			const float Hold = FMath::Max(CvLookDevCamHold.GetValueOnGameThread(), 1.f);
			const int32 Pick = FMath::Clamp(int32(FMath::Max(GetWorld()->GetRealTimeSeconds() - CvLookDevCamStart.GetValueOnGameThread(), 0.f) / Hold), 0, FMath::Max(Shots.Num() - 1, 0));
			if (Shots.IsValidIndex(Pick)) { Shots[Pick].ParseIntoArrayWS(V); }
			auto F = [&V](int32 I, float D) { return V.IsValidIndex(I) ? FCString::Atof(*V[I]) : D; };
			Camera->SetRelativeLocationAndRotation(FVector(F(0, 0.f), F(1, 0.f), F(2, 0.f)), FRotator(F(3, 0.f), 0.f, 0.f));
			if (V.Num() >= 5) { Camera->SetFieldOfView(F(4, 90.f)); }
		}
		else { Camera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator); }
		TickOptics(Dt);
	}
}

void AOverwatchPawn::TickOptics(float Dt)
{
	// Glass is not a zoomed screen: colour fringes toward the rim, the image darkens off-centre, and only a band around
	// the focus distance is sharp. Focus chases what the centre of the glass sits on, a beat late, the way a hand on the
	// parallax/focus knob does - glance from the 500 m bay to the 1500 m compound and it swims in.
	FPostProcessSettings& P = Camera->PostProcessSettings;
	Camera->PostProcessBlendWeight = 1.f;
	const float G = GlassT;
	const float Ca = Cast<AOverwatchSpotterPawn>(this) ? 0.f : FMath::Max(CvScopeCa.GetValueOnGameThread(), 0.f);   // spotting glass: clean
	P.bOverride_SceneFringeIntensity = true; P.SceneFringeIntensity = FMath::Lerp(0.25f, 0.25f + 2.2f * Ca, G);
	P.bOverride_VignetteIntensity = true; P.VignetteIntensity = FMath::Lerp(0.38f, 0.85f, G);

	const float Fstop = CvScopeFstop.GetValueOnGameThread();
	if (G < 0.5f || Fstop <= 0.f)
	{
		P.bOverride_DepthOfFieldFstop = true; P.DepthOfFieldFstop = 22.f;
		P.bOverride_DepthOfFieldFocalDistance = false;
		return;
	}
	if (UWorld* W = GetWorld())
	{
		// Start 20 m out: from the eye the trace hit the rifle, the bipod and the hide lip, focused the glass at arm's length and
		// threw the whole range into bokeh (valley frames, 2026-11-22). Nothing nearer than 50 m is ever what the glass is on.
		const FVector Dir = Camera->GetForwardVector();
		const FVector From = Camera->GetComponentLocation() + Dir * 2000.f;
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(OwFocus), false, this);
		TArray<AActor*> Mine;
		GetAttachedActors(Mine, true, true);
		Q.AddIgnoredActors(Mine);
		const float Want = FMath::Max(W->LineTraceSingleByChannel(Hit, From, From + Dir * 400000.f, ECC_Visibility, Q) ? Hit.Distance + 2000.f : 300000.f, 5000.f);
		FocusCm = FocusCm <= 0.f ? Want : FMath::FInterpTo(FocusCm, Want, Dt, 3.f);
	}
	P.bOverride_DepthOfFieldFstop = true; P.DepthOfFieldFstop = Fstop;
	P.bOverride_DepthOfFieldFocalDistance = true; P.DepthOfFieldFocalDistance = FMath::Max(FocusCm, 1000.f);
}

// ------------------------------------------------------------------------------------------------------------------ sniper

AOverwatchSniperPawn::AOverwatchSniperPawn()
{
	SeatRole = EOverwatchRole::Sniper;
	Sfx = CreateDefaultSubobject<URollSfx>(TEXT("Sfx"));
	Kit.Cartridge = OverwatchBallistics::NormaMag338();   // the real build arrives in SetupSeat
}

void AOverwatchSniperPawn::SetupSeat()
{
	// The rifle hangs off a rig under the head so it points where the glass points and can kick on its own:
	// receiver under the eye, barrel out over the parapet, scope on top.
	Rig = NewObject<USceneComponent>(this, TEXT("Rig"));
	Rig->SetupAttachment(Head);
	Rig->RegisterComponent();
	// The bolt handle, on the right of the receiver: it lifts, comes back, goes forward and drops on R.
	BoltHandle = MakeBox(TEXT("BoltHandle"), Rig, FVector(4.f, 12.f, -9.f), FVector(2.5f, 9.f, 2.5f), GunColor);
	LookLoadout = OverwatchLoadout::Current();
	// the partner's rifle on this machine: the build the server sent, not this machine's own loadout file
	OverwatchLoadout::FLoadout Sent;
	FString Why;
	const bool bSent = !IsLocallyControlled() && !KitRecord.IsEmpty() && OverwatchLoadout::FLoadout::Parse(KitRecord, Sent, Why);
	if (bSent) { LookLoadout = Sent; }
	if (HasAuthority() && IsLocallyControlled()) { KitRecord = LookLoadout.Dump(); }
	if (!BuildRifleLook())
	{
		// the code-built rifle, where the real models aren't in the project
		MakeBox(TEXT("Stock"), Rig, FVector(-14.f, 6.f, -12.f), FVector(34.f, 5.f, 10.f), GunColor);
		MakeBox(TEXT("Receiver"), Rig, FVector(14.f, 6.f, -9.f), FVector(28.f, 5.5f, 7.f), GunColor);
		Barrel = MakeBox(TEXT("Barrel"), Rig, FVector(62.f, 6.f, -8.f), FVector(70.f, 3.f, 3.f), GunColor);
		MakeBox(TEXT("Brake"), Rig, FVector(99.f, 6.f, -8.f), FVector(8.f, 4.4f, 4.4f), GunColor);
		if (UStaticMeshComponent* Scope = MakeBox(TEXT("Scope"), Rig, FVector(16.f, 6.f, -3.f), FVector(36.f, 5.6f, 5.6f), GlassColor)) { Scope->SetOwnerNoSee(true); }
		MakeBox(TEXT("Bipod"), Rig, FVector(70.f, 6.f, -20.f), FVector(3.f, 22.f, 22.f), GunColor);
	}

	ApplyKit(bSent ? OverwatchLoadout::Rollup(Sent) : OverwatchLoadout::CurrentStats());
}

void AOverwatchSniperPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AOverwatchSniperPawn, KitRecord, COND_SkipOwner);
}

void AOverwatchSniperPawn::OnRep_KitRecord()
{
	if (IsLocallyControlled() || !Rig) { return; }   // before SetupSeat: it reads KitRecord itself
	OverwatchLoadout::FLoadout L;
	FString Why;
	if (!OverwatchLoadout::FLoadout::Parse(KitRecord, L, Why)) { UE_LOG(LogTheRange, Warning, TEXT("OW partner's loadout unreadable: %s"), *Why); return; }
	LookLoadout = L;
	BuildRifleLook();
	ApplyKit(OverwatchLoadout::Rollup(L));
}

namespace
{
	/** A project mesh under Parent, longest axis laid along X (or turned end for end), scaled so that axis is LenCm, centred on At. */
	UStaticMeshComponent* AddRealMesh(AActor* Owner, USceneComponent* Parent, const TCHAR* Path, const FVector& At, float LenCm, bool bFlip, bool bKeepAxes = false, const FRotator& Extra = FRotator::ZeroRotator)
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path);
		if (!M) { return nullptr; }
		const FBox B = M->GetBoundingBox();
		const FVector Sz = B.GetSize();
		FRotator R = bKeepAxes ? Extra : (Sz.X >= Sz.Y && Sz.X >= Sz.Z ? FRotator::ZeroRotator : Sz.Y >= Sz.Z ? FRotator(0.f, -90.f, 0.f) : FRotator(-90.f, 0.f, 0.f));
		if (bFlip) { R = (FRotator(0.f, 180.f, 0.f).Quaternion() * R.Quaternion()).Rotator(); }
		const float K = LenCm / FMath::Max(Sz.GetMax(), 1.f);
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
		C->SetStaticMesh(M);
		C->SetupAttachment(Parent);
		C->SetRelativeRotation(R);
		C->SetRelativeScale3D(FVector(K));
		C->SetRelativeLocation(At - R.RotateVector(B.GetCenter() * K));
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		return C;
	}
}

bool AOverwatchSniperPawn::BuildRifleLook()
{
	// The rifle in the hide is the one on the loadout screen (Knox): the M700 body with the optic, muzzle device and support
	// picked there, in the same layout as the studio's (OverwatchLoadoutStudio.cpp), moved onto this rig: the body runs
	// X -32 .. 73.7 with its bore at Z 1.5; on the rig the bore sits 6 cm right of the eye and 8 cm under it.
	if (!LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Overwatch/Rifle/M700/sm_1.sm_1"))) { return false; }
	for (UStaticMeshComponent* C : RifleLook) { if (C) { C->DestroyComponent(); } }
	RifleLook.Reset();
	if (LookScopeRoot) { LookScopeRoot->DestroyComponent(); LookScopeRoot = nullptr; }
	const FVector O(0.f, 6.f, -9.5f);
	auto Keep = [this](UStaticMeshComponent* C) { if (C) { RifleLook.Add(C); } return C; };
	const FRotator MeshToRifle = OverwatchM700MeshToRifle();
	for (const TCHAR* Path : { TEXT("/Game/Overwatch/Rifle/M700/sm_1.sm_1"), TEXT("/Game/Overwatch/Rifle/M700/sm_0.sm_0"), TEXT("/Game/Overwatch/Rifle/M700/sm_2.sm_2") })
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path);
		if (!M) { continue; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(M);
		C->SetupAttachment(Rig);
		C->SetRelativeLocation(O);
		C->SetRelativeRotation(MeshToRifle);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		Keep(C);
	}
	using namespace OverwatchLoadout;
	const FLoadout& L = LookLoadout;
	LookBipod = nullptr;
	// optic: each its own model, as in the studio
	LookOptic = nullptr;
	if (const FPart* P = L.Get(ESlot::Optic))
	{
		const FString Id = P->Id;
		const TCHAR* Path = Id == TEXT("fixed_10") ? TEXT("/Game/Overwatch/Optics/ScopeRework/SM_OW_ScopeRework.SM_OW_ScopeRework")
			: Id == TEXT("scope_3_18") ? TEXT("/Game/Overwatch/Optics/Vx6/SCOPE.SCOPE")
			: Id == TEXT("scope_7_35") ? TEXT("/Game/Overwatch/Optics/Atacr/SM_OW_Atacr.SM_OW_Atacr")
			: TEXT("/Game/FPS_Weapon_Bundle/Weapons/Meshes/Accessories/SM_Scope_25x56_X.SM_Scope_25x56_X");
		const float Len = Id == TEXT("fixed_10") ? 30.f : Id == TEXT("scope_3_18") ? 35.f : Id == TEXT("scope_7_35") ? 44.f : 40.f;
		const float Drop = Id == TEXT("scope_7_35") ? -2.5f : 0.f;
		LookOptic = Keep(AddRealMesh(this, Rig, Path, O + FVector(13.f, 0.f, 8.f + Drop), Len, false));   // seen by the shooter too (Knox); TickSeat hides it behind the glass
		if (!LookOptic)
		{
			// The optic's model isn't in this checkout (the FPS Weapon Bundle is fetched separately, FETCH_ASSETS.md): the hide showed a
			// bare rail with the 5-25x "equipped" (README valley frame). Build the code scope the studio falls back to, under one parent
			// so TickSeat hides it behind the glass as one piece.
			USceneComponent* Scope = NewObject<USceneComponent>(this, MakeUniqueObjectName(this, USceneComponent::StaticClass(), TEXT("LookScope")));
			Scope->SetupAttachment(Rig);
			Scope->SetRelativeLocation(O + FVector(13.f, 0.f, 8.f));
			Scope->RegisterComponent();
			const float Bell = Id == TEXT("fixed_10") ? 4.4f : Id == TEXT("scope_3_18") ? 5.2f : Id == TEXT("scope_7_35") ? 6.8f : 6.f;
			const float X0 = -Len * 0.35f, X1 = Len * 0.35f;
			Keep(MakeTube(TEXT("ScopeTube"), Scope, X0, X1, 3.f, GunColor));
			Keep(MakeTube(TEXT("ScopeEye"), Scope, X0 - 7.f, X0, 4.4f, GunColor));
			Keep(MakeTube(TEXT("ScopeRing"), Scope, X0 + 0.5f, X0 + 3.f, 3.9f, GlassColor));
			Keep(MakeTube(TEXT("ScopeShoulder"), Scope, X1, X1 + 3.f, (3.f + Bell) * 0.5f, GunColor));
			Keep(MakeTube(TEXT("ScopeBell"), Scope, X1 + 3.f, X1 + 8.f, Bell, GunColor));
			if (UStaticMeshComponent* T = MakeBox(TEXT("ScopeTurret"), Scope, FVector(0.f, 0.f, 2.6f), FVector(3.2f, 3.2f, 2.6f), GlassColor)) { Keep(T); }
			if (UStaticMeshComponent* W = MakeBox(TEXT("ScopeWind"), Scope, FVector(0.f, 2.6f, 0.f), FVector(3.f, 2.4f, 3.f), GlassColor)) { Keep(W); }
			for (int32 Ring = 0; Ring < 2; ++Ring)
			{
				const float Rx = Ring == 0 ? -6.f : 6.f;
				if (UStaticMeshComponent* R = MakeBox(TEXT("ScopeMount"), Scope, FVector(Rx, 0.f, -2.4f), FVector(1.6f, 3.6f, 3.2f), GlassColor)) { Keep(R); }
			}
			LookScopeRoot = Scope;
		}
	}
	// muzzle device on the muzzle, its rear face on the crown (measured off the mesh: the typed 73.7 / 1.5 left it floating off
	// the end, Knox 2026-12-16); the shot's blast comes from its far end
	const FVector Crown = O + OverwatchM700Muzzle();
	float Device = 0.f;
	if (const FPart* P = L.Get(ESlot::Muzzle))
	{
		const FString Id = P->Id;
		if (Id == TEXT("muzzle_can"))
		{
			Device = 21.f;
			if (!Keep(AddRealMesh(this, Rig, TEXT("/Game/FPS_Weapon_Bundle/Weapons/Meshes/Accessories/SM_Suppressor5.SM_Suppressor5"), Crown + FVector(10.5f, 0.f, 0.f), 21.f, false)))
			{ Keep(MakeBox(TEXT("LookCan"), Rig, Crown + FVector(10.5f, 0.f, 0.f), FVector(21.f, 4.4f, 4.4f), GunColor)); }
		}
		else if (Id == TEXT("muzzle_brake"))
		{
			// the studio's brake: a body on the crown with three ports a side
			Device = 7.f;
			Keep(MakeTube(TEXT("LookBrake"), Rig, 0.f, 7.f, 3.f, GunColor, Crown));
			for (int32 i = 0; i < 3; ++i) { for (int32 s = -1; s <= 1; s += 2) { Keep(MakeBox(TEXT("LookBrakePort"), Rig, Crown + FVector(1.5f + i * 2.f, s * 1.3f, 0.f), FVector(1.f, 1.f, 2.2f), GlassColor)); } }
		}
		else if (Id == TEXT("muzzle_hider")) { Device = 6.f; Keep(MakeBox(TEXT("LookHider"), Rig, Crown + FVector(3.f, 0.f, 0.f), FVector(6.f, 2.6f, 2.6f), GunColor)); }
	}
	MuzzleLocal = Crown + FVector(Device + 1.f, 0.f, 0.f);
	// support: Trin's bipod and rear bag (Content/Overwatch/Meshes), boxes where they aren't in
	if (const FPart* P = L.Get(ESlot::Support))
	{
		const FString Id = P->Id;
		if (Id == TEXT("support_bipod") || Id == TEXT("support_both"))
		{
			LookBipod = Keep(AddRealMesh(this, Rig, TEXT("/Game/Overwatch/Meshes/SM_OW_Bipod.SM_OW_Bipod"), O + FVector(47.f, 0.f, -2.f - 11.f), 26.f, false, true));
			if (!LookBipod) { LookBipod = Keep(MakeBox(TEXT("LookBipod"), Rig, O + FVector(47.f, 0.f, -13.f), FVector(3.f, 22.f, 22.f), GunColor)); }
		}
		if (Id == TEXT("support_bag") || Id == TEXT("support_both"))
		{
			Keep(AddRealMesh(this, Rig, TEXT("/Game/Overwatch/Meshes/SM_OW_ShootingBag.SM_OW_ShootingBag"), O + FVector(-24.f, 0.f, -17.5f), 21.f, false, true));
		}
	}
	// the rifle is a foot from the eye: hold its textures at full resolution instead of letting streaming pick a far mip
	for (UStaticMeshComponent* C : RifleLook) { if (C) { C->bForceMipStreaming = true; C->PrestreamTextures(30.f, true); } }
	if (BoltHandle) { BoltHandle->SetVisibility(false); }   // the M700 has its own bolt
	return true;
}

void AOverwatchSniperPawn::ApplyKit(const OverwatchLoadout::FStats& In)
{
	const int32 WasRounds = Kit.Rounds;
	Kit = In;
	if (RoundsInMag > Kit.Rounds || RoundsInMag == WasRounds) { RoundsInMag = Kit.Rounds; }
	ZeroMils = OverwatchBallistics::ZeroAngle(Kit.Cartridge, CvZero.GetValueOnGameThread()) * 1000.f;
	UE_LOG(LogTheRange, Display, TEXT("OW rifle: %s at %.0f m/s, %.0f m zero = %.2f mil above the bore, %.0f-%.0fx, %d rd."), Kit.Cartridge.Name, Kit.Cartridge.MuzzleVelocity, CvZero.GetValueOnGameThread(), ZeroMils, Kit.ScopeLo, Kit.ScopeHi, Kit.Rounds);
	// The dope card taped to the stock: elevation for this hide's angles, no wind. A blank book carries none.
	Dope.Reset();
	if (Kit.DopeLevel < 2) { return; }
	const float HideM = GetActorLocation().Z * 0.01f;
	// Rows are LINE-OF-SIGHT range (what the rangefinders read), to a mark on the valley floor; the plates are named by their
	// horizontal range, so the 1000 m plate is about 1020 m on this card (audit DV-1: reading its row by name dialled 0.26 mil low).
	const int32 Ranges[] = { 300, 400, 500, 600, 800, 1000, 1200, 1500, 1800 };
	for (int32 R : Ranges)
	{
		const float Angle = -FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(HideM / float(R), -1.f, 1.f)));
		float E = 0.f, T = 0.f, D = 0.f;
		OverwatchBallistics::Solve(Kit.Cartridge, CvZero.GetValueOnGameThread(), float(R), Angle, E, T, D);
		FDopeRow Row; Row.RangeM = R; Row.Mils = E; Row.TofS = T;
		Dope.Add(Row);
	}
}

float AOverwatchSniperPawn::ZeroRangeM() const { return CvZero.GetValueOnGameThread(); }

void AOverwatchSniperPawn::ServerLoadout_Implementation(const FString& Record)
{
	OverwatchLoadout::FLoadout L;
	FString Why;
	if (!OverwatchLoadout::FLoadout::Parse(Record, L, Why)) { UE_LOG(LogTheRange, Warning, TEXT("OW loadout refused: %s"), *Why); return; }
	LookLoadout = L;
	BuildRifleLook();
	ApplyKit(OverwatchLoadout::Rollup(L));
	KitRecord = Record;
}

bool AOverwatchPawn::LookDevCamOn() { return !CvLookDevCam.GetValueOnGameThread().TrimStartAndEnd().IsEmpty(); }

void AOverwatchSniperPawn::TickBipodRest()
{
	// The bipod hangs off the rig, which turns with the look, and the eye sits higher over the pad than the bipod is long: its feet
	// stood in the air (README valley frame). A sandbag rest on the pad under them, its top held at the lower foot.
	if (!LookBipod || !LookBipod->IsVisible())
	{
		if (BipodRest) { BipodRest->SetVisibility(false); }
		return;
	}
	const FBox Feet = LookBipod->Bounds.GetBox();
	const FVector Under(Feet.GetCenter().X, Feet.GetCenter().Y, Feet.Min.Z);
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(OwBipodRest), false, this);
	const float PadZ = GetWorld()->LineTraceSingleByChannel(Hit, Under + FVector(0.f, 0.f, 5.f), Under - FVector(0.f, 0.f, 200.f), ECC_Visibility, Q) ? float(Hit.ImpactPoint.Z) : float(GetActorLocation().Z);
	const float Height = FMath::Max(float(Under.Z) - PadZ, 0.f) + 2.f;   // a little into the pad and up round the feet
	if (!BipodRest)
	{
		UStaticMesh* Bag = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Overwatch/Meshes/SM_OW_ShootingBag.SM_OW_ShootingBag"));
		if (!Bag) { return; }
		BipodRest = NewObject<UStaticMeshComponent>(this, TEXT("BipodRest"));
		BipodRest->SetStaticMesh(Bag);
		BipodRest->SetupAttachment(Seat);
		BipodRest->SetAbsolute(true, true, true);
		BipodRest->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BipodRest->RegisterComponent();
	}
	BipodRest->SetVisibility(Height > 3.f);
	// scale the bag to a 40 x 46 cm footprint across the feet and the height wanted, its bottom on the pad
	const FBox B = BipodRest->GetStaticMesh()->GetBoundingBox();
	const FVector Sz = B.GetSize();
	const FRotator R(0.f, GetActorRotation().Yaw + Yaw + 90.f, 0.f);   // long side across the line of fire, under both feet
	const FVector K(46.f / FMath::Max(Sz.X, 1.), 34.f / FMath::Max(Sz.Y, 1.), Height / FMath::Max(Sz.Z, 1.));
	const FVector Centre(Under.X, Under.Y, PadZ + Height * 0.5f - 1.f);
	BipodRest->SetWorldRotation(R);
	BipodRest->SetWorldScale3D(K);
	BipodRest->SetWorldLocation(Centre - R.RotateVector(B.GetCenter() * K));
}

FString AOverwatchSniperPawn::DeviceText() const
{
	const float Now = GetWorld()->GetTimeSeconds();
	const TCHAR* Bolt = Now < BoltBusyUntil ? TEXT("cycling") : (bChambered ? TEXT("ready") : (RoundsInMag > 0 ? TEXT("R: bolt") : TEXT("R: reload")));
	FString Lrf = Now < LaseShownUntil ? FString::Printf(TEXT("LRF %.0f m  %+.1f deg"), LasedM, LasedAngle) : FString(TEXT("MMB: range"));
	// one line; the dope card is its own panel now (AOverwatchHUD::DrawDopeCard), not a string under the dials
	return FString::Printf(TEXT("%4.1fx   %d rd   %s   |   %s"), Mag, RoundsInMag, Bolt, *Lrf);
}

FVector AOverwatchSniperPawn::BoreDirection() const
{
	// The scope's line of sight, with the sway and the recoil the shooter is looking through right now.
	FRotator Los = Head->GetComponentRotation();
	Los.Pitch += (Sway.Y + RecoilPitch) * MilToDeg;
	Los.Yaw += (Sway.X + RecoilYaw) * MilToDeg;
	// The bore sits above it by the zero plus the dialled elevation, and off it by the dialled windage (dial right, hit right).
	Los.Pitch += (ZeroMils + ElevMils) * MilToDeg;
	Los.Yaw += WindMils * MilToDeg;
	return Los.Vector();
}

void AOverwatchSniperPawn::TickSeat(float Dt, APlayerController* PC)
{
	// The shooter sees the scope on the rifle until the eye goes to the glass; then it would sit in front of the scope view.
	// (ow.LookDevCam pulls the camera back off the eye: the scope stays on the rail in that frame)
	const bool bHideOptic = GlassT > 0.02f && !LookDevCamOn();
	if (LookOptic) { LookOptic->SetOwnerNoSee(bHideOptic); }
	if (LookScopeRoot)
	{
		TArray<USceneComponent*> Kids;
		LookScopeRoot->GetChildrenComponents(true, Kids);
		for (USceneComponent* K : Kids) { if (UPrimitiveComponent* Pc = Cast<UPrimitiveComponent>(K)) { Pc->SetOwnerNoSee(bHideOptic); } }
	}
	TickBipodRest();
	// Loadout: pick up a change from the screen; a client sends its build so the server flies the same round.
	if (IsLocallyControlled() && KitRev != OverwatchLoadout::Revision())
	{
		KitRev = OverwatchLoadout::Revision();
		if (LookLoadout.Dump() != OverwatchLoadout::Current().Dump()) { LookLoadout = OverwatchLoadout::Current(); BuildRifleLook(); }
		ApplyKit(OverwatchLoadout::CurrentStats());
		if (!HasAuthority()) { ServerLoadout(OverwatchLoadout::Current().Dump()); }
		else { KitRecord = OverwatchLoadout::Current().Dump(); }
	}
	// Recoil: an underdamped spring on the sight picture - the jump, then it swings back through the target and settles. The
	// view carries it, so the splash is usually lost to the shooter. The rig has its own stiffer spring: back, up, muzzle rise.
	{
		const float K = CvRecoilK.GetValueOnGameThread(), Z = CvRecoilZeta.GetValueOnGameThread();
		const float C = 2.f * Z * FMath::Sqrt(K);
		// Substepped: the rig spring (k 900) goes unstable past ~67 ms, and one hitch (a shader compile when the loadout opens, the
		// kill-cam's dilation change) blew it to NaN and the rifle with it, the black "x-ray" shape in Knox's playtest. A NaN resets.
		auto Spring = [&](float& X, float& V, float Kk, float Cc)
		{
			const int32 N = FMath::Clamp(FMath::CeilToInt(Dt / (1.f / 240.f)), 1, 64);
			const float H = FMath::Min(Dt, 0.25f) / N;
			for (int32 i = 0; i < N; ++i) { V += (-Kk * X - Cc * V) * H; X += V * H; }
			if (!FMath::IsFinite(X) || !FMath::IsFinite(V)) { X = 0.f; V = 0.f; }
		};
		Spring(RecoilPitch, RecoilPitchV, K, C);
		Spring(RecoilYaw, RecoilYawV, K, C);
		Spring(RecoilRoll, RecoilRollV, K * 1.5f, C * 1.2f);
		Spring(RigBack, RigBackV, 900.f, 45.f);
		Spring(RigUp, RigUpV, 700.f, 38.f);
		Spring(RigPitch, RigPitchV, 700.f, 36.f);
	}
	// The bolt: the picture dips and rolls right while the hand works it, and comes back.
	float BoltDip = 0.f, BoltRoll = 0.f;
	{
		const float T = GetWorld()->GetTimeSeconds() - BoltStarted;
		const float Dur = FMath::Max(CvBolt.GetValueOnGameThread(), 0.2f);
		if (T >= 0.f && T < Dur) { const float S = FMath::Sin(FMath::Clamp(T / Dur, 0.f, 1.f) * PI); BoltDip = -2.2f * S; BoltRoll = 5.f * S; }
	}
	if (Camera) { Camera->SetRelativeRotation(FRotator((Sway.Y + RecoilPitch) * MilToDeg + BoltDip, (Sway.X + RecoilYaw) * MilToDeg, RecoilRoll + BoltRoll)); }
	// Off the glass the shooter's rifle rides forward, low and a touch right, so the scope sits ahead of the eye instead of
	// around it (Knox's playtest: the eyepiece was behind the camera and clipped into black shards); on the glass it lines up.
	const FVector Carry = (IsLocallyControlled() && RifleLook.Num() > 0) ? FVector(26.f, 4.f, -9.f) * (1.f - GlassT) : FVector::ZeroVector;
	if (Rig) { Rig->SetRelativeLocation(FVector(-RigBack, 0.f, RigUp) + Carry); Rig->SetRelativeRotation(FRotator(RigPitch + BoltDip * 0.5f, 0.f, BoltRoll * 0.6f)); }
	if (BoltHandle)
	{
		// Lift 90 deg over the first fifth, back 7 cm through the middle, forward, drop over the last fifth.
		const float T = GetWorld()->GetTimeSeconds() - BoltStarted;
		const float Dur = FMath::Max(CvBolt.GetValueOnGameThread(), 0.2f);
		float Lift = 0.f, Back = 0.f;
		if (T >= 0.f && T < Dur)
		{
			const float U = T / Dur;
			Lift = U < 0.2f ? U / 0.2f : (U > 0.8f ? (1.f - U) / 0.2f : 1.f);
			Back = U < 0.2f ? 0.f : (U < 0.5f ? (U - 0.2f) / 0.3f : (U < 0.8f ? (0.8f - U) / 0.3f : 0.f));
		}
		BoltHandle->SetRelativeLocation(FVector(4.f - Back * 7.f, 12.f - Lift * 3.5f, -9.f + Lift * 5.f));
		BoltHandle->SetRelativeRotation(FRotator(0.f, 0.f, -Lift * 90.f));
	}
	// Showcase: the glass on one plate, dialled to the card's number for it (the README scope frame).
	if (IsLocallyControlled() && CvAimPlate.GetValueOnGameThread() > 0)
	{
		for (TActorIterator<AOverwatchRange> It(GetWorld()); It; ++It)
		{
			for (const AOverwatchRange::FPlate& P : It->Plates())
			{
				if (P.RangeM != CvAimPlate.GetValueOnGameThread()) { continue; }
				const FVector ToPlate = P.Center - EyeLocation();
				const FRotator To = ToPlate.Rotation();
				Yaw = FRotator::NormalizeAxis(To.Yaw - GetActorRotation().Yaw);
				Pitch = To.Pitch;
				// the real eye-to-plate line of sight and angle, as AutoTest flies it (it was the plate's horizontal name: 0.28 mil low at 1800)
				const float LosM = ToPlate.Size() * 0.01f;
				const float AngleDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(ToPlate.Z / FMath::Max(ToPlate.Size(), 1.f), -1.f, 1.f)));
				float E = 0.f, T = 0.f, D = 0.f;
				OverwatchBallistics::Solve(Kit.Cartridge, CvZero.GetValueOnGameThread(), LosM, AngleDeg, E, T, D);
				ElevMils = FMath::RoundToFloat(E * 10.f) / 10.f;   // what the card says, to the click
				WindMils = 0.f;
				if (CvAimMag.GetValueOnGameThread() > 0.f) { float Lo, Hi; MagRange(Lo, Hi); Mag = FMath::Clamp(CvAimMag.GetValueOnGameThread(), Lo, Hi); }
			}
			break;
		}
	}
	// The solo spotter's shooter: dial the lased range and angle (a tenth of a mil of reading error either way), hold
	// spin drift, no wind, and send. The look follows the mark so the spotter sees the barrel come onto it.
	if (bAiRifle && HasAuthority() && AiShotAt > 0.f)
	{
		const float Now = GetWorld()->GetTimeSeconds();
		const FVector Eye = EyeLocation();
		const FVector To = AiMark - Eye;
		const FRotator Look = To.Rotation();
		RepYaw = Yaw = FRotator::NormalizeAxis(Look.Yaw - GetActorRotation().Yaw);
		RepPitch = Pitch = Look.Pitch;
		if (Now >= AiShotAt && Now >= BoltBusyUntil && !AOverwatchBulletCam::IsRunning(GetWorld()) && !ARollKillCam::IsRunning(GetWorld()))
		{
			AiShotAt = 0.f;
			const float LosM = To.Size() * 0.01f;
			const float AngleDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(To.Z / FMath::Max(To.Size(), 1.f), -1.f, 1.f)));
			float Elev = 0.f, Tof = 0.f, Drift = 0.f;
			OverwatchBallistics::Solve(Kit.Cartridge, CvZero.GetValueOnGameThread(), LosM, AngleDeg, Elev, Tof, Drift);
			FRandomStream Err(1013 * ++AiShots);
			ElevMils = FMath::RoundToFloat((Elev + Err.FRandRange(-0.1f, 0.1f)) * 10.f) * 0.1f;
			WindMils = FMath::RoundToFloat(-Drift * 10.f) * 0.1f;
			// A wind call is the whole hold (wind and spin): the shooter dials what the spotter called, right or wrong.
			for (TActorIterator<AOverwatchSpotterPawn> Sp(GetWorld()); Sp; ++Sp) { if (Sp->bWindCalled) { WindMils = Sp->WindCallMils; break; } }
			FRotator Los = Look; Los.Pitch += (ZeroMils + ElevMils) * MilToDeg; Los.Yaw += WindMils * MilToDeg;
			UE_LOG(LogTheRange, Display, TEXT("OW solo spotter: shooter sends at %.0f m LOS, E %+.1f W %+.1f"), LosM, ElevMils, WindMils);
			BoltBusyUntil = Now + FMath::Max(CvBolt.GetValueOnGameThread(), 0.2f) + 1.f;
			ServerFire_Implementation(Eye, Los.Vector());
		}
	}
	// Validation: solve each plate from the eye and fire the solution. A hit inside the plate means the solver and the flight agree.
	if (HasAuthority() && CvAutoTest.GetValueOnGameThread() != 0)
	{
		const float Now = GetWorld()->GetTimeSeconds();
		AOverwatchRange* Range = nullptr;
		for (TActorIterator<AOverwatchRange> It(GetWorld()); It; ++It) { Range = *It; break; }
		if (AutoTestAt <= 0.f)
		{
			AutoTestAt = Now + 3.f;
			// AutoTest validates the solver against the flight with no wind: its solutions hold spin drift only, so a rolled
			// session wind made every round miss (audit DV-6, 0/5 at 6.5 m/s). Calm the air for the run.
			if (IConsoleVariable* W = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.Wind"))) { W->Set(0.f, ECVF_SetByCode); }
			UE_LOG(LogTheRange, Display, TEXT("OW autotest: wind forced to 0 (ow.Wind) for the validation run."));
		}
		if (Range && AutoTestNext < Range->Plates().Num() && Now >= AutoTestAt)
		{
			const AOverwatchRange::FPlate& P = Range->Plates()[AutoTestNext];
			const FVector Eye = EyeLocation();
			const FVector ToPlate = P.Center - Eye;
			const float LosM = ToPlate.Size() * 0.01f;
			const float AngleDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(ToPlate.Z / FMath::Max(ToPlate.Size(), 1.f), -1.f, 1.f)));
			float Elev = 0.f, Tof = 0.f, Drift = 0.f;
			OverwatchBallistics::Solve(Kit.Cartridge, CvZero.GetValueOnGameThread(), LosM, AngleDeg, Elev, Tof, Drift);
			// The bore: the line of sight, raised by zero + solution in its own vertical plane, swung left by the drift it will walk right.
			FRotator Los = ToPlate.Rotation();
			Los.Pitch += (ZeroMils + Elev) * MilToDeg;
			Los.Yaw -= Drift * MilToDeg;
			ElevMils = Elev; WindMils = -Drift;
			UE_LOG(LogTheRange, Display, TEXT("OW autotest: plate %d m  los %.1f m  angle %.1f deg  solve E %.2f mil  drift %.2f mil  tof %.2f s"), P.RangeM, LosM, AngleDeg, Elev, Drift, Tof);
			bChambered = true;
			ServerFire(Eye, Los.Vector());
			++AutoTestNext;
			AutoTestAt = Now + 4.f;
		}
		else if (Range && AutoTestNext == Range->Plates().Num() && Now >= AutoTestAt)
		{
			// One more: the nearest body, centre mass, so the wound model and the kill-cam get run headless.
			// the nearest one the eye can see the chest of (bodies behind the berm are skipped), aimed at the upper chest
			ARollOpp* Nearest = nullptr; float Best = 1e12f;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(OwAutoTestBody), false, this);
			for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It)
			{
				if (It->IsDead() || !It->GetMesh()) { continue; }
				const FVector Chest = It->GetMesh()->GetBoneLocation(TEXT("spine_04"));
				FHitResult H;
				if (GetWorld()->LineTraceSingleByChannel(H, EyeLocation(), Chest, ECC_Visibility, Q) && H.GetActor() != *It) { continue; }
				const float D = FVector::DistSquared(It->GetActorLocation(), GetActorLocation());
				if (D < Best) { Best = D; Nearest = *It; }
			}
			if (Nearest && Nearest->GetMesh())
			{
				const FVector Eye = EyeLocation();
				const FVector Aim = Nearest->GetMesh()->GetBoneLocation(TEXT("spine_04"));
				const FVector To = Aim - Eye;
				const float LosM = To.Size() * 0.01f;
				const float AngleDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(To.Z / FMath::Max(To.Size(), 1.f), -1.f, 1.f)));
				float Elev = 0.f, Tof = 0.f, Drift = 0.f;
				OverwatchBallistics::Solve(Kit.Cartridge, CvZero.GetValueOnGameThread(), LosM, AngleDeg, Elev, Tof, Drift);
				FRotator Los = To.Rotation(); Los.Pitch += (ZeroMils + Elev) * MilToDeg; Los.Yaw -= Drift * MilToDeg;
				UE_LOG(LogTheRange, Display, TEXT("OW autotest: body at %.0f m, solve E %.2f"), LosM, Elev);
				ElevMils = Elev; WindMils = -Drift;   // the turrets and the shot log show the dial it fired (it kept the 1800 m dial)
				bChambered = true;
				ServerFire(Eye, Los.Vector());
			}
			++AutoTestNext;
			AutoTestAt = Now + 4.f;
		}
	}

	if (!IsLocallyControlled() || !PC) { return; }
	// While a cam runs the rifle is off your shoulder: no fire, bolt, dial or lase (a click during the cam fired blind).
	if (ARollKillCam::IsRunning(GetWorld()) || AOverwatchBulletCam::IsRunning(GetWorld())) { bPrevFire = PC->IsInputKeyDown(EKeys::LeftMouseButton); return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const float Click = PC->IsInputKeyDown(EKeys::LeftShift) ? 1.f : 0.1f;
	bool bClicked = false;
	if (PC->WasInputKeyJustPressed(EKeys::Up)) { ElevMils = FMath::Clamp(ElevMils + Click, -5.f, 30.f); bClicked = true; }
	if (PC->WasInputKeyJustPressed(EKeys::Down)) { ElevMils = FMath::Clamp(ElevMils - Click, -5.f, 30.f); bClicked = true; }
	if (PC->WasInputKeyJustPressed(EKeys::Right)) { WindMils = FMath::Clamp(WindMils + Click, -10.f, 10.f); bClicked = true; }
	if (PC->WasInputKeyJustPressed(EKeys::Left)) { WindMils = FMath::Clamp(WindMils - Click, -10.f, 10.f); bClicked = true; }
	if (bClicked)
	{
		ElevMils = FMath::RoundToFloat(ElevMils * 10.f) * 0.1f; WindMils = FMath::RoundToFloat(WindMils * 10.f) * 0.1f;
		TurretShownUntil = Now + 2.5f;
		if (Sfx) { Sfx->Play(TEXT("click"), 0.3f, 0.06f, nullptr, Click > 0.5f ? 2.6f : 3.2f); }
	}

	if (PC->WasInputKeyJustPressed(EKeys::R) && Now >= BoltBusyUntil)
	{
		if (!bChambered && RoundsInMag > 0)
		{
			BoltBusyUntil = Now + CvBolt.GetValueOnGameThread(); BoltStarted = Now; bChambered = true;
			if (Sfx) { Sfx->Play(TEXT("click"), 0.7f, 0.08f, nullptr, 0.8f); Sfx->Play(TEXT("click"), 0.7f, 0.08f, nullptr, 0.7f, CvBolt.GetValueOnGameThread() * 0.6f); }
			// The case leaves the port on the right of the receiver: up, right and a little back, with the bolt's own throw.
			if (AOverwatchFx* Fx = AOverwatchFx::Get(GetWorld()))
			{
				const FTransform H = Head->GetComponentTransform();
				Fx->Brass(H.TransformPosition(FVector(12.f, 10.f, -7.f)), H.Rotator(), H.TransformVectorNoScale(FVector(FMath::FRandRange(-60.f, -20.f), FMath::FRandRange(150.f, 260.f), FMath::FRandRange(120.f, 220.f))));
			}
		}
		else if (RoundsInMag <= 0) { BoltBusyUntil = Now + Kit.ReloadSeconds; RoundsInMag = Kit.Rounds; bChambered = true; }
	}

	// The rangefinder in the scope: middle mouse lases what the reticle is on and shows the distance. The hold is yours to
	// read off the dope strip and click in - the scope does not dial itself.
	if (PC->WasInputKeyJustPressed(EKeys::MiddleMouseButton))
	{
		const FVector From = EyeLocation();
		const FVector LookDir = Camera ? Camera->GetForwardVector() : GetActorForwardVector();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(OverwatchScopeLrf), true);
		for (TActorIterator<AOverwatchPawn> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, From, From + LookDir * 500000.f, ECC_Visibility, Params) && Hit.bBlockingHit)
		{
			const float LosM = Hit.Distance * 0.01f;
			const float AngleDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((Hit.ImpactPoint.Z - From.Z) / FMath::Max(Hit.Distance, 1.f), -1.f, 1.f)));
			LasedM = LosM; LasedAngle = AngleDeg; LaseShownUntil = Now + 6.f;
			if (Sfx) { Sfx->Play(TEXT("click"), 0.4f, 0.f, nullptr, 2.2f); }
		}
	}

	const bool bFire = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	if (bFire && !bPrevFire && bChambered && Now >= BoltBusyUntil) { Fire(); }
	bPrevFire = bFire;
}

void AOverwatchSniperPawn::Fire()
{
	const FVector Origin = EyeLocation();
	const FVector Dir = BoreDirection();
	bChambered = false;
	RoundsInMag = FMath::Max(RoundsInMag - 1, 0);
	// The kick goes in as velocity: the picture is still on target the frame the round leaves, then it climbs.
	const float R = CvRecoil.GetValueOnGameThread() * Kit.RecoilMul;
	const float K = CvRecoilK.GetValueOnGameThread();
	RecoilPitchV += R * FMath::Sqrt(K) * 1.1f;
	RecoilYawV += R * FMath::Sqrt(K) * FMath::FRandRange(0.1f, 0.4f);   // walks right, like a right-hander's string
	RecoilRollV += FMath::FRandRange(8.f, 16.f) * FMath::Sqrt(K) * 0.1f;
	RigBackV += 90.f; RigUpV += 40.f; RigPitchV += 60.f;
	if (!HasAuthority()) { ServerDope(ElevMils, WindMils, LasedM); }   // reliable and ordered: it lands before the shot
	ServerFire(Origin, Dir);
}

void AOverwatchSniperPawn::ServerFire_Implementation(FVector_NetQuantize100 Origin, FVector_NetQuantizeNormal Dir)
{
	UWorld* World = GetWorld();
	TArray<AActor*> Ignore;
	for (TActorIterator<AOverwatchPawn> It(World); It; ++It) { Ignore.Add(*It); }

	OverwatchBallistics::FResult R;
	OverwatchBallistics::Fly(World, Kit.Cartridge, Origin, Dir, Ignore, 6.f, -200000.f, 25, R);

	FOverwatchShotReport Rep;
	Rep.Origin = Origin;
	Rep.Impact = R.ImpactCm;
	Rep.Normal = R.bHit ? R.Hit.ImpactNormal : FVector::UpVector;
	Rep.TimeOfFlight = R.TimeOfFlight;
	Rep.RangeM = R.RangeM;
	Rep.ImpactSpeed = R.ImpactSpeed;
	for (const FVector& P : R.Path) { Rep.Path.Add(P); }

	AOverwatchRange* Range = nullptr;
	for (TActorIterator<AOverwatchRange> It(World); It; ++It) { Range = *It; break; }
	if (R.bHit && Range)
	{
		Rep.Plate = Range->PlateIndex(R.Hit.GetComponent());
		if (Rep.Plate >= 0)
		{
			const AOverwatchRange::FPlate& P = Range->Plates()[Rep.Plate];
			Rep.OffY = R.ImpactCm.Y - P.Center.Y;
			Rep.OffZ = R.ImpactCm.Z - P.Center.Z;
			Rep.HitKind = uint8(EOverwatchHitKind::Steel);
			Rep.Label = FString::Printf(TEXT("%d m PLATE"), P.RangeM);
			Rep.Score = P.RangeM / 10;
		}
	}
	// A body: ROLL's anatomy decides what the round did, and ROLL's kill-cam decides whether anyone gets to watch it.
	if (R.bHit)
	{
		if (ARollOpp* Opp = Cast<ARollOpp>(R.Hit.GetActor()))
		{
			const int32 Caliber = Kit.Cartridge.RollCaliber;
			TArray<FRollAnatPiece> Anat;
			FRollWound Wound;
			RollBuildAnatomy(Opp->GetMesh(), Anat);
			RollEvaluateWound(Opp->GetMesh(), Anat, R.ImpactCm, R.ImpactDir, Caliber, Wound);
			// OVERWATCH's wound profile along the real anatomy (OverwatchWound): the trauma note, the drawn channel, and the marks
			OverwatchWound::FProfile Wp;
			bool bWp = false;
			if (UOverwatchAnatomyComponent* A = UOverwatchAnatomyComponent::Ensure(Opp, Opp->GetMesh()))
			{
				float BodyCm = Wound.Length;
				FHitResult Back;
				const FCollisionQueryParams Bq(SCENE_QUERY_STAT(OwWoundHull), false);
				if (Opp->GetMesh()->LineTraceComponent(Back, R.ImpactCm + R.ImpactDir * 120.f, R.ImpactCm + R.ImpactDir * 2.f, Bq)) { BodyCm = FVector::Dist(R.ImpactCm, Back.ImpactPoint); }
				bWp = OverwatchWound::Evaluate(A, R.ImpactCm, R.ImpactDir, BodyCm, OverwatchWound::RoundFor(R.ImpactSpeed, int32(Kit.Bullet)), Wp);
				if (bWp) { OverwatchWound::Remember(Opp, Wp); AOverwatchWoundFx::Spawn(Opp, Wp); }
			}
			UOverwatchHdOppComponent::MarkWound(Opp, R.Hit, R.ImpactDir, bWp ? Wp.bExit : Wound.bExited, bWp ? Wp.TrackCm : Wound.Length, bWp ? Wp.YawOnsetCm >= 0.f : Wound.Length > 20.f, 8.6f);
			const FVector MuzzleWorld = (Rig ? Rig : Head)->GetComponentTransform().TransformPosition(MuzzleLocal);
			// The cam gates on Hit.Distance (ROLL's hitscan fills it with the full range); on a stepped flight it is the last 2 ms step.
			FHitResult CamHit = R.Hit;
			CamHit.Distance = FVector::Dist(FVector(Origin), R.ImpactCm);
			CamHit.TraceStart = Origin;
			// Is it worth the full cam (AOverwatchBulletCam::Gate)? A vital or immediate kill, a long one, or the last body up.
			bool bLastStanding = true;
			for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It) { if (*It != Opp && !It->IsDead()) { bLastStanding = false; break; } }
			const bool bVitalKill = Wound.bVital || (bWp && Wp.bImmediate);
			const bool bKilling = !Opp->IsDead() && Opp->GetHealth() <= Wound.Damage;
			const bool bOwCam = AOverwatchBulletCam::Enabled() && bKilling;
			bool bGatedKill = false;
			if (bOwCam && !AOverwatchBulletCam::Gate(GetWorld(), bVitalKill, R.RangeM, bLastStanding))
			{
				// a routine kill: applied now, no cam (not ROLL's either), the game keeps moving. It was judged a kill on ROLL's
				// wound damage, so that is the damage it applies, here and on the client's copy (Rep.OppDamage).
				Opp->TakeHit(R.Hit, R.ImpactDir, Caliber, Wound.Damage);
				bGatedKill = true;
			}
			else if (bOwCam)
			{
				// a killing round: OVERWATCH's bullet-cam plays it on every machine and this server applies the hit at the impact beat
				AOverwatchBulletCam::QueueHit(Opp, R.Hit, R.ImpactDir, Caliber, Wound.Damage);
				Rep.bCam = true;
				Rep.CamOpp = Opp;
				Rep.Dir = R.ImpactDir;
				// the cam crawls the same track the trauma note and the drawn channel describe (OverwatchWound), ROLL's where there is none
				Rep.WoundCm = bWp ? Wp.TrackCm : Wound.Length;
				Rep.bExited = bWp ? Wp.bExit : Wound.bExited;
				for (int32 P : Wound.Pieces) { Rep.HitPieces.AddUnique(P); }
			}
			else if (ARollKillCam* KillCam = ARollKillCam::Get(World, true))
			{
				KillCam->OfferShot(this, Opp, CamHit, Origin, MuzzleWorld, R.ImpactDir, Caliber, TEXT("Mk 22 .338 NM"), Wound, Anat.Num(), false);
			}
			else { Opp->TakeHit(R.Hit, R.ImpactDir, Caliber); }
			// the client's copy of this body takes the same round (bodies build locally on every machine)
			Rep.OppId = Opp->RangeId;
			Rep.OppBone = R.Hit.BoneName;
			Rep.OppCaliber = Caliber;
			Rep.OppDamage = (Rep.bCam || bGatedKill) ? Wound.Damage : -1.f;   // the cam's kill applies ROLL's wound damage; otherwise the region's
			Rep.Dir = R.ImpactDir;
			const FString Bone = R.Hit.BoneName.ToString().ToLower();
			const bool bHead = Bone.Contains(TEXT("head")) || Bone.Contains(TEXT("neck"));
			Rep.bTarget = true;
			Rep.HitKind = uint8(bHead ? EOverwatchHitKind::Headshot : EOverwatchHitKind::Body);
			// The call names the first structure the round itself struck in OverwatchWound's profile, the same model as the trauma
			// note, so the log, the feed and the note agree. ROLL's primitive anatomy only where there is no profile.
			FString FirstHit;
			if (bWp) { for (const OverwatchWound::FEvent& E : Wp.Events) { if (!E.bFragments) { FirstHit = FString::Printf(TEXT("%s — %s"), *E.Label, *E.Injury); break; } } }
			if (FirstHit.IsEmpty() && Wound.Lines.Num() > 0) { FirstHit = Wound.Lines[0]; }
			Rep.Label = bHead ? TEXT("HEADSHOT") : (FirstHit.IsEmpty() ? FString(TEXT("HIT")) : FirstHit.ToUpper());
			const int32 RangeBonus = FMath::RoundToInt(Rep.RangeM / 10.f);
			Rep.Score = (bHead ? 300 : 100) + RangeBonus * (bHead ? 2 : 1);
		}
		else if (AOverwatchTarget* T = Cast<AOverwatchTarget>(R.Hit.GetActor()))
		{
			FString Label;
			const EOverwatchHitKind K = T->TakeHit(R.Hit, R.ImpactDir, R.ImpactSpeed, Label);
			Rep.bTarget = true;
			Rep.HitKind = uint8(K);
			Rep.Label = Label;
			const int32 RangeBonus = FMath::RoundToInt(Rep.RangeM / 10.f);
			switch (K)
			{
			case EOverwatchHitKind::Steel: Rep.Score = 50 + RangeBonus; break;
			case EOverwatchHitKind::Bottle: Rep.Score = 100 + RangeBonus; break;
			case EOverwatchHitKind::Boom: Rep.Score = 250 + RangeBonus; break;
			case EOverwatchHitKind::Critter: Rep.Score = 150 + RangeBonus * 2; break;
			case EOverwatchHitKind::Body: Rep.Score = 100 + RangeBonus; break;
			case EOverwatchHitKind::Headshot: Rep.Score = 300 + RangeBonus * 2; break;
			default: Rep.Score = 0; break;
			}
		}
		// Anything landing near a rabbit sends it running.
		for (TActorIterator<AOverwatchTarget> It(World); It; ++It) { if (It->GetKind() == EOverwatchTargetKind::Rabbit && FVector::Dist(It->GetActorLocation(), R.ImpactCm) < 3000.f) { It->Spook(R.ImpactCm); } }
		// A near miss gets the spotter's call: how far off, and the correction in mils. Dirt, not a hit - no marker, no points.
		if (!Rep.bTarget)
		{
			FVector Near = FVector::ZeroVector; float Best = 600.f; bool bFound = false;
			for (TActorIterator<ARollOpp> It(World); It; ++It) { const FVector C = It->GetActorLocation() + FVector(0.f, 0.f, 100.f); const float D = FVector::Dist(C, R.ImpactCm); if (D < Best) { Best = D; Near = C; bFound = true; } }
			for (TActorIterator<AOverwatchTarget> It(World); It; ++It) { const FVector C = It->GetActorLocation() + FVector(0.f, 0.f, 110.f); const float D = FVector::Dist(C, R.ImpactCm); if (D < Best) { Best = D; Near = C; bFound = true; } }
			if (bFound)
			{
				const FVector ToNear = Near - FVector(Origin);
				const FVector Fwd = ToNear.GetSafeNormal();
				const FVector RightV = FVector::CrossProduct(FVector::UpVector, Fwd).GetSafeNormal();
				const FVector UpV = FVector::CrossProduct(Fwd, RightV).GetSafeNormal();
				const FVector Miss = R.ImpactCm - Near;
				const float DzCm = FVector::DotProduct(Miss, UpV), DyCm = FVector::DotProduct(Miss, RightV);
				const float RangeCm = FMath::Max(ToNear.Size(), 100.f);
				const float UpMil = -DzCm / RangeCm * 1000.f, RightMil = -DyCm / RangeCm * 1000.f;
				FString Call;
				if (FMath::Abs(DzCm) >= 15.f) { Call += FString::Printf(TEXT("%s %.1f m"), DzCm < 0.f ? TEXT("LOW") : TEXT("HIGH"), FMath::Abs(DzCm) * 0.01f); }
				if (FMath::Abs(DyCm) >= 15.f) { Call += FString::Printf(TEXT("%s%s %.1f m"), Call.IsEmpty() ? TEXT("") : TEXT("  "), DyCm < 0.f ? TEXT("LEFT") : TEXT("RIGHT"), FMath::Abs(DyCm) * 0.01f); }
				if (Call.IsEmpty()) { Call = TEXT("CLOSE"); }
				// The correction is the spotter's job (fun-factor audit, 2026-12-18): the mils show only with ow.Debug on.
				static IConsoleVariable* Dbg = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.Debug"));
				if (Dbg && Dbg->GetInt() != 0) { Call += FString::Printf(TEXT("   dial E %+.1f  W %+.1f"), UpMil, RightMil); }
				Rep.Label = Call;
				Rep.HitKind = uint8(EOverwatchHitKind::Dirt);
			}
		}
	}

	// Who heard it (controls audit CTL-1, fun-factor FUN-2: the suppressor and "a miss gives you away" did nothing). The crack
	// near the impact moves everyone there; the report from the hide carries by the loadout's loudness and falls off with range.
	{
		AOverwatchGameState* Gs = World->GetGameState<AOverwatchGameState>();
		Rep.SpookSeed = 7919 * ((Gs ? Gs->RoundsFired : 0) + 1);
		FRandomStream Hear(Rep.SpookSeed);
		const float Crack = CvCrackRadius.GetValueOnGameThread() * 100.f;
		const float Reach = CvReportReach.GetValueOnGameThread() * 100.f;
		const ARollOpp* Struck = R.bHit ? Cast<ARollOpp>(R.Hit.GetActor()) : nullptr;
		for (TActorIterator<ARollOpp> It(World); It; ++It)
		{
			if (It->RangeId < 0 || It->IsDead() || *It == Struck) { continue; }
			const FVector At = It->GetActorLocation();
			bool bHeard = R.bHit && Crack > 0.f && FVector::Dist(At, R.ImpactCm) < Crack;
			if (!bHeard && Reach > 0.f)
			{
				const float P = Kit.Loudness * FMath::Clamp(1.f - FVector::Dist2D(At, FVector(Origin)) / Reach, 0.f, 1.f);
				bHeard = Hear.FRand() < P;
			}
			if (bHeard) { Rep.Spooked.Add(It->RangeId); }
		}
	}

	if (AOverwatchGameState* GS = World->GetGameState<AOverwatchGameState>())
	{
		GS->RoundsFired++;
		GS->LastTof = Rep.TimeOfFlight;
		GS->LastRangeM = Rep.RangeM;
		GS->Score += Rep.Score;
		{
			const AOverwatchTarget* CourseT = R.bHit ? Cast<AOverwatchTarget>(R.Hit.GetActor()) : nullptr;
			const bool bMover = CourseT && CourseT->GetKind() == EOverwatchTargetKind::Mover && Rep.HitKind == uint8(EOverwatchHitKind::Steel);
			// ow.AutoTest's validation rounds stay out of a running course; the AI rifle's count (a solo spotter has no other shooter).
			if (CvAutoTest.GetValueOnGameThread() == 0) GS->CourseShot(Rep.Plate >= 0 ? 1 : bMover ? 2 : 0, Rep.Plate >= 0 ? Range->Plates()[Rep.Plate].RangeM : 0);
		}
		GS->ForceNetUpdate();   // the client's score lagged the host's by seconds (two-seat run, 2026-12-18)
		if (Rep.Plate >= 0)
		{
			GS->PlateHits++;
			GS->LastCall = FString::Printf(TEXT("%d m plate: HIT %.0f cm %s, %.0f cm %s, tof %.2f s, %.0f m/s"), Range->Plates()[Rep.Plate].RangeM,
				FMath::Abs(Rep.OffY), Rep.OffY >= 0.f ? TEXT("right") : TEXT("left"), FMath::Abs(Rep.OffZ), Rep.OffZ >= 0.f ? TEXT("high") : TEXT("low"), Rep.TimeOfFlight, Rep.ImpactSpeed);
		}
		else if (Rep.bTarget)
		{
			GS->LastCall = FString::Printf(TEXT("%s at %.0f m, tof %.2f s, +%d"), *Rep.Label, Rep.RangeM, Rep.TimeOfFlight, Rep.Score);
		}
		else if (R.bHit)
		{
			GS->LastCall = FString::Printf(TEXT("splash at %.0f m (%s), tof %.2f s"), Rep.RangeM, *GetNameSafe(R.Hit.GetComponent()), Rep.TimeOfFlight);
		}
		else
		{
			GS->LastCall = FString::Printf(TEXT("no impact, %.0f m, tof %.2f s"), Rep.RangeM, Rep.TimeOfFlight);
		}
		UE_LOG(LogTheRange, Display, TEXT("OW shot %d: %s  [E %+.1f W %+.1f]"), GS->RoundsFired, *GS->LastCall, ElevMils, WindMils);
		// Grade the spotter's wind call against the hold this round needed. It goes on both seats' glass when the round
		// lands, never before: the call line shows from SpotterCallAt, set a flight time ahead.
		if (R.RangeM > 50.f)
		{
			for (TActorIterator<AOverwatchSpotterPawn> Sp(World); Sp; ++Sp)
			{
				if (!Sp->bWindCalled) { continue; }
				const FVector O(Origin), D(Dir);
				const double Needed = OverwatchWindCall::NeededHoldMils(O.X, O.Y, D.X, D.Y, R.ImpactCm.X, R.ImpactCm.Y);
				char Text[128];
				OverwatchWindCall::GradeText(OverwatchWindCall::Grade(Sp->WindCallMils, Needed), Text, sizeof(Text));
				// Post it once the round is down and no cam is playing over the glass, so its eight seconds are readable.
				const FString Line(Text);
				UE_LOG(LogTheRange, Display, TEXT("OW wind call: %s"), *Line);
				TWeakObjectPtr<AOverwatchSniperPawn> Self(this);
				World->GetTimerManager().SetTimer(WindGradeTimer, FTimerDelegate::CreateLambda([Self, Line]()
				{
					AOverwatchSniperPawn* Me = Self.Get();
					UWorld* W = Me ? Me->GetWorld() : nullptr;
					if (!W || ARollKillCam::IsRunning(W) || AOverwatchBulletCam::IsRunning(W)) { return; }
					if (AOverwatchGameState* State = W->GetGameState<AOverwatchGameState>())
					{
						State->SpotterCall = Line;
						State->SpotterCallAt = State->GetServerWorldTimeSeconds();
						State->ForceNetUpdate();
					}
					W->GetTimerManager().ClearTimer(Me->WindGradeTimer);
				}), 0.25f, true, FMath::Max(Rep.TimeOfFlight, 0.05f) + (Rep.bCam ? 0.75f : 0.f));   // a cam starts at the landing: let it
				break;
			}
		}
	}

	OverwatchShotLog::Record(World, Rep, FVector(Origin), FVector(Dir), ZeroMils, ElevMils, WindMils, LasedM);   // the logbook (after-action page, Saved/Overwatch CSV)
	MulticastShot(Rep);
}

void AOverwatchSniperPawn::ServerDope_Implementation(float Elev, float Wind, float Lased)
{
	ElevMils = FMath::Clamp(Elev, -5.f, 30.f); WindMils = FMath::Clamp(Wind, -10.f, 10.f); LasedM = FMath::Clamp(Lased, 0.f, 10000.f);
}

void AOverwatchPawn::ServerSkipCam_Implementation()
{
	// Every machine runs its own cam on its own copy of the body, and the host may have none (loadout open, body gone) while
	// a client still does: send the skip regardless, it does nothing where no cam is running.
	MulticastSkipCam();
}

void AOverwatchPawn::MulticastSkipCam_Implementation()
{
	AOverwatchBulletCam::Skip(GetWorld());
}

void AOverwatchSniperPawn::MulticastShot_Implementation(const FOverwatchShotReport& Report)
{
	OverwatchShotLog::ClientPage(GetWorld(), Report.LogPage);
	PlayShot(Report);
}

void AOverwatchSniperPawn::PlayShot(const FOverwatchShotReport& Report)
{
	UWorld* World = GetWorld();
	// A client's own copy of the body the server hit takes the same round: the wound marks and the hit, or, for a killing
	// round, the hit queued for the cam's impact beat like the server's.
	ARollOpp* LocalOpp = nullptr;
	if (!HasAuthority() && Report.OppId >= 0)
	{
		LocalOpp = ARollOpp::FindRangeOpp(World, Report.OppId);
		if (LocalOpp && !LocalOpp->IsDead())
		{
			FHitResult H(LocalOpp, LocalOpp->GetMesh(), Report.Impact, Report.Normal);
			H.ImpactPoint = Report.Impact;
			H.BoneName = Report.OppBone;
			H.TraceStart = Report.Origin;
			H.Distance = FVector::Dist(FVector(Report.Origin), FVector(Report.Impact));
			H.bBlockingHit = true;
			const FVector Dir = FVector(Report.Dir);
			if (UOverwatchAnatomyComponent* A = UOverwatchAnatomyComponent::Ensure(LocalOpp, LocalOpp->GetMesh()))
			{
				float BodyCm = 30.f;
				FHitResult Back;
				const FCollisionQueryParams Bq(SCENE_QUERY_STAT(OwWoundHullClient), false);
				if (LocalOpp->GetMesh()->LineTraceComponent(Back, H.ImpactPoint + Dir * 120.f, H.ImpactPoint + Dir * 2.f, Bq)) { BodyCm = FVector::Dist(H.ImpactPoint, Back.ImpactPoint); }
				OverwatchWound::FProfile Wp;
				if (OverwatchWound::Evaluate(A, H.ImpactPoint, Dir, BodyCm, OverwatchWound::RoundFor(Report.ImpactSpeed, int32(Kit.Bullet)), Wp))
				{
					OverwatchWound::Remember(LocalOpp, Wp);
					AOverwatchWoundFx::Spawn(LocalOpp, Wp);
					UOverwatchHdOppComponent::MarkWound(LocalOpp, H, Dir, Wp.bExit, Wp.TrackCm, Wp.YawOnsetCm >= 0.f, 8.6f);
				}
			}
			if (Report.bCam) { AOverwatchBulletCam::QueueHit(LocalOpp, H, Dir, Report.OppCaliber, Report.OppDamage); }
			else { LocalOpp->TakeHit(H, Dir, Report.OppCaliber, Report.OppDamage); }
		}
	}
	// Bodies that heard it move, the same way on every machine.
	for (int32 I = 0; I < Report.Spooked.Num(); ++I)
	{
		if (ARollOpp* O = ARollOpp::FindRangeOpp(World, Report.Spooked[I])) { O->Spook(FVector(Report.Impact), Report.SpookSeed + Report.Spooked[I] * 31); }
	}

	// A killing round on a body: the bullet-cam, on every machine, back to whoever this machine plays as.
	if (Report.bCam)
	{
		FOverwatchBulletShot B;
		for (const FVector_NetQuantize& P : Report.Path) { B.Path.Add(P); }
		B.Impact = Report.Impact;
		B.Dir = Report.Dir;
		B.Opp = HasAuthority() ? Cast<ARollOpp>(Report.CamOpp.Get()) : LocalOpp;
		B.HitPieces = Report.HitPieces;
		B.WoundCm = Report.WoundCm;
		B.bExited = Report.bExited;
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		// no body on this machine (the client before bodies replicated, or one already gone): no cam, the hit still lands
		const bool bStarted = B.Opp.Get() && !SOverwatchLoadout::IsOpen() && AOverwatchBulletCam::Start(GetWorld(), B, PC ? PC->GetPawn() : nullptr);
		if (!bStarted && B.Opp.Get()) { AOverwatchBulletCam::FlushQueued(B.Opp.Get()); }
	}
	// The blast at the brake, on every client, from this pawn's own rig so the partner sees it where the barrel is.
	if (AOverwatchFx* Fx = AOverwatchFx::Get(GetWorld()))
	{
		const FTransform H = (Rig ? Rig : Head)->GetComponentTransform();
		Fx->MuzzleBlast(H.TransformPosition(MuzzleLocal), H.GetUnitAxis(EAxis::X), H.GetUnitAxis(EAxis::Y));
	}
	// The report: the AK clip pitched down is the nearest thing on disk to a braked .338 at the shooter's ear.
	if (Sfx) { Sfx->Play(TEXT("ak"), CvShotVol.GetValueOnGameThread() * FMath::Lerp(0.3f, 1.f, FMath::Clamp(Kit.Loudness, 0.f, 1.f)), 0.03f, nullptr, 0.66f); }

#if ENABLE_DRAW_DEBUG
	if (CvTrace.GetValueOnGameThread() != 0)
	{
		// From the fourth sample on (about 2 m out): the first segment seen end-on from the eye is a thick orange quad in your face.
		for (int32 I = 4; I < Report.Path.Num(); ++I) { DrawDebugLine(GetWorld(), Report.Path[I - 1], Report.Path[I], FColor::Orange, false, 4.f, 0, 0.f); }
	}
#endif

	// The round is still in the air: the splash lands when it does.
	FTimerHandle& H = Landings.AddDefaulted_GetRef();
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateUObject(this, &AOverwatchSniperPawn::OnRoundLanded, Report), FMath::Max(Report.TimeOfFlight, 0.01f), false);
}

void AOverwatchSniperPawn::OnRoundLanded(FOverwatchShotReport Report)
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	FVector RoundDir = FVector::ForwardVector;
	if (Report.Path.Num() >= 2) { RoundDir = (FVector(Report.Path.Last()) - FVector(Report.Path[Report.Path.Num() - 2])).GetSafeNormal(); }
	if (!Report.bTarget) { if (AOverwatchFx* Fx = AOverwatchFx::Get(World)) { Fx->Impact(Report.Impact, Report.Normal, RoundDir, Report.Plate >= 0, Kit.Bullet == OverwatchLoadout::EBullet::Incendiary); } }

	const EOverwatchHitKind K = EOverwatchHitKind(Report.HitKind);
	const float Now = World->GetTimeSeconds();
	// the post-shot card: what the round did, where the score lives now that it is off the glass
	LastCard.LandedAt = Now;
	LastCard.RangeM = FVector::Dist(FVector(Report.Origin), FVector(Report.Impact)) * 0.01f;   // line of sight, the range the dope card's rows and the rangefinders use (DV-1)
	LastCard.TofS = Report.TimeOfFlight;
	LastCard.ImpactMs = Report.ImpactSpeed;
	LastCard.Label = Report.Label;
	LastCard.Score = (K == EOverwatchHitKind::None || K == EOverwatchHitKind::Dirt) ? 0 : Report.Score;
	LastCard.Kind = Report.HitKind;
	// what happened out there reaches the hide at the speed of sound, along the slant from the impact to the hide (CLK-2)
	const float SoundDelay = FVector::Dist(FVector(Report.Origin), FVector(Report.Impact)) * 0.01f / OverwatchBallistics::SpeedOfSound();

	// The spotter's call on a near miss: a grey pop at the splash, nothing else.
	if (K == EOverwatchHitKind::Dirt && !Report.Label.IsEmpty())
	{
		FPop P; P.Text = Report.Label; P.Score = 0; P.At = Report.Impact; P.Born = Now; P.Kind = Report.HitKind;
		Pops.Add(P);
	}
	// Feedback. The marker is the Battlefield X at the reticle; the pop is the Call of Duty score at the target; the line is the feed.
	if (K != EOverwatchHitKind::None && K != EOverwatchHitKind::Dirt)
	{
		MarkerUntil = Now + 0.4f;
		MarkerKind = Report.HitKind;
		FPop P; P.Text = Report.Label; P.Score = Report.Score; P.At = Report.Impact; P.Born = Now; P.Kind = Report.HitKind;
		Pops.Add(P);
		const FString Who = GetPlayerState() ? GetPlayerState()->GetPlayerName() : FString(TEXT("RIFLE"));
		Feed.Add(FString::Printf(TEXT("%s  [.338 NM]  %s  %.0f m"), *Who, *Report.Label, Report.RangeM));
		FeedBorn.Add(Now);
		if (Feed.Num() > 5) { Feed.RemoveAt(0); FeedBorn.RemoveAt(0); }
	}
	if (Sfx)
	{
		switch (K)
		{
		case EOverwatchHitKind::Steel:    Sfx->Play(TEXT("ring"), 0.55f, 0.05f, nullptr, 2.4f, SoundDelay); break;                  // the steel, back on the air
		case EOverwatchHitKind::Headshot: Sfx->Play(TEXT("ring"), 0.6f, 0.f, nullptr, 3.4f); Sfx->Play(TEXT("click"), 0.5f, 0.f, nullptr, 1.6f); break;   // Hell Let Loose: the ping, at once
		case EOverwatchHitKind::Boom:     Sfx->Play(TEXT("ak"), 1.f, 0.05f, nullptr, 0.22f, SoundDelay); Sfx->Play(TEXT("ak"), 0.7f, 0.05f, nullptr, 0.16f, SoundDelay + 0.08f); break;
		case EOverwatchHitKind::Bottle:
		case EOverwatchHitKind::Critter:
		case EOverwatchHitKind::Body:     Sfx->Play(TEXT("click"), 0.45f, 0.1f, nullptr, 1.3f); break;                              // the marker's tick
		default:                          if (Report.RangeM > 50.f) { Sfx->Play(TEXT("ak"), 0.3f, 0.08f, nullptr, 0.3f, SoundDelay); } break;   // the far thump of dirt
		}
	}
}

// ----------------------------------------------------------------------------------------------------------------- spotter

void AOverwatchSpotterPawn::ServerCall_Implementation(const FString& Call, FVector_NetQuantize Mark)
{
	RangeCall = Call;
	PostCall();
	AOverwatchSniperPawn::AiRifleTake(GetWorld(), Mark);
}

void AOverwatchSpotterPawn::ServerWindCall_Implementation(float Mils)
{
	WindCallMils = float(OverwatchWindCall::Nudge(FMath::Clamp(Mils, -10.f, 10.f), 0));
	bWindCalled = true;
	PostCall();
}

void AOverwatchSpotterPawn::PostCall()
{
	AOverwatchGameState* GS = GetWorld()->GetGameState<AOverwatchGameState>();
	if (!GS) { return; }
	FString Line = RangeCall;
	if (bWindCalled)
	{
		char Hold[16];
		OverwatchWindCall::HoldText(WindCallMils, Hold, sizeof(Hold));
		Line += FString::Printf(TEXT("%sWIND %s"), Line.IsEmpty() ? TEXT("") : TEXT("   "), *FString(Hold));
	}
	GS->SpotterCall = Line;
	GS->SpotterCallAt = GS->GetServerWorldTimeSeconds();
	GS->ForceNetUpdate();
}

void AOverwatchSniperPawn::AiRifleTake(UWorld* World, const FVector& Mark)
{
	if (!World || World->GetNetMode() == NM_Client || CvAiRifle.GetValueOnGameThread() == 0) { return; }
	AOverwatchSniperPawn* Ai = nullptr;
	for (TActorIterator<AOverwatchSniperPawn> It(World); It; ++It)
	{
		if (Cast<APlayerController>(It->GetController())) { return; }   // a player has the rifle
		if (It->bAiRifle) { Ai = *It; }
	}
	if (!Ai)
	{
		AOverwatchRange* Range = nullptr;
		for (TActorIterator<AOverwatchRange> It(World); It; ++It) { Range = *It; break; }
		if (!Range) { return; }
		FActorSpawnParameters Sp;
		Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Ai = World->SpawnActor<AOverwatchSniperPawn>(AOverwatchSniperPawn::StaticClass(), FTransform(FRotator::ZeroRotator, Range->SeatLocation(EOverwatchRole::Sniper)), Sp);
		if (!Ai) { return; }
		Ai->bAiRifle = true;
		UE_LOG(LogTheRange, Display, TEXT("OW solo spotter: a shooter takes the rifle (ow.AiRifle). Lase the hold: it dials the range you lase and holds nothing for wind."));
	}
	Ai->AiMark = Mark;
	Ai->AiShotAt = World->GetTimeSeconds() + FMath::FRandRange(2.5f, 4.f);   // the shooter settles on the call
}

AOverwatchSpotterPawn::AOverwatchSpotterPawn()
{
	SeatRole = EOverwatchRole::Spotter;
}

void AOverwatchSpotterPawn::SetupSeat()
{
	// Spotting scope on a low tripod, angled eyepiece: the tube sits ahead of the eye and points where the look points.
	if (UStaticMeshComponent* Tube = MakeBox(TEXT("Tube"), Head, FVector(24.f, 0.f, -4.f), FVector(34.f, 8.f, 8.f), GlassColor)) { Tube->SetOwnerNoSee(true); }
	if (UStaticMeshComponent* Bell = MakeBox(TEXT("Bell"), Head, FVector(43.f, 0.f, -4.f), FVector(6.f, 9.5f, 9.5f), GlassColor)) { Bell->SetOwnerNoSee(true); }
	MakeBox(TEXT("Tripod"), Seat, FVector(24.f, 0.f, 24.f), FVector(4.f, 26.f, 48.f), GunColor);
	MakeBox(TEXT("Lrf"), Seat, FVector(12.f, 22.f, 8.f), FVector(10.f, 6.f, 7.f), GunColor);
}

FString AOverwatchSpotterPawn::DeviceText() const
{
	const float Now = GetWorld()->GetTimeSeconds();
	// Loadout: the rangefinder model decides whether the angle shows; a wind meter reads the hide's wind (only the hide's).
	const OverwatchLoadout::FStats& Kit = OverwatchLoadout::CurrentStats();
	FString Wind;
	if (Kit.bWindMeter)
	{
		float Speed = 0.f, Dir = 0.f;
		OverwatchBallistics::ZoneWind(0.f, Speed, Dir);   // the hide's zone only: downrange is still a read
		Wind = FString::Printf(TEXT("   WIND %.1f m/s to %03.0f"), Speed, FRotator::ClampAxis(Dir));
	}
	// The spotter's own wind call: what is set, and the keys that set it.
	char Hold[16];
	OverwatchWindCall::HoldText(WindCallMils, Hold, sizeof(Hold));
	const FString WindCallLine = FString::Printf(TEXT("\nWIND CALL %s%s   LEFT/RIGHT: call (SHIFT x10)"), *FString(Hold), bWindCalled ? TEXT("") : TEXT(" (not sent)"));
	if (Now < LaseShownUntil)
	{
		return Kit.LrfLevel >= 2
			? FString::Printf(TEXT("LRF %4.0f m   %+.1f deg   %4.1fx%s"), LasedM, LasedAngleDeg, Mag, *Wind) + WindCallLine
			: FString::Printf(TEXT("LRF %4.0f m   %4.1fx%s"), LasedM, Mag, *Wind) + WindCallLine;
	}
	return FString::Printf(TEXT("LRF  ---- m   %4.1fx%s"), Mag, *Wind) + WindCallLine;
}

void AOverwatchSpotterPawn::TickSeat(float Dt, APlayerController* PC)
{
	if (Camera) { Camera->SetRelativeRotation(FRotator(Sway.Y * MilToDeg * 0.5f, Sway.X * MilToDeg * 0.5f, 0.f)); }
	if (!IsLocallyControlled() || !PC) { return; }
	const bool bLase = PC->IsInputKeyDown(EKeys::LeftMouseButton);
	if (ARollKillCam::IsRunning(GetWorld()) || AOverwatchBulletCam::IsRunning(GetWorld())) { bPrevLase = bLase; return; }
	// The wind call: a click left or right changes the hold and sends it to the rifle's glass.
	{
		const int32 Clicks = (PC->WasInputKeyJustPressed(EKeys::Right) ? 1 : 0) - (PC->WasInputKeyJustPressed(EKeys::Left) ? 1 : 0);
		if (Clicks != 0)
		{
			WindCallMils = float(OverwatchWindCall::Nudge(WindCallMils, Clicks * (PC->IsInputKeyDown(EKeys::LeftShift) ? 10 : 1)));
			bWindCalled = true;
			ServerWindCall(WindCallMils);
		}
	}
	if (bLase && !bPrevLase)
	{
		const FVector From = EyeLocation();
		const FVector Dir = Camera ? Camera->GetForwardVector() : GetActorForwardVector();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(OverwatchLrf), true);
		for (TActorIterator<AOverwatchPawn> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }
		FHitResult Hit;
		if (GetWorld()->LineTraceSingleByChannel(Hit, From, From + Dir * 500000.f, ECC_Visibility, Params) && Hit.bBlockingHit)
		{
			const float Dist = Hit.Distance;
			LasedM = Dist * 0.01f;
			LasedAngleDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((Hit.ImpactPoint.Z - From.Z) / FMath::Max(Dist, 1.f), -1.f, 1.f)));
			LaseShownUntil = GetWorld()->GetTimeSeconds() + 5.f;
			// The call goes to the rifle's glass: range, angle, and what it was on.
			FString What = TEXT("ground");
			if (Cast<ARollOpp>(Hit.GetActor())) { What = TEXT("body"); }
			else if (AOverwatchTarget* T = Cast<AOverwatchTarget>(Hit.GetActor()))
			{
				switch (T->GetKind()) { case EOverwatchTargetKind::Gong: What = TEXT("gong"); break; case EOverwatchTargetKind::Mover: What = TEXT("mover"); break; case EOverwatchTargetKind::Bottle: What = TEXT("bottle"); break; case EOverwatchTargetKind::Jug: What = TEXT("jug"); break; case EOverwatchTargetKind::Rabbit: What = TEXT("rabbit"); break; default: What = TEXT("target"); break; }
			}
			else if (Hit.GetComponent() && Hit.GetComponent()->GetName().StartsWith(TEXT("Plate"))) { What = TEXT("plate"); }
			ServerCall(FString::Printf(TEXT("%s, %.0f m, %+.0f deg"), *What, LasedM, LasedAngleDeg), Hit.ImpactPoint);
		}
		else
		{
			LasedM = 0.f; LaseShownUntil = 0.f;
		}
	}
	bPrevLase = bLase;
}


// -------------------------------------------------------------------------------------------------------------------- kill-cam glass

void AOverwatchPawn::TickKillCamXray()
{
	// ROLL's kill-cam glasses the body with /Game/KotH/M_KotH_Xray; in the valley's daylight that rendered solid black over the
	// anatomy (Knox's playtest, 2026-11-22). While the cam runs, any slot still wearing that glass takes OVERWATCH's instead.
	// SetXray(false) restores the saved skin afterwards, so nothing here needs undoing.
	UMaterialInterface* Glass = OwXrayGlass();
	if (!Glass) { return; }
	for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It)
	{
		USkeletalMeshComponent* M = It->GetMesh();
		if (!M) { continue; }
		for (int32 Slot = 0; Slot < M->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Cur = M->GetMaterial(Slot);
			UMaterialInstance* Mi = Cast<UMaterialInstance>(Cur);
			if (!Mi || !Mi->Parent || !Mi->Parent->GetName().Contains(TEXT("KotH_Xray"))) { continue; }
			UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Glass, *It);
			D->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.42f, 0.66f, 1.f));
			M->SetMaterial(Slot, D);
		}
	}
}

void AOverwatchPawn::TickRepaintOpps()
{
	// ROLL paints its opps (body and every worn box) through the KotH toon master, tuned for ROLL's night look; under the
	// valley's sun it renders solid black with stepped yellow bands (Knox's playtest). Each opp, once, on every machine: the
	// same colours in plain lit paint. The kill-cam saves and restores whatever the opp wears, so this survives it.
	UMaterialInterface* Master = OverwatchPaintMaster();
	if (!Master) { return; }
	for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It)
	{
		if (Repainted.Contains(*It) || UOverwatchHdOppComponent::IsHd(*It)) { continue; }   // HD opps (OverwatchHdOpp) keep their MetaHuman materials
		Repainted.Add(*It);
		TArray<UMeshComponent*> Meshes;
		It->GetComponents<UMeshComponent>(Meshes);
		for (UMeshComponent* C : Meshes)
		{
			for (int32 Slot = 0; Slot < C->GetNumMaterials(); ++Slot)
			{
				UMaterialInterface* Cur = C->GetMaterial(Slot);
				if (!Cur) { continue; }
				const FString Base = Cast<UMaterialInstance>(Cur) && Cast<UMaterialInstance>(Cur)->Parent ? Cast<UMaterialInstance>(Cur)->Parent->GetName() : Cur->GetName();
				if (Base.Contains(TEXT("Xray")) || Base.Contains(TEXT("Splat")) || Base.Contains(TEXT("Pool")) || Base.Contains(TEXT("Streak"))) { continue; }   // gore and the cam's own paint stay; the body's toon wound skin (M_RollWoundFlat) goes too: it was the black
				FLinearColor Col(0.3f, 0.3f, 0.3f);
				if (!Cur->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Color")), Col)) { Cur->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("BaseColor")), Col); }
				UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Master, *It);
				D->SetVectorParameterValue(TEXT("Color"), Col);
				D->SetScalarParameterValue(TEXT("Rough"), 0.85f);
				D->SetScalarParameterValue(TEXT("Metal"), 0.f);
				C->SetMaterial(Slot, D);
			}
		}
	}
}

// the editor bake (TheRangeBake.cpp) reaches the builder here
UMaterialInterface* TheRangeBake_OwXrayGlass() { return OwXrayGlass(); }
