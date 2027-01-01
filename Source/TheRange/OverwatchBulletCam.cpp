#include "OverwatchBulletCam.h"

#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "OverwatchLoadoutStudio.h"
#include "OverwatchAnatomy.h"
#include "RollCam.h"
#include "RollOpp.h"
#include "TheRange.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

namespace
{
	TAutoConsoleVariable<int32> CvBulletCam(TEXT("ow.BulletCam"), 1, TEXT("1 = a killing shot on a body plays OVERWATCH's bullet-cam (chase the round in, x-ray at 5 m, through the body, the fall) instead of ROLL's kill-cam."));
	TAutoConsoleVariable<float> CvBulletCamSlow(TEXT("ow.BulletCamSlow"), 1.f, TEXT("Bullet-cam: scales every beat's length (2 = twice as slow)."));
	TAutoConsoleVariable<int32> CvBulletCamShots(TEXT("ow.BulletCamShots"), 0, TEXT("Showcase frames: 1 = save the beats (flight end, wound, exit, fall) to Saved/Screenshots/Showcase/bc_*.png."));
	TSet<FString> GSnapped;
	void Snap(const TCHAR* Tag)
	{
		if (CvBulletCamShots.GetValueOnGameThread() == 0 || GSnapped.Contains(Tag)) { return; }
		GSnapped.Add(Tag);
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/Showcase/bc_%s.png"), Tag), false, false);
		UE_LOG(LogTheRange, Display, TEXT("OW bullet-cam frame: %s"), Tag);
	}
	TAutoConsoleVariable<float> CvBulletCamXrayM(TEXT("ow.BulletCamXrayM"), 5.f, TEXT("Bullet-cam: the body goes x-ray when the round is this many metres out."));

	TWeakObjectPtr<AOverwatchBulletCam> GActive;

	TAutoConsoleVariable<int32> CvBulletCamGate(TEXT("ow.BulletCamGate"), 1, TEXT("Bullet-cam: 1 = only kills worth watching (vital or immediate, past ow.BulletCamMinRange, or the last body standing) and not twice inside ow.BulletCamCool; 0 = every killing body shot."));
	TAutoConsoleVariable<float> CvBulletCamMinRange(TEXT("ow.BulletCamMinRange"), 1000.f, TEXT("Bullet-cam gate: any kill at or past this horizontal range (m) earns the cam."));
	TAutoConsoleVariable<float> CvBulletCamCool(TEXT("ow.BulletCamCool"), 20.f, TEXT("Bullet-cam gate: seconds of game time after a cam before another (the last body standing ignores it)."));
	TAutoConsoleVariable<float> CvBulletCamReturn(TEXT("ow.BulletCamReturn"), 0.4f, TEXT("Bullet-cam: seconds the view blends back to the seat at the end (and on a skip), so the graded dark cam does not snap to the sunlit valley."));
	TMap<TWeakObjectPtr<UWorld>, double> GLastCamAt;

	struct FQueued { TWeakObjectPtr<ARollOpp> Opp; FHitResult Hit; FVector Dir; int32 Caliber = 3; float Damage = -1.f; };
	TArray<FQueued> GQueued;

	/** The x-ray glass and the bright streaks: unlit translucent, a fresnel rim, colour and strength as parameters. */
	UMaterialInterface* Glass()
	{
#if WITH_EDITOR
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwBulletCamGlass"), RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->BlendMode = BLEND_Translucent;
		M->SetShadingModel(MSM_Unlit);
		M->bUsedWithSkeletalMesh = true;
		auto* Col = NewObject<UMaterialExpressionVectorParameter>(M); Col->ParameterName = TEXT("Color"); Col->DefaultValue = FLinearColor(0.42f, 0.66f, 1.f);
		auto* Glow = NewObject<UMaterialExpressionScalarParameter>(M); Glow->ParameterName = TEXT("Glow"); Glow->DefaultValue = 1.f;
		auto* Body = NewObject<UMaterialExpressionScalarParameter>(M); Body->ParameterName = TEXT("Body"); Body->DefaultValue = 0.12f;
		auto* Fres = NewObject<UMaterialExpressionFresnel>(M); Fres->Exponent = 2.5f; Fres->BaseReflectFraction = 0.04f;
		auto* Rim = NewObject<UMaterialExpressionMultiply>(M); Rim->A.Connect(0, Fres); Rim->ConstB = 2.4f;
		auto* Lum = NewObject<UMaterialExpressionAdd>(M); Lum->A.Connect(0, Rim); Lum->ConstB = 0.25f;
		auto* LumG = NewObject<UMaterialExpressionMultiply>(M); LumG->A.Connect(0, Lum); LumG->B.Connect(0, Glow);
		auto* Emis = NewObject<UMaterialExpressionMultiply>(M); Emis->A.Connect(0, Col); Emis->B.Connect(0, LumG);
		auto* Op = NewObject<UMaterialExpressionMultiply>(M); Op->A.Connect(0, Fres); Op->ConstB = 0.55f;
		auto* OpB = NewObject<UMaterialExpressionAdd>(M); OpB->A.Connect(0, Op); OpB->B.Connect(0, Body);
		for (UMaterialExpression* E : TArray<UMaterialExpression*>{ Col, Glow, Body, Fres, Rim, Lum, LumG, Emis, Op, OpB }) { M->GetExpressionCollection().AddExpression(E); }
		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->EmissiveColor.Connect(0, Emis);
		Ed->Opacity.Connect(0, OpB);
		M->PostEditChange();
		Cached.Reset(M);
		return M;
#else
		return TheRangeBakedMaterial(TEXT("OwBulletCamGlass"));   // a game build: the asset -run=OverwatchBakeMaterials saved
#endif
	}

	float Ease(float A) { A = FMath::Clamp(A, 0.f, 1.f); return A * A * (3.f - 2.f * A); }
}

UMaterialInterface* OverwatchXrayGlass() { return Glass(); }

// Time dilation lives on the replicated world settings: only the server sets it, so a client's own cam can't fight the
// host's (two-seat run, 2026-12-18: the client's cam started 0.19 s late and stepped on the host's dilation).
static void OwDilate(const UObject* Ctx, float D)
{
	UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
	if (W && W->GetNetMode() != NM_Client) { UGameplayStatics::SetGlobalTimeDilation(W, D); }
}

bool AOverwatchBulletCam::IsRunning(UWorld* World)
{
	return GActive.IsValid() && GActive->GetWorld() == World;
}

bool AOverwatchBulletCam::Enabled() { return CvBulletCam.GetValueOnGameThread() != 0; }

bool AOverwatchBulletCam::Gate(UWorld* World, bool bVital, float RangeM, bool bLastStanding)
{
	if (!World) { return false; }
	const double Now = World->GetTimeSeconds();
	if (CvBulletCamGate.GetValueOnGameThread() != 0)
	{
		const bool bWorth = bVital || bLastStanding || RangeM >= CvBulletCamMinRange.GetValueOnGameThread();
		if (!bWorth) { return false; }
		const double* Last = GLastCamAt.Find(World);
		if (!bLastStanding && Last && Now - *Last < CvBulletCamCool.GetValueOnGameThread()) { return false; }
	}
	GLastCamAt.Add(World, Now);
	return true;
}

void AOverwatchBulletCam::Skip(UWorld* World)
{
	if (IsRunning(World)) { GActive->Finish(); }
}

void AOverwatchBulletCam::QueueHit(ARollOpp* Opp, const FHitResult& Hit, const FVector& Dir, int32 Caliber, float Damage)
{
	FQueued Q; Q.Opp = Opp; Q.Hit = Hit; Q.Dir = Dir; Q.Caliber = Caliber; Q.Damage = Damage;
	GQueued.Add(Q);
}

void AOverwatchBulletCam::FlushQueued(ARollOpp* Opp)
{
	for (int32 i = GQueued.Num() - 1; i >= 0; --i)
	{
		if (GQueued[i].Opp.Get() != Opp) { continue; }
		const FQueued Q = GQueued[i];
		GQueued.RemoveAt(i);
		if (ARollOpp* O = Q.Opp.Get()) { O->TakeHit(Q.Hit, Q.Dir, Q.Caliber, Q.Damage); }
	}
}

AOverwatchBulletCam::AOverwatchBulletCam()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	bReplicates = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Cam = CreateDefaultSubobject<UCameraComponent>(TEXT("Cam"));
	Cam->SetupAttachment(Root);
	Cam->SetFieldOfView(42.f);
	Cam->bConstrainAspectRatio = false;
	// the high-speed-camera look: a crisp frozen frame, shallow focus on the round, a cool grade, grain and a heavy vignette
	FPostProcessSettings& P = Cam->PostProcessSettings;
	P.bOverride_MotionBlurAmount = true; P.MotionBlurAmount = 0.f;
	P.bOverride_VignetteIntensity = true; P.VignetteIntensity = 0.55f;
	P.bOverride_FilmGrainIntensity = true; P.FilmGrainIntensity = 0.28f;
	P.bOverride_SceneFringeIntensity = true; P.SceneFringeIntensity = 0.f;   // no colour fringing: it rimmed the x-ray glass in red and green
	P.bOverride_ColorSaturation = true; P.ColorSaturation = FVector4(0.82f, 0.86f, 0.92f, 1.f);
	P.bOverride_ColorContrast = true; P.ColorContrast = FVector4(1.12f, 1.12f, 1.12f, 1.f);
	P.bOverride_ColorGain = true; P.ColorGain = FVector4(0.96f, 1.f, 1.06f, 1.f);
	P.bOverride_BloomIntensity = true; P.BloomIntensity = 0.6f;
	P.bOverride_DepthOfFieldFstop = true; P.DepthOfFieldFstop = 4.f;
	// eye adaptation runs on world time: with the world near stopped it must adapt fast or the frame stays at the last view's exposure
	P.bOverride_AutoExposureSpeedUp = true; P.AutoExposureSpeedUp = 80.f;
	P.bOverride_AutoExposureSpeedDown = true; P.AutoExposureSpeedDown = 80.f;
	P.bOverride_DepthOfFieldSensorWidth = true; P.DepthOfFieldSensorWidth = 36.f;
	P.bOverride_DepthOfFieldFocalDistance = true; P.DepthOfFieldFocalDistance = 150.f;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeF(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeF(TEXT("/Engine/BasicShapes/Cone.Cone"));
	Cube = CubeF.Object; Cyl = CylF.Object; Sphere = SphereF.Object; Cone = ConeF.Object;
}

UStaticMeshComponent* AOverwatchBulletCam::Part(UStaticMesh* Mesh, UMaterialInterface* Mat)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetupAttachment(Root);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	C->SetMaterial(0, Mat);
	C->SetAbsolute(true, true, true);
	C->RegisterComponent();
	Parts.Add(C);
	return C;
}

UMaterialInstanceDynamic* AOverwatchBulletCam::GlassPaint(const FLinearColor& Color, float Glow, float Body)
{
	UMaterialInterface* G = Glass();
	if (!G) { return nullptr; }
	UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(G, this);
	D->SetVectorParameterValue(TEXT("Color"), Color);
	D->SetScalarParameterValue(TEXT("Glow"), Glow);
	D->SetScalarParameterValue(TEXT("Body"), Body);
	return D;
}

AOverwatchBulletCam* AOverwatchBulletCam::Start(UWorld* World, const FOverwatchBulletShot& Shot, APawn* ReturnTo)
{
	if (!World || Shot.Path.Num() < 2 || IsRunning(World)) { return nullptr; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AOverwatchBulletCam* C = World->SpawnActor<AOverwatchBulletCam>(Shot.Path[0], FRotator::ZeroRotator, P);
	if (!C) { return nullptr; }
	C->Begin(Shot, ReturnTo);
	return C;
}

void AOverwatchBulletCam::Begin(const FOverwatchBulletShot& InShot, APawn* ReturnTo)
{
	GActive = this;
	Shot = InShot;
	Return = ReturnTo;
	// the flight path, cut at the impact, with its running length
	Pts = Shot.Path;
	if (Pts.Last() != Shot.Impact) { Pts.Add(Shot.Impact); }
	Len.SetNum(Pts.Num());
	Len[0] = 0.f;
	for (int32 i = 1; i < Pts.Num(); ++i) { Len[i] = Len[i - 1] + FVector::Dist(Pts[i - 1], Pts[i]); }
	Dir = Shot.Dir.GetSafeNormal();
	Side = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
	if (Side.IsNearlyZero()) { Side = FVector::RightVector; }

	// the round: the bullet alone (no case: it left that in the chamber), copper jacket, boat-tail, long ogive; a faint air trail.
	// The translucent shock cone that rode round it read as a debug mesh (README frames, 2026-12-16) and is gone.
	UMaterialInterface* Paint = OverwatchPaintMaster();
	auto Solid = [this, Paint](const FLinearColor& C, float Rough, float Metal)
	{
		UMaterialInstanceDynamic* D = Paint ? UMaterialInstanceDynamic::Create(Paint, this) : nullptr;
		if (D) { D->SetVectorParameterValue(TEXT("Color"), C); D->SetScalarParameterValue(TEXT("Rough"), Rough); D->SetScalarParameterValue(TEXT("Metal"), Metal); }
		return D;
	};
	UMaterialInstanceDynamic* Jacket = Solid(FLinearColor(0.80f, 0.42f, 0.27f), 0.28f, 1.f);
	Slug = Part(Cyl, Jacket);
	Nose = Part(Cone, Jacket);
	Shock = Part(Cone, Jacket);   // the boat-tail: a short cone behind the bearing surface
	Trail = Part(Cyl, GlassPaint(FLinearColor(1.f, 0.85f, 0.6f), 1.6f, 0.05f));

	// world nearly frozen: the round moves on its own clock
	SavedDilation = UGameplayStatics::GetGlobalTimeDilation(this);
	OwDilate(this, 0.02f);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) { PC->SetViewTargetWithBlend(this, 0.f); }
	Phase = EPhase::Flight;
	PhaseT = 0.f;
	UE_LOG(LogTheRange, Display, TEXT("OW bullet-cam: %.0f m flown (path length, not the horizontal range in the OW shot line), wound %.0f cm, %s"), Len.Last() * 0.01f, Shot.WoundCm, Shot.bExited ? TEXT("exits") : TEXT("stops"));
}

FVector AOverwatchBulletCam::PathAt(float Dist) const
{
	if (Dist <= 0.f) { return Pts[0]; }
	for (int32 i = 1; i < Pts.Num(); ++i)
	{
		if (Len[i] >= Dist) { const float A = (Dist - Len[i - 1]) / FMath::Max(Len[i] - Len[i - 1], 1.f); return FMath::Lerp(Pts[i - 1], Pts[i], A); }
	}
	return Pts.Last() + Dir * (Dist - Len.Last());
}

void AOverwatchBulletCam::PlaceRound(const FVector& At, float TrailCm)
{
	const FRotator AlongDir = FRotationMatrix::MakeFromZ(Dir).Rotator();   // the basic cylinder and cone stand on Z
	// a .338 300 gr match bullet, 8.6 mm across and ~4.7 cm long: 1.7 cm bearing surface, 2.4 cm ogive ahead, 0.6 cm boat-tail behind
	// (the basic shapes are 100 units on a side, centred; the cone's tip is +Z)
	Slug->SetWorldLocationAndRotation(At - Dir * 0.85f, AlongDir); Slug->SetWorldScale3D(FVector(0.0086f, 0.0086f, 0.017f));
	Nose->SetWorldLocationAndRotation(At + Dir * 1.2f, AlongDir); Nose->SetWorldScale3D(FVector(0.0086f, 0.0086f, 0.024f));
	Shock->SetWorldLocationAndRotation(At - Dir * 2.0f, FRotationMatrix::MakeFromZ(-Dir).Rotator()); Shock->SetWorldScale3D(FVector(0.0086f, 0.0086f, 0.012f));
	Trail->SetWorldLocationAndRotation(At - Dir * (TrailCm * 0.5f + 2.6f), AlongDir); Trail->SetWorldScale3D(FVector(0.004f, 0.004f, TrailCm * 0.01f));
}

void AOverwatchBulletCam::XrayOn()
{
	if (bXray) { return; }
	bXray = true;
	ShowOthers(false);   // the x-ray beats and the fall are about one body: the others stood half in at the frame's edge
	ARollOpp* O = Shot.Opp.Get();
	if (!O || !O->GetMesh()) { return; }
	USkeletalMeshComponent* M = O->GetMesh();
	// Every skinned piece goes to glass, not just the body: the HD bodies wear their clothes as their own skinned meshes, and
	// those stayed opaque over the anatomy. Each one's paint is kept to put back.
	SavedSkin.Reset();
	SkinComps.Reset();
	UMaterialInstanceDynamic* G = GlassPaint(FLinearColor(0.42f, 0.66f, 1.f), 1.f, 0.12f);
	TArray<USkeletalMeshComponent*> Skins;
	O->GetComponents<USkeletalMeshComponent>(Skins);
	for (USkeletalMeshComponent* Sk : Skins)
	{
		if (!Sk || !G) { continue; }
		for (int32 S = 0; S < Sk->GetNumMaterials(); ++S) { SkinComps.Add(Sk); SavedSkin.Add(Sk->GetMaterial(S)); Sk->SetMaterial(S, G); }
	}
	// the clothes and kit come off so the inside reads
	TArray<UStaticMeshComponent*> Worn;
	O->GetComponents<UStaticMeshComponent>(Worn);
	for (UStaticMeshComponent* W : Worn)
	{
		if (!W || !W->IsVisible()) { continue; }
		if (W->GetStaticMesh() && W->GetStaticMesh()->GetName().StartsWith(TEXT("SM_OWA_"))) { continue; }   // the HD anatomy's own parts
		W->SetVisibility(false);
		Hidden.Add(W);
	}
	// The HD anatomy (OverwatchAnatomy.h, the anatomy thread's real Z-Anatomy structures) where this body has a fit: shown in
	// the glass, tracked along the round so each structure lights as the round reaches it. ow.HdAnatomy 0: the primitives below.
	const IConsoleVariable* HdCv = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.HdAnatomy"));
	if (!HdCv || HdCv->GetInt() != 0)
	{
		if (UOverwatchAnatomyComponent* A = UOverwatchAnatomyComponent::Ensure(O, M))
		{
			Hd = A;
			A->SetShown(true);
			A->SetTrack(Shot.Impact - Dir * 10.f, Dir, Shot.WoundCm + 20.f);
			return;
		}
	}
	// the anatomy, in glass: bone white, organs red, the vitals bright; what the round will hit glows when it gets there
	TArray<FRollAnatPiece> Anat;
	RollBuildAnatomy(M, Anat);
	for (int32 i = 0; i < Anat.Num(); ++i)
	{
		const FRollAnatPiece& A = Anat[i];
		UStaticMesh* Mesh = A.Shape == FRollAnatPiece::Sphere ? Sphere.Get() : A.Shape == FRollAnatPiece::Box ? Cube.Get() : Cyl.Get();
		const FLinearColor C = A.Type == FRollAnatPiece::Bone ? FLinearColor(0.9f, 0.88f, 0.8f) : A.Type == FRollAnatPiece::Vital ? FLinearColor(1.f, 0.25f, 0.2f) : FLinearColor(0.75f, 0.2f, 0.25f);
		UStaticMeshComponent* P = Part(Mesh, GlassPaint(C, A.Type == FRollAnatPiece::Bone ? 0.7f : 0.9f, A.Type == FRollAnatPiece::Bone ? 0.35f : 0.22f));
		P->SetWorldTransform(A.Xf);
		AnatParts.Add(P);
		AnatAt.Add(FVector::DotProduct(A.Xf.GetLocation() - Shot.Impact, Dir));
		AnatHit.Add(Shot.HitPieces.Contains(i));
	}
}

void AOverwatchBulletCam::XrayOff()
{
	if (!bXray) { return; }
	bXray = false;
	if (ARollOpp* O = Shot.Opp.Get())
	{
		// put each skinned piece's paint back, slot by slot in the order it was taken
		TMap<USkeletalMeshComponent*, int32> Next;
		for (int32 i = 0; i < SkinComps.Num() && i < SavedSkin.Num(); ++i)
		{
			USkeletalMeshComponent* Sk = SkinComps[i].Get();
			if (!Sk) { continue; }
			int32& Slot = Next.FindOrAdd(Sk, 0);
			Sk->SetMaterial(Slot++, SavedSkin[i]);
		}
		SkinComps.Reset();
	}
	for (TWeakObjectPtr<UStaticMeshComponent>& W : Hidden) { if (W.IsValid()) { W->SetVisibility(true); } }
	Hidden.Reset();
	for (UStaticMeshComponent* P : AnatParts) { if (P) { P->SetVisibility(false); } }
	if (UOverwatchAnatomyComponent* A = Hd.Get()) { A->ClearLight(); A->SetShown(false); }
	Hd.Reset();
}

FVector AOverwatchBulletCam::HeadAware(const FVector& At, float Lift) const
{
	const ARollOpp* O = Shot.Opp.Get();
	const USkeletalMeshComponent* M = O ? O->GetMesh() : nullptr;
	if (!M || M->GetBoneIndex(TEXT("head")) == INDEX_NONE) { return At; }
	const FVector Head = M->GetBoneLocation(TEXT("head"));
	return At + FVector(0.f, 0.f, FMath::Max(Head.Z - At.Z, 0.f) * Lift);
}

void AOverwatchBulletCam::ShowOthers(bool bShow)
{
	if (bShow)
	{
		for (TWeakObjectPtr<AActor>& A : HiddenOpps) { if (A.IsValid()) { A->SetActorHiddenInGame(false); } }
		HiddenOpps.Reset();
		return;
	}
	const ARollOpp* Target = Shot.Opp.Get();
	for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It)
	{
		ARollOpp* O = *It;
		if (!O || O == Target || O->IsHidden()) { continue; }
		if (Target && FVector::Dist(O->GetActorLocation(), Target->GetActorLocation()) > 3000.f) { continue; }
		O->SetActorHiddenInGame(true);
		HiddenOpps.Add(O);
	}
}

void AOverwatchBulletCam::ApplyHit()
{
	if (bHitApplied) { return; }
	bHitApplied = true;
	for (int32 i = GQueued.Num() - 1; i >= 0; --i)
	{
		if (GQueued[i].Opp.Get() == Shot.Opp.Get())
		{
			const FQueued Q = GQueued[i];
			GQueued.RemoveAt(i);
			if (ARollOpp* O = Q.Opp.Get()) { O->TakeHit(Q.Hit, Q.Dir, Q.Caliber, Q.Damage); }
			break;
		}
	}
}

void AOverwatchBulletCam::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(float(FApp::GetDeltaTime()), 0.05f);   // real time: the world runs at a crawl
	const float Slow = FMath::Max(CvBulletCamSlow.GetValueOnGameThread(), 0.2f);
	PhaseT += Dt;
	const float Total = Len.Last();
	const float XrayAt = FMath::Max(Total - CvBulletCamXrayM.GetValueOnGameThread() * 100.f, 0.f);
	auto Look = [this](const FVector& From, const FVector& At, float Fov)
	{
		Cam->SetWorldLocationAndRotation(From, (At - From).Rotation());
		Cam->SetFieldOfView(Fov);
		Cam->PostProcessSettings.DepthOfFieldFocalDistance = FMath::Max(FVector::Dist(From, At), 10.f);
	};

	if (Phase == EPhase::Flight)
	{
		// most of the range fast, the last stretch slow: distance eased out over the flight's length
		const float Dur = 3.4f * Slow;
		const float U = FMath::Clamp(PhaseT / Dur, 0.f, 1.f);
		const float S = 1.f - FMath::Pow(1.f - U, 2.6f);
		const float D = S * Total;
		const FVector At = PathAt(D);
		PlaceRound(At, FMath::Lerp(600.f, 120.f, U));
		if (D >= XrayAt) { XrayOn(); }
		// the camera rides behind and beside the round, swinging round it; over the last part it eases out to the side to show the body
		const float Orbit = PhaseT * 0.6f;
		const FVector Chase = At - Dir * 70.f + Side * (FMath::Cos(Orbit) * 28.f) + FVector::UpVector * (14.f + FMath::Sin(Orbit) * 10.f);
		const FVector Wide = Shot.Impact - Dir * 150.f + Side * 220.f + FVector::UpVector * 40.f;
		const float W = Ease((U - 0.72f) / 0.28f);
		// the wide end keeps the head in frame (it was cut off at the top): aim a third of the way up to it, a little wider
		Look(FMath::Lerp(Chase, Wide, W), FMath::Lerp(At + Dir * 120.f, HeadAware(At, 0.3f), W), FMath::Lerp(38.f, 40.f, W));
		if (U >= 0.6f) { Snap(TEXT("flight_a")); }
		if (U >= 0.75f) { Snap(TEXT("flight_b")); }
		if (U >= 0.86f) { Snap(TEXT("flight_c")); }
		if (U >= 0.97f) { Snap(TEXT("flight")); }
		if (U >= 1.f) { Phase = EPhase::Wound; PhaseT = 0.f; XrayOn(); ApplyHit(); }
		return;
	}
	if (Phase == EPhase::Wound)
	{
		// through the body at a crawl, the pieces it meets lighting up, then out the back (or stopping inside)
		const float Dur = 2.6f * Slow;
		const float U = FMath::Clamp(PhaseT / Dur, 0.f, 1.f);
		const float Through = Shot.WoundCm + (Shot.bExited ? 160.f : 0.f);
		const float D = Ease(U) * Through;
		PlaceRound(Shot.Impact + Dir * D, 40.f);
		const bool bInside = D <= Shot.WoundCm;
		Slug->SetVisibility(Shot.bExited || bInside); Nose->SetVisibility(Shot.bExited || bInside); Shock->SetVisibility(Shot.bExited || bInside);
		if (UOverwatchAnatomyComponent* A = Hd.Get()) { A->FeedRound(Shot.Impact + Dir * D); }
		for (int32 i = 0; i < AnatParts.Num(); ++i)
		{
			if (!AnatHit[i] || !AnatParts[i] || D < AnatAt[i]) { continue; }
			if (UMaterialInstanceDynamic* G = Cast<UMaterialInstanceDynamic>(AnatParts[i]->GetMaterial(0))) { G->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.55f, 0.1f)); G->SetScalarParameterValue(TEXT("Glow"), 3.f); }
		}
		const float Orbit = 0.35f + U * 0.5f;
		const FVector Mid = Shot.Impact + Dir * (Shot.WoundCm * 0.5f);
		const FVector From = Mid + (Side * FMath::Cos(Orbit) - Dir * FMath::Sin(Orbit)) * 240.f + FVector::UpVector * 30.f;
		Look(From, HeadAware(Shot.Impact + Dir * FMath::Min(D, Shot.WoundCm), 0.35f), 44.f);
		if (U >= 0.25f) { Snap(TEXT("wound_a")); }
		if (U >= 0.45f) { Snap(TEXT("wound_b")); }
		if (D >= Shot.WoundCm * 0.97f) { Snap(TEXT("exit_a")); }
		if (D >= Shot.WoundCm + 12.f) { Snap(TEXT("exit_b")); }
		if (U >= 1.f) { Phase = EPhase::Fall; PhaseT = 0.f; OwDilate(this, 0.25f); Slug->SetVisibility(false); Nose->SetVisibility(false); Shock->SetVisibility(false); Trail->SetVisibility(false); }
		return;
	}
	if (Phase == EPhase::Fall)
	{
		// the fall in slow motion, x-ray held until the body stops moving (Knox), then the world back to speed
		ARollOpp* O = Shot.Opp.Get();
		const FVector Body = O && O->GetMesh() ? O->GetMesh()->GetBoneLocation(TEXT("pelvis")) : Shot.Impact;
		const float Speed = O && O->GetMesh() ? O->GetMesh()->GetPhysicsLinearVelocity(TEXT("pelvis")).Size() : 0.f;
		Still = Speed < 25.f ? Still + Dt : 0.f;
		// a steady wide frame on the falling body: the eye eases after the pelvis instead of snapping to it
		FallAim = FallAim.IsZero() ? Body : FMath::Lerp(FallAim, Body, 1.f - FMath::Exp(-Dt * 4.f));
		const FVector From = FallAim + Side * 340.f - Dir * 120.f + FVector::UpVector * 120.f;
		Look(From, FallAim, 52.f);
		// anatomy rides the body as it falls: it was laid out on the bones, so re-lay it each tick
		if (bXray && O && O->GetMesh())
		{
			TArray<FRollAnatPiece> Anat;
			RollBuildAnatomy(O->GetMesh(), Anat);
			for (int32 i = 0; i < Anat.Num() && i < AnatParts.Num(); ++i) { if (AnatParts[i]) { AnatParts[i]->SetWorldTransform(Anat[i].Xf); } }
		}
		if (PhaseT > 0.8f) { Snap(TEXT("fall_a")); }
		if (PhaseT > 1.5f) { Snap(TEXT("fall_b")); }
		if (PhaseT > 2.4f) { Snap(TEXT("fall_c")); }
		if (PhaseT > 1.2f) { OwDilate(this, 0.6f); }
		if ((PhaseT > 1.6f && Still > 0.4f) || PhaseT > 6.f) { Finish(); }
	}
}

void AOverwatchBulletCam::Finish()
{
	XrayOff();
	ShowOthers(true);
	OwDilate(this, SavedDilation > 0.f ? SavedDilation : 1.f);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) { APawn* Back = Return.Get(); if (!Back) { Back = PC->GetPawn(); } PC->SetViewTargetWithBlend(Back, FMath::Clamp(CvBulletCamReturn.GetValueOnGameThread(), 0.f, 2.f), VTBlend_EaseInOut, 2.f); }
	ApplyHit();   // if the beat never got there
	if (GActive.Get() == this) { GActive.Reset(); }
	Destroy();
}

void AOverwatchBulletCam::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GActive.Get() == this)
	{
		XrayOff();
		ShowOthers(true);
		OwDilate(this, 1.f);
		GActive.Reset();
	}
	Super::EndPlay(Reason);
}

// the editor bake (TheRangeBake.cpp) reaches the builder here
UMaterialInterface* TheRangeBake_OwBulletCamGlass() { return Glass(); }
