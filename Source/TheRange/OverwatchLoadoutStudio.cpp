#include "OverwatchLoadoutStudio.h"

#include "TheRange.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

using namespace OverwatchLoadout;

namespace
{
	/** The studio's paint: colour, roughness and metal as parameters, built in code at first use like the lane's other
	 *  materials (the game runs from the editor binary). Null outside the editor binary: the basic shape material stands in. */
	UMaterialInterface* StudioMaster()
	{
#if WITH_EDITOR
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwStudioPaint"), RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->bUsedWithSkeletalMesh = true;   // TickRepaintOpps puts it on the opps' skeletal meshes: without the flag they drew the default material (600 warnings a run)
		auto* Col = NewObject<UMaterialExpressionVectorParameter>(M); Col->ParameterName = TEXT("Color"); Col->DefaultValue = FLinearColor(0.5f, 0.5f, 0.5f);
		auto* Rough = NewObject<UMaterialExpressionScalarParameter>(M); Rough->ParameterName = TEXT("Rough"); Rough->DefaultValue = 0.5f;
		auto* Metal = NewObject<UMaterialExpressionScalarParameter>(M); Metal->ParameterName = TEXT("Metal"); Metal->DefaultValue = 0.f;
		M->GetExpressionCollection().AddExpression(Col);
		M->GetExpressionCollection().AddExpression(Rough);
		M->GetExpressionCollection().AddExpression(Metal);
		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->BaseColor.Connect(0, Col);
		Ed->Roughness.Connect(0, Rough);
		Ed->Metallic.Connect(0, Metal);
		M->PostEditChange();
		Cached.Reset(M);
		return M;
#else
		return TheRangeBakedMaterial(TEXT("OwStudioPaint"));   // a game build: the asset -run=OverwatchBakeMaterials saved
#endif
	}

	TAutoConsoleVariable<float> CvStudioKey(TEXT("ow.StudioKey"), 30.f, TEXT("Loadout studio: warm key light, candela."));
	TAutoConsoleVariable<float> CvStudioRim(TEXT("ow.StudioRim"), 260.f, TEXT("Loadout studio: cool rim light, candela."));
	TAutoConsoleVariable<float> CvStudioFill(TEXT("ow.StudioFill"), 6.f, TEXT("Loadout studio: fill light, candela."));
	TAutoConsoleVariable<int32> CvStudioFocus(TEXT("ow.StudioFocus"), -1, TEXT("Loadout studio test: frame this slot (0 optic, 1 muzzle, 2 barrel, 3 support, 4 magazine) whatever is hovered; -1 = off."));
	TAutoConsoleVariable<int32> CvStudioFlipScope(TEXT("ow.StudioFlipScope"), 0, TEXT("Loadout studio: 1 = turn the real scope mesh end for end (if its objective faces the stock)."));
	TAutoConsoleVariable<int32> CvStudioFlipOptics(TEXT("ow.StudioFlipOptics"), 0, TEXT("Loadout studio: turn real optic models end for end, bits: 1 fixed 10x, 2 3-18x, 4 5-25x, 8 7-35x."));
	TAutoConsoleVariable<int32> CvStudioRealBody(TEXT("ow.StudioRealBody"), 1, TEXT("Loadout studio: 1 = the imported M700 body when it is in the project, 0 = the code-built chassis."));
	TAutoConsoleVariable<float> CvStudioScopeZ(TEXT("ow.StudioScopeZ"), 8.f, TEXT("Loadout studio: the scope's centre height above the M700's axis, cm."));
	TAutoConsoleVariable<float> CvStudioBoreZ(TEXT("ow.StudioBoreZ"), 0.f, TEXT("Loadout studio: nudge on the M700's measured bore height (muzzle devices sit on it), cm."));
	TAutoConsoleVariable<float> CvStudioExposure(TEXT("ow.StudioExposure"), 0.f, TEXT("Loadout studio: exposure bias (stops) on the capture."));

	const FVector StudioAt(0.f, 0.f, -400000.f);   // well under the valley floor; its own lighting channel keeps the sun off it
	const FVector ThumbOffset(0.f, 0.f, 3000.f);    // the engraving bench, above the rifle and out of its frame

	const FLinearColor Tan(0.15f, 0.115f, 0.07f), Black(0.018f, 0.018f, 0.017f), Gun(0.05f, 0.05f, 0.048f), Glass(0.012f, 0.012f, 0.013f),
		Brass(0.55f, 0.38f, 0.12f), Copper(0.5f, 0.22f, 0.1f), Khaki(0.17f, 0.15f, 0.09f), Paper(0.62f, 0.58f, 0.48f), Drab(0.1f, 0.12f, 0.07f);

	void Channel(UPrimitiveComponent* C) { C->LightingChannels.bChannel0 = false; C->LightingChannels.bChannel1 = true; }
	void Channel(ULightComponent* L) { L->LightingChannels.bChannel0 = false; L->LightingChannels.bChannel1 = true; }

	void Studioize(USceneCaptureComponent2D* C, float Fov)
	{
		C->FOVAngle = Fov;
		C->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
		C->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
		C->bCaptureEveryFrame = false;
		C->bCaptureOnMovement = false;
		C->ShowFlags.SetAtmosphere(false);
		C->ShowFlags.SetFog(false);
		C->ShowFlags.SetVolumetricFog(false);
		C->ShowFlags.SetCloud(false);
		C->ShowFlags.SetSkyLighting(false);
		C->ShowFlags.SetMotionBlur(false);
		C->ShowFlags.SetLensFlares(false);
		FPostProcessSettings& P = C->PostProcessSettings;
		P.bOverride_DynamicGlobalIlluminationMethod = true; P.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
		P.bOverride_ReflectionMethod = true; P.ReflectionMethod = EReflectionMethod::ScreenSpace;
		P.bOverride_AutoExposureMethod = true; P.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		P.bOverride_AutoExposureApplyPhysicalCameraExposure = true; P.AutoExposureApplyPhysicalCameraExposure = false;
		P.bOverride_AutoExposureBias = true; P.AutoExposureBias = 0.f;
		P.bOverride_VignetteIntensity = true; P.VignetteIntensity = 0.35f;
		P.bOverride_BloomIntensity = true; P.BloomIntensity = 0.2f;
		C->PostProcessBlendWeight = 1.f;
	}

	UTextureRenderTarget2D* MakeRT(UObject* Outer, int32 W, int32 H)
	{
		UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(Outer);
		RT->RenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA8;
		RT->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
		RT->InitAutoFormat(W, H);
		RT->UpdateResourceImmediate(true);
		return RT;
	}
}

UMaterialInterface* OverwatchPaintMaster() { return StudioMaster(); }

FRotator OverwatchM700MeshToRifle()
{
	return FMatrix(FVector(0.f, 1.f, 0.f), FVector(0.f, 0.f, 1.f), FVector(1.f, 0.f, 0.f), FVector::ZeroVector).Rotator();
}

FVector OverwatchM700Muzzle()
{
	// Measured off the body's own vertices, once: the hand-typed 73.7 / 1.5 left the muzzle devices floating off the crown
	// (Knox, 2026-12-16). The crown is the body's furthest-forward ring; its centre is the bore. Falls back to the old
	// numbers outside the editor binary (no mesh description there).
	static FVector Cached(TNumericLimits<float>::Max());
	if (Cached.X != TNumericLimits<float>::Max()) { return Cached; }
	Cached = FVector(73.7f, 0.f, 1.5f);
#if WITH_EDITORONLY_DATA
	const FRotator R = OverwatchM700MeshToRifle();
	TArray<FVector> Pts;
	for (const TCHAR* Path : { TEXT("/Game/Overwatch/Rifle/M700/sm_1.sm_1"), TEXT("/Game/Overwatch/Rifle/M700/sm_0.sm_0"), TEXT("/Game/Overwatch/Rifle/M700/sm_2.sm_2") })
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path);
		const FMeshDescription* MD = M ? M->GetMeshDescription(0) : nullptr;
		if (!MD) { continue; }
		FStaticMeshConstAttributes Attr(*MD);
		TVertexAttributesConstRef<FVector3f> Pos = Attr.GetVertexPositions();
		for (const FVertexID V : MD->Vertices().GetElementIDs()) { Pts.Add(R.RotateVector(FVector(Pos[V]))); }
	}
	if (Pts.Num() > 0)
	{
		float MaxX = -TNumericLimits<float>::Max();
		for (const FVector& P : Pts) { MaxX = FMath::Max(MaxX, float(P.X)); }
		FBox Ring(ForceInit);
		for (const FVector& P : Pts) { if (P.X > MaxX - 0.4f) { Ring += P; } }
		const FVector C = Ring.GetCenter();
		Cached = FVector(MaxX, C.Y, C.Z);
		UE_LOG(LogTemp, Display, TEXT("OW M700 muzzle measured: X %.2f  Y %.2f  Z %.2f  (crown %.2f x %.2f cm)"), Cached.X, Cached.Y, Cached.Z, Ring.GetSize().Y, Ring.GetSize().Z);
	}
#endif
	return Cached;
}

AOverwatchLoadoutStudio::AOverwatchLoadoutStudio()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	bReplicates = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Rifle = CreateDefaultSubobject<USceneComponent>(TEXT("Rifle"));
	Rifle->SetupAttachment(Root);
	ThumbRoot = CreateDefaultSubobject<USceneComponent>(TEXT("ThumbRoot"));
	ThumbRoot->SetupAttachment(Root);
	ThumbRoot->SetRelativeLocation(ThumbOffset);

	Cam = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Cam"));
	Cam->SetupAttachment(Root);
	Studioize(Cam, 30.f);
	ThumbCam = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("ThumbCam"));
	ThumbCam->SetupAttachment(Root);
	Studioize(ThumbCam, 30.f);

	Key = CreateDefaultSubobject<URectLightComponent>(TEXT("Key"));
	Key->SetupAttachment(Root);
	Key->SetLightColor(FLinearColor(1.f, 0.82f, 0.62f));
	Key->SourceWidth = 120.f; Key->SourceHeight = 80.f; Key->BarnDoorAngle = 60.f;
	Key->SetRelativeLocation(FVector(-60.f, 160.f, 120.f));
	Key->SetRelativeRotation((FVector(10.f, 0.f, 0.f) - FVector(-60.f, 160.f, 120.f)).Rotation());
	Key->SetIntensityUnits(ELightUnits::Candelas);
	Channel(Key);
	Rim = CreateDefaultSubobject<USpotLightComponent>(TEXT("Rim"));
	Rim->SetupAttachment(Root);
	Rim->SetLightColor(FLinearColor(0.6f, 0.75f, 1.f));
	Rim->SetRelativeLocation(FVector(140.f, -150.f, 70.f));
	Rim->SetRelativeRotation((FVector(0.f, 0.f, 4.f) - FVector(140.f, -150.f, 70.f)).Rotation());
	Rim->SetOuterConeAngle(40.f);
	Rim->SetIntensityUnits(ELightUnits::Candelas);
	Channel(Rim);
	Fill = CreateDefaultSubobject<UPointLightComponent>(TEXT("Fill"));
	Fill->SetupAttachment(Root);
	Fill->SetLightColor(FLinearColor(0.85f, 0.9f, 1.f));
	Fill->SetRelativeLocation(FVector(40.f, 220.f, -40.f));
	Fill->SetCastShadows(false);
	Fill->SetIntensityUnits(ELightUnits::Candelas);
	Channel(Fill);
	ThumbKey = CreateDefaultSubobject<URectLightComponent>(TEXT("ThumbKey"));
	ThumbKey->SetupAttachment(ThumbRoot);
	ThumbKey->SetLightColor(FLinearColor(1.f, 0.88f, 0.72f));
	ThumbKey->SourceWidth = 60.f; ThumbKey->SourceHeight = 60.f;
	ThumbKey->SetRelativeLocation(FVector(-60.f, 80.f, 90.f));
	ThumbKey->SetRelativeRotation((-FVector(-60.f, 80.f, 90.f)).Rotation());
	ThumbKey->SetIntensityUnits(ELightUnits::Candelas);
	Channel(ThumbKey);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeF(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeF(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatF(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	Cube = CubeF.Object; Cyl = CylF.Object; Sphere = SphereF.Object; Cone = ConeF.Object; BaseMat = MatF.Object;

	Backdrop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Backdrop"));
	Backdrop->SetupAttachment(Root);
	Backdrop->SetStaticMesh(Cube);
	Backdrop->SetRelativeLocation(FVector(0.f, -70.f, 0.f));
	Backdrop->SetRelativeScale3D(FVector(8.f, 0.02f, 4.f));
	Backdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Backdrop->CastShadow = false;
	Channel(Backdrop);
}

AOverwatchLoadoutStudio* AOverwatchLoadoutStudio::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<AOverwatchLoadoutStudio> It(World); It; ++It) { return *It; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AOverwatchLoadoutStudio* S = World->SpawnActor<AOverwatchLoadoutStudio>(StudioAt, FRotator::ZeroRotator, P);
	if (S)
	{
		S->MainRT = MakeRT(S, 1600, 720);
		S->Cam->TextureTarget = S->MainRT;
		S->Cam->ShowOnlyActors.Add(S);
		S->ThumbCam->ShowOnlyActors.Add(S);
		if (UMaterialInstanceDynamic* M = S->Paint(TEXT("backdrop"), FLinearColor(0.035f, 0.036f, 0.034f))) { S->Backdrop->SetMaterial(0, M); }
	}
	return S;
}

UTextureRenderTarget2D* AOverwatchLoadoutStudio::Thumb(const FString& PartId) const
{
	// only once engraved: a target made but not yet captured is its black clear colour, and the tile showed a black box
	if (!Engraved.Contains(PartId)) { return nullptr; }
	const TObjectPtr<UTextureRenderTarget2D>* T = Thumbs.Find(PartId);
	return T ? T->Get() : nullptr;
}

void AOverwatchLoadoutStudio::SetActive(bool bOn)
{
	bActive = bOn;
	Cam->bCaptureEveryFrame = bOn;
	SetActorHiddenInGame(false);
}

UMaterialInstanceDynamic* AOverwatchLoadoutStudio::Paint(FName Name, const FLinearColor& C)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* M = Paints.Find(Name)) { return M->Get(); }
	UMaterialInterface* Master = StudioMaster();
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Master ? Master : BaseMat.Get(), this);
	if (M)
	{
		// finish by paint: cerakote and cloth are flat, the steel and glass are metal with a sheen, the lens is a mirror
		static const TMap<FName, FVector2f> Finish = {
			{ TEXT("tan"), FVector2f(0.62f, 0.f) }, { TEXT("khaki"), FVector2f(0.9f, 0.f) }, { TEXT("drab"), FVector2f(0.7f, 0.f) }, { TEXT("paper"), FVector2f(0.85f, 0.f) },
			{ TEXT("backdrop"), FVector2f(0.95f, 0.f) }, { TEXT("card"), FVector2f(0.92f, 0.f) }, { TEXT("gun"), FVector2f(0.38f, 0.75f) }, { TEXT("black"), FVector2f(0.5f, 0.35f) }, { TEXT("glass"), FVector2f(0.22f, 0.85f) },
			{ TEXT("brass"), FVector2f(0.28f, 1.f) }, { TEXT("copper"), FVector2f(0.3f, 1.f) }, { TEXT("lens"), FVector2f(0.04f, 0.9f) }, { TEXT("grey"), FVector2f(0.5f, 0.6f) }, { TEXT("red"), FVector2f(0.45f, 0.f) } };
		const FVector2f* F = Finish.Find(Name);
		M->SetVectorParameterValue(TEXT("Color"), C);
		M->SetScalarParameterValue(TEXT("Rough"), F ? F->X : 0.5f);
		M->SetScalarParameterValue(TEXT("Metal"), F ? F->Y : 0.f);
		Paints.Add(Name, M);
	}
	return M;
}

UStaticMeshComponent* AOverwatchLoadoutStudio::Add(USceneComponent* Parent, TArray<TObjectPtr<UStaticMeshComponent>>& Into, UStaticMesh* Mesh, const FVector& At, const FRotator& Rot, const FVector& SizeCm, FName PaintName)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetupAttachment(Parent);
	C->SetRelativeLocation(At);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(SizeCm / 100.f);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->bCastDynamicShadow = true;
	Channel(C);
	static const TMap<FName, FLinearColor> Colors = {
		{ TEXT("tan"), Tan }, { TEXT("black"), Black }, { TEXT("gun"), Gun }, { TEXT("glass"), Glass }, { TEXT("brass"), Brass },
		{ TEXT("copper"), Copper }, { TEXT("khaki"), Khaki }, { TEXT("paper"), Paper }, { TEXT("drab"), Drab },
		{ TEXT("red"), FLinearColor(0.45f, 0.03f, 0.02f) }, { TEXT("grey"), FLinearColor(0.2f, 0.2f, 0.2f) }, { TEXT("lens"), FLinearColor(0.02f, 0.05f, 0.08f) }, { TEXT("card"), FLinearColor(0.11f, 0.11f, 0.105f) } };
	const FLinearColor* Col = Colors.Find(PaintName);
	if (UMaterialInstanceDynamic* M = Paint(PaintName, Col ? *Col : Gun)) { C->SetMaterial(0, M); }
	C->RegisterComponent();
	Into.Add(C);
	return C;
}

FVector AOverwatchLoadoutStudio::BuildPart(const FPart& P, USceneComponent* Parent, TArray<TObjectPtr<UStaticMeshComponent>>& Into, const FVector& At, const FLoadout* L)
{
	const FRotator AlongX(-90.f, 0.f, 0.f);   // the basic cylinder stands on Z; this lays it along X
	auto Tube = [&](float X0, float X1, float Y, float Z, float Dia, FName Pn) { return Add(Parent, Into, Cyl, At + FVector((X0 + X1) * 0.5f, Y, Z), AlongX, FVector(Dia, Dia, X1 - X0), Pn); };
	auto Box = [&](const FVector& C, const FVector& S, FName Pn, const FRotator& R = FRotator::ZeroRotator) { return Add(Parent, Into, Cube, At + C, R, S, Pn); };
	const FString Id = P.Id;
	// A real mesh from the project (the FPS Weapon Bundle's scope and can), laid along X, scaled to Length, centred on C.
	// Null when the pack isn't in the project: the code-built shape stands in.
	auto Real = [&](const TCHAR* Path, const FVector& C, float Length, bool bFlip) -> UStaticMeshComponent*
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path);
		if (!M) { return nullptr; }
		const FBox B = M->GetBoundingBox();
		const FVector Sz = B.GetSize();
		FRotator R = Sz.X >= Sz.Y && Sz.X >= Sz.Z ? FRotator::ZeroRotator : Sz.Y >= Sz.Z ? FRotator(0.f, -90.f, 0.f) : FRotator(-90.f, 0.f, 0.f);
		if (bFlip) { R = (FRotator(0.f, 180.f, 0.f).Quaternion() * R.Quaternion()).Rotator(); }
		const float K = Length / FMath::Max(Sz.GetMax(), 1.f);
		UStaticMeshComponent* Cm = NewObject<UStaticMeshComponent>(this);
		Cm->SetStaticMesh(M);
		Cm->SetupAttachment(Parent);
		Cm->SetRelativeRotation(R);
		Cm->SetRelativeScale3D(FVector(K));
		Cm->SetRelativeLocation(At + C - R.RotateVector(B.GetCenter() * K));
		Cm->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Channel(Cm);
		Cm->RegisterComponent();
		Into.Add(Cm);
		return Cm;
	};
	// Same for our imported Blender props: keeps their authored orientation (plus optional Rot) and scales max extent to TargetDim.
	auto RealExact = [&](const TCHAR* Path, const FVector& C, float TargetDim, const FRotator& Rot = FRotator::ZeroRotator) -> UStaticMeshComponent*
	{
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path);
		if (!M) { return nullptr; }
		const FBox B = M->GetBoundingBox();
		const FVector Sz = B.GetSize();
		const float K = TargetDim / FMath::Max(Sz.GetMax(), 1.f);
		UStaticMeshComponent* Cm = NewObject<UStaticMeshComponent>(this);
		Cm->SetStaticMesh(M);
		Cm->SetupAttachment(Parent);
		Cm->SetRelativeRotation(Rot);
		Cm->SetRelativeScale3D(FVector(K));
		Cm->SetRelativeLocation(At + C - Rot.RotateVector(B.GetCenter() * K));
		Cm->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Channel(Cm);
		Cm->RegisterComponent();
		Into.Add(Cm);
		return Cm;
	};
	switch (P.Slot)
	{
	case ESlot::Optic:
	{
		// Each optic its own real model where it is in the project (Knox's CC0 downloads, 2026-11-22): a compact fixed scope,
		// a 30 mm hunting-class variable, the bundle's 25x56, and a 7-35x56 on its own cantilever mount. Flip bits per optic
		// (ow.StudioFlipOptics: 1 fixed, 2 3-18, 4 5-25, 8 7-35) turn a model whose objective faces the stock.
		{
			const int32 Bit = Id == TEXT("fixed_10") ? 1 : Id == TEXT("scope_3_18") ? 2 : Id == TEXT("scope_7_35") ? 8 : 4;
			const bool bFlip = (CvStudioFlipOptics.GetValueOnGameThread() & Bit) != 0;
			const TCHAR* Path = Id == TEXT("fixed_10") ? TEXT("/Game/Overwatch/Optics/ScopeRework/SM_OW_ScopeRework.SM_OW_ScopeRework")
				: Id == TEXT("scope_3_18") ? TEXT("/Game/Overwatch/Optics/Vx6/SCOPE.SCOPE")
				: Id == TEXT("scope_7_35") ? TEXT("/Game/Overwatch/Optics/Atacr/SM_OW_Atacr.SM_OW_Atacr")
				: TEXT("/Game/FPS_Weapon_Bundle/Weapons/Meshes/Accessories/SM_Scope_25x56_X.SM_Scope_25x56_X");
			const float Len = Id == TEXT("fixed_10") ? 30.f : Id == TEXT("scope_3_18") ? 35.f : Id == TEXT("scope_7_35") ? 44.f : 40.f;
			const float Drop = Id == TEXT("scope_7_35") ? -2.5f : 0.f;   // the cantilever mount sits under its bounds' centre
			if (Real(Path, FVector(0.f, 0.f, Drop), Len, bFlip)) { return At + FVector(0.f, 0.f, 3.f); }
		}
		// the bundle's 25x56 for all of them when only it is in: the big glass full size, the smaller ones scaled down, a sunshade on the 7-35
		const float RealLen = Id == TEXT("fixed_10") ? 30.f : Id == TEXT("scope_3_18") ? 36.f : 42.f;
		if (Real(TEXT("/Game/FPS_Weapon_Bundle/Weapons/Meshes/Accessories/SM_Scope_25x56_X.SM_Scope_25x56_X"), FVector(0.f, 0.f, 0.f), RealLen, CvStudioFlipScope.GetValueOnGameThread() != 0))
		{
			if (Id == TEXT("scope_7_35")) { Tube(RealLen * 0.5f - 0.5f, RealLen * 0.5f + 9.f, 0.f, 0.f, 7.2f, TEXT("black")); }
			return At + FVector(0.f, 0.f, 3.f);
		}
		// Distinct profiles: tube length, objective bell, a sunshade on the big one, turret height.
		const float Len = Id == TEXT("fixed_10") ? 26.f : Id == TEXT("scope_3_18") ? 31.f : Id == TEXT("scope_7_35") ? 38.f : 34.f;
		const float Bell = Id == TEXT("fixed_10") ? 4.4f : Id == TEXT("scope_3_18") ? 5.2f : Id == TEXT("scope_7_35") ? 6.8f : 6.0f;
		const float X0 = -Len * 0.5f, X1 = Len * 0.5f;
		Tube(X0, X1, 0.f, 0.f, 3.f, TEXT("gun"));
		Tube(X0 - 8.f, X0, 0.f, 0.f, 4.4f, TEXT("gun"));                   // eyepiece
		Tube(X0 - 8.6f, X0 - 8.f, 0.f, 0.f, 4.f, TEXT("black"));
		Tube(X0 + 0.5f, X0 + 3.5f, 0.f, 0.f, 3.9f, TEXT("black"));          // power ring
		Tube(X1, X1 + 3.f, 0.f, 0.f, (3.f + Bell) * 0.5f, TEXT("gun"));     // the bell's shoulder
		Tube(X1 + 3.f, X1 + 9.f, 0.f, 0.f, Bell, TEXT("gun"));
		Tube(X1 + 9.f, X1 + 9.2f, 0.f, 0.f, Bell * 0.85f, TEXT("lens"));
		if (Id == TEXT("scope_7_35")) { Tube(X1 + 9.f, X1 + 19.f, 0.f, 0.f, Bell + 0.2f, TEXT("black")); }   // sunshade
		if (Id != TEXT("fixed_10"))
		{
			const float H = Id == TEXT("scope_3_18") ? 2.6f : 3.4f;
			Add(Parent, Into, Cyl, At + FVector(0.f, 0.f, 1.5f + H * 0.5f), FRotator::ZeroRotator, FVector(3.4f, 3.4f, H), TEXT("black"));   // elevation turret
			Add(Parent, Into, Cyl, At + FVector(0.f, 1.5f + 1.3f, 0.f), FRotator(0.f, 0.f, 90.f), FVector(3.1f, 3.1f, 2.6f), TEXT("black"));   // windage
			Add(Parent, Into, Cyl, At + FVector(0.f, -2.6f, 0.f), FRotator(0.f, 0.f, 90.f), FVector(3.6f, 3.6f, 2.2f), TEXT("black"));          // side focus
		}
		else
		{
			Add(Parent, Into, Cyl, At + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(2.6f, 2.6f, 1.6f), TEXT("black"));   // capped, low turrets
		}
		return At + FVector(0.f, 0.f, 3.f);
	}
	case ESlot::Muzzle:
		if (Id == TEXT("muzzle_can") && Real(TEXT("/Game/FPS_Weapon_Bundle/Weapons/Meshes/Accessories/SM_Suppressor5.SM_Suppressor5"), FVector::ZeroVector, 21.f, false)) {}
		else if (Id == TEXT("muzzle_can")) { Tube(-10.f, 10.f, 0.f, 0.f, 4.4f, TEXT("black")); Tube(10.f, 10.6f, 0.f, 0.f, 3.6f, TEXT("gun")); Tube(-10.6f, -10.f, 0.f, 0.f, 3.f, TEXT("gun")); }
		else if (Id == TEXT("muzzle_brake"))
		{
			Tube(-3.5f, 3.5f, 0.f, 0.f, 3.f, TEXT("gun"));
			for (int32 i = 0; i < 3; ++i) { Box(FVector(-2.f + i * 2.f, 1.3f, 0.f), FVector(1.f, 1.f, 2.2f), TEXT("black")); Box(FVector(-2.f + i * 2.f, -1.3f, 0.f), FVector(1.f, 1.f, 2.2f), TEXT("black")); }
		}
		else if (Id == TEXT("muzzle_hider"))
		{
			Tube(-3.f, 0.f, 0.f, 0.f, 2.6f, TEXT("gun"));
			for (int32 i = 0; i < 4; ++i) { const float A = FMath::DegreesToRadians(45.f + 90.f * i); Box(FVector(1.6f, FMath::Cos(A) * 1.f, FMath::Sin(A) * 1.f), FVector(3.2f, 0.6f, 0.6f), TEXT("gun")); }
		}
		else { Tube(-0.4f, 0.4f, 0.f, 0.f, 2.6f, TEXT("black")); }
		return At;
	case ESlot::Barrel:
	{
		const float Len = Id == TEXT("barrel_20") ? 35.f : Id == TEXT("barrel_26f") ? 50.f : Id == TEXT("barrel_27h") ? 52.f : 45.f;
		const float Dia = Id == TEXT("barrel_27h") ? 2.8f : 2.2f;
		Tube(-Len * 0.5f, Len * 0.5f, 0.f, 0.f, Dia, TEXT("gun"));
		if (Id == TEXT("barrel_26f")) { for (int32 i = -1; i <= 1; ++i) { Box(FVector(0.f, 1.0f, i * 0.6f), FVector(Len - 8.f, 0.3f, 0.35f), TEXT("black")); } }
		return At;
	}
	case ESlot::Support:
	{
		const bool bBipod = Id == TEXT("support_bipod") || Id == TEXT("support_both");
		const bool bBag = Id == TEXT("support_bag") || Id == TEXT("support_both");
		FVector Anchor = At;
		if (bBipod)
		{
			if (!RealExact(TEXT("/Game/Overwatch/Meshes/SM_OW_Bipod.SM_OW_Bipod"), FVector(0.f, 0.f, -11.f), 26.f))
			{
				Box(FVector(0.f, 0.f, 0.f), FVector(4.f, 4.5f, 3.f), TEXT("black"));
				for (int32 s = -1; s <= 1; s += 2)
				{
					const FRotator R(-14.f, 0.f, 16.f * s);
					const FVector Dir = R.RotateVector(FVector(0.f, 0.f, -1.f));
					Add(Parent, Into, Cyl, At + Dir * 11.f, R, FVector(1.3f, 1.3f, 22.f), TEXT("gun"));
					Add(Parent, Into, Sphere, At + Dir * 22.5f, FRotator::ZeroRotator, FVector(2.f, 2.f, 1.6f), TEXT("black"));
				}
			}
		}
		if (bBag)
		{
			// the rear bag sits under the butt, well behind the bipod's mount
			const FVector BagAt = L ? BagOffset : FVector(0.f, 0.f, -2.f);
			if (!RealExact(TEXT("/Game/Overwatch/Meshes/SM_OW_ShootingBag.SM_OW_ShootingBag"), BagAt, 21.f))
			{
				Add(Parent, Into, Sphere, At + BagAt, FRotator::ZeroRotator, FVector(20.f, 11.f, 8.f), TEXT("khaki"));
			}
			if (!bBipod) { Anchor = At + BagAt; }
		}
		return Anchor;
	}
	case ESlot::Magazine:
	{
		// A detachable box magazine that reads at thumbnail size: steel body (an all-black box filled the tile as a black
		// slab), a ribbed side, the floorplate, and the top round showing brass and copper in the feed lips.
		const float H = P.Rounds <= 5 ? 7.f : P.Rounds <= 10 ? 11.f : 15.f;
		Box(FVector(0.f, 0.f, -H * 0.5f), FVector(8.f, 3.6f, H), TEXT("gun"));
		for (int32 i = 0; i < 3; ++i) { Box(FVector(0.f, 1.85f, -H * (0.25f + 0.25f * i)), FVector(6.4f, 0.25f, 0.6f), TEXT("black")); }
		Box(FVector(0.f, 0.f, -H - 0.6f), FVector(8.6f, 4.f, 1.2f), TEXT("black"));
		Box(FVector(-0.4f, 0.f, 0.35f), FVector(7.4f, 3.f, 0.7f), TEXT("black"));   // feed lips
		Tube(-3.6f, 1.6f, 0.f, 0.9f, 1.4f, TEXT("brass"));
		Tube(1.6f, 3.0f, 0.f, 0.9f, 0.85f, TEXT("brass"));
		Tube(3.0f, 4.6f, 0.f, 0.9f, 0.8f, TEXT("copper"));
		return At + FVector(0.f, 0.f, -H * 0.5f);
	}
	case ESlot::Ammo:
		// the loads: the real cartridge (CC0 download) where it is in; the bullet types keep the code-built round so their tip colours show
		if (Real(TEXT("/Game/Overwatch/Ammo/Bullet/SM_OW_Bullet.SM_OW_Bullet"), FVector::ZeroVector, Id == TEXT("ammo_sub") ? 10.f : 9.f, false)) { return At; }
		[[fallthrough]];
	case ESlot::Bullet:
	{
		// a cartridge, lying along X: case, shoulder, neck, the bullet and its tip
		const float Scale = 1.6f;
		Tube(-4.5f * Scale, 1.5f * Scale, 0.f, 0.f, 1.5f * Scale, TEXT("brass"));
		Tube(1.5f * Scale, 2.4f * Scale, 0.f, 0.f, 1.15f * Scale, TEXT("brass"));
		Tube(2.4f * Scale, 3.2f * Scale, 0.f, 0.f, 0.95f * Scale, TEXT("brass"));
		const bool bSub = Id == TEXT("ammo_sub");
		const float Bl = (bSub ? 3.4f : 2.6f) * Scale;
		Tube(3.2f * Scale, 3.2f * Scale + Bl * 0.45f, 0.f, 0.f, 0.86f * Scale, TEXT("copper"));
		FName Tip = TEXT("copper");
		if (Id == TEXT("bullet_ap")) { Tip = TEXT("black"); }
		else if (Id == TEXT("bullet_frangible")) { Tip = TEXT("grey"); }
		else if (Id == TEXT("bullet_incendiary")) { Tip = TEXT("red"); }
		Add(Parent, Into, Cone, At + FVector(3.2f * Scale + Bl * 0.45f + Bl * 0.275f, 0.f, 0.f), AlongX, FVector(0.86f * Scale, 0.86f * Scale, Bl * 0.55f), Tip);
		if (Id == TEXT("bullet_hp")) { Add(Parent, Into, Sphere, At + FVector(3.2f * Scale + Bl, 0.f, 0.f), FRotator::ZeroRotator, FVector(0.5f, 0.5f, 0.5f) * Scale, TEXT("black")); }
		return At;
	}
	case ESlot::Glass:
	{
		const float Len = Id == TEXT("glass_30_80") ? 46.f : Id == TEXT("glass_15_45") ? 34.f : 40.f;
		if (RealExact(TEXT("/Game/Overwatch/Meshes/SM_OW_SpottingScope.SM_OW_SpottingScope"), FVector(0.f, 0.f, 2.f), Len, FRotator(6.f, 0.f, 0.f)))
		{
			return At + FVector(0.f, 0.f, 4.f);
		}
		const float Dia = Id == TEXT("glass_30_80") ? 10.f : Id == TEXT("glass_15_45") ? 7.f : 8.5f;
		const FRotator Up(-90.f + 8.f, 0.f, 0.f);
		Add(Parent, Into, Cyl, At + FVector(0.f, 0.f, 6.f), Up, FVector(Dia, Dia, Len), TEXT("drab"));
		Add(Parent, Into, Cyl, At + FVector(Len * 0.5f + 0.2f, 0.f, 6.f + Len * 0.07f), Up, FVector(Dia * 0.85f, Dia * 0.85f, 0.4f), TEXT("lens"));
		Add(Parent, Into, Cyl, At + FVector(-Len * 0.5f - 2.f, 0.f, 9.f), FRotator(-45.f, 0.f, 0.f), FVector(3.6f, 3.6f, 9.f), TEXT("black"));   // angled eyepiece
		for (int32 k = 0; k < 3; ++k)
		{
			const FRotator R(0.f, 120.f * k, 22.f);
			const FVector Dir = R.RotateVector(FVector(0.f, 0.f, -1.f));
			Add(Parent, Into, Cyl, At + FVector(0.f, 0.f, 1.f) + Dir * 9.f, R, FVector(1.1f, 1.1f, 18.f), TEXT("black"));
		}
		return At + FVector(0.f, 0.f, 6.f);
	}
	case ESlot::Lrf:
		if (RealExact(TEXT("/Game/Overwatch/Meshes/SM_OW_LRF.SM_OW_LRF"), FVector::ZeroVector, 18.f, FRotator(0.f, 35.f, 0.f))) { return At; }
		Box(FVector::ZeroVector, FVector(11.f, 4.6f, 8.f), TEXT("drab"));
		Tube(5.5f, 6.5f, -1.2f, 1.5f, 3.f, TEXT("lens"));
		Tube(5.5f, 6.5f, 1.4f, -1.f, 2.4f, TEXT("lens"));
		Add(Parent, Into, Cyl, At + FVector(-2.f, 0.f, 4.4f), FRotator::ZeroRotator, FVector(1.4f, 1.4f, 0.8f), TEXT("black"));
		if (P.Level >= 2) { Box(FVector(-5.6f, 0.f, 0.f), FVector(0.4f, 3.2f, 3.f), TEXT("lens")); }   // the angle model's rear display
		return At;
	case ESlot::WindMeter:
		if (P.Level == 0) { return At; }
		if (RealExact(TEXT("/Game/Overwatch/Meshes/SM_OW_Kestrel.SM_OW_Kestrel"), FVector::ZeroVector, 16.f, FRotator(0.f, 90.f, 0.f))) { return At; }
		Box(FVector(0.f, 0.f, -2.f), FVector(4.2f, 2.f, 10.f), TEXT("drab"));
		Box(FVector(0.f, 1.05f, -1.f), FVector(3.f, 0.2f, 3.2f), TEXT("lens"));
		Add(Parent, Into, Cyl, At + FVector(0.f, 0.f, 4.5f), FRotator(0.f, 0.f, 90.f), FVector(3.6f, 3.6f, 1.6f), TEXT("black"));
		return At;
	case ESlot::Dope:
		if (RealExact(TEXT("/Game/Overwatch/Meshes/SM_OW_DopeBook.SM_OW_DopeBook"), FVector::ZeroVector, 22.f, FRotator(0.f, 180.f, 82.f))) { return At; }
		Box(FVector::ZeroVector, FVector(15.f, 2.f, 21.f), TEXT("drab"));
		Box(FVector(0.3f, 0.f, 0.f), FVector(14.f, 2.2f, 20.f), P.Level >= 2 ? TEXT("paper") : TEXT("paper"));
		Box(FVector(0.f, 1.15f, 2.f), FVector(10.f, 0.1f, 1.2f), TEXT("black"));
		return At;
	default:
		return At;
	}
}

void AOverwatchLoadoutStudio::ShowLoadout(const FLoadout& L)
{
	const FString Want = L.Dump();
	if (Want == BuiltKey) { return; }
	BuiltKey = Want;
	for (UStaticMeshComponent* C : RifleParts) { if (C) { C->DestroyComponent(); } }
	RifleParts.Reset();
	Anchors.Reset();
	TArray<TObjectPtr<UStaticMeshComponent>>& R = RifleParts;
	auto Box = [&](const FVector& C, const FVector& S, FName Pn, const FRotator& Rot = FRotator::ZeroRotator) { return Add(Rifle, R, Cube, C, Rot, S, Pn); };

	// The real rifle (Knox, 2026-11-22: "fix that"): the M700 body in three parts, imported at cm scale with its length on
	// the mesh's Z and up on its Y. The slots hang on it at its own receiver, muzzle and forend; the barrel choice shows in
	// its tile and its numbers, not as a different barrel on this body.
	UStaticMesh* Body = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Overwatch/Rifle/M700/sm_1.sm_1"));
	if (Body && CvStudioRealBody.GetValueOnGameThread() != 0)
	{
		const FRotator MeshToRifle = OverwatchM700MeshToRifle();
		const TCHAR* PartPaths[] = { TEXT("/Game/Overwatch/Rifle/M700/sm_1.sm_1"), TEXT("/Game/Overwatch/Rifle/M700/sm_0.sm_0"), TEXT("/Game/Overwatch/Rifle/M700/sm_2.sm_2") };
		for (const TCHAR* Path : PartPaths)
		{
			UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path);
			if (!M) { continue; }
			UStaticMeshComponent* Cm = NewObject<UStaticMeshComponent>(this);
			Cm->SetStaticMesh(M);
			Cm->SetupAttachment(Rifle);
			Cm->SetRelativeRotation(MeshToRifle);
			Cm->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Channel(Cm);
			Cm->RegisterComponent();
			R.Add(Cm);
		}
		// mounts in rifle space (the body runs X -32 .. 73.7, receiver top at Z 4.4, the bore a little under it)
		const FVector Crown = OverwatchM700Muzzle();
		const float MuzzleX = Crown.X, BoreZ = Crown.Z + CvStudioBoreZ.GetValueOnGameThread();
		BagOffset = FVector(-24.f - 47.f, 0.f, -15.5f);
		FrameDist = 330.f;
		if (L.Get(ESlot::Barrel)) { Anchors.Add(int32(ESlot::Barrel), FVector(48.f, 0.f, BoreZ)); }
		if (const FPart* M = L.Get(ESlot::Muzzle))
		{
			const FString Id = M->Id;
			const float Half = Id == TEXT("muzzle_can") ? 10.6f : Id == TEXT("muzzle_brake") ? 3.5f : Id == TEXT("muzzle_hider") ? 3.f : 0.4f;
			Anchors.Add(int32(ESlot::Muzzle), BuildPart(*M, Rifle, R, FVector(MuzzleX + Half, Crown.Y, BoreZ), &L));
		}
		if (const FPart* O = L.Get(ESlot::Optic)) { Anchors.Add(int32(ESlot::Optic), BuildPart(*O, Rifle, R, FVector(13.f, 0.f, CvStudioScopeZ.GetValueOnGameThread()), &L)); }
		if (L.Get(ESlot::Magazine)) { Anchors.Add(int32(ESlot::Magazine), FVector(12.f, 0.f, -3.f)); }   // its own internal magazine: the slot points at the floorplate
		if (const FPart* Sp = L.Get(ESlot::Support)) { Anchors.Add(int32(ESlot::Support), BuildPart(*Sp, Rifle, R, FVector(47.f, 0.f, -2.f), &L)); }
		float Tip = MuzzleX;
		if (const FPart* M = L.Get(ESlot::Muzzle)) { const FString Id = M->Id; Tip += Id == TEXT("muzzle_can") ? 21.f : Id == TEXT("muzzle_brake") ? 7.f : Id == TEXT("muzzle_hider") ? 6.f : 1.f; }
		Rifle->SetRelativeLocation(FVector(-(Tip - 32.f) * 0.5f, 0.f, 0.f));
		return;
	}
	BagOffset = FVector(-106.f, 0.f, -10.f);
	FrameDist = 470.f;

	// the chassis: receiver, lower, grip, trigger guard, skeleton stock, cheek riser, butt, the rail, the bolt
	Box(FVector(0.f, 0.f, 0.f), FVector(32.f, 5.4f, 7.f), TEXT("gun"));
	Box(FVector(-1.f, 0.f, -3.4f), FVector(36.f, 6.4f, 5.f), TEXT("tan"));
	Box(FVector(-12.f, 0.f, -10.f), FVector(4.f, 3.6f, 11.f), TEXT("black"), FRotator(-16.f, 0.f, 0.f));
	Box(FVector(-5.f, 0.f, -7.6f), FVector(8.f, 1.2f, 0.8f), TEXT("black"));
	Box(FVector(-44.f, 0.f, 0.5f), FVector(52.f, 4.f, 3.f), TEXT("tan"));
	Box(FVector(-48.f, 0.f, -8.5f), FVector(40.f, 4.f, 2.6f), TEXT("tan"));
	Box(FVector(-36.f, 0.f, -4.f), FVector(2.6f, 4.f, 10.f), TEXT("tan"), FRotator(-30.f, 0.f, 0.f));
	Box(FVector(-56.f, 0.f, -4.f), FVector(2.6f, 4.f, 10.f), TEXT("tan"), FRotator(30.f, 0.f, 0.f));
	Box(FVector(-48.f, 0.f, 4.6f), FVector(24.f, 3.6f, 3.2f), TEXT("tan"));
	Box(FVector(-71.f, 0.f, -3.5f), FVector(3.f, 5.f, 17.f), TEXT("black"));
	Box(FVector(10.f, 0.f, 4.f), FVector(76.f, 2.2f, 0.8f), TEXT("black"));
	Box(FVector(-4.f, 4.6f, 1.5f), FVector(1.2f, 7.f, 1.2f), TEXT("black"));
	Add(Rifle, R, Sphere, FVector(-4.f, 8.4f, 1.5f), FRotator::ZeroRotator, FVector(2.2f, 2.2f, 2.2f), TEXT("black"));
	// handguard with its slots on the near side
	Box(FVector(33.f, 0.f, 0.3f), FVector(34.f, 6.2f, 6.2f), TEXT("tan"));
	for (int32 i = 0; i < 5; ++i) { Box(FVector(20.f + i * 6.4f, 3.15f, 0.3f), FVector(3.6f, 0.3f, 2.2f), TEXT("black")); Box(FVector(20.f + i * 6.4f, -3.15f, 0.3f), FVector(3.6f, 0.3f, 2.2f), TEXT("black")); }

	// the parts, each at its mount
	const FPart* Barrel = L.Get(ESlot::Barrel);
	const float BarLen = !Barrel ? 45.f : FString(Barrel->Id) == TEXT("barrel_20") ? 35.f : FString(Barrel->Id) == TEXT("barrel_26f") ? 50.f : FString(Barrel->Id) == TEXT("barrel_27h") ? 52.f : 45.f;
	const float BarX0 = 50.f, End = BarX0 + BarLen;
	if (Barrel) { Anchors.Add(int32(ESlot::Barrel), BuildPart(*Barrel, Rifle, R, FVector(BarX0 + BarLen * 0.5f, 0.f, 0.3f), &L)); }
	if (const FPart* M = L.Get(ESlot::Muzzle))
	{
		const FString Id = M->Id;
		const float Half = Id == TEXT("muzzle_can") ? 10.6f : Id == TEXT("muzzle_brake") ? 3.5f : Id == TEXT("muzzle_hider") ? 3.f : 0.4f;
		Anchors.Add(int32(ESlot::Muzzle), BuildPart(*M, Rifle, R, FVector(End + Half, 0.f, 0.3f), &L));
	}
	if (const FPart* O = L.Get(ESlot::Optic))
	{
		Box(FVector(-2.f, 0.f, 5.6f), FVector(2.2f, 4.f, 3.6f), TEXT("black"));
		Box(FVector(11.f, 0.f, 5.6f), FVector(2.2f, 4.f, 3.6f), TEXT("black"));
		Anchors.Add(int32(ESlot::Optic), BuildPart(*O, Rifle, R, FVector(4.f, 0.f, 8.2f), &L));
	}
	if (const FPart* Mg = L.Get(ESlot::Magazine)) { Anchors.Add(int32(ESlot::Magazine), BuildPart(*Mg, Rifle, R, FVector(4.f, 0.f, -5.5f), &L)); }
	if (const FPart* Sp = L.Get(ESlot::Support)) { Anchors.Add(int32(ESlot::Support), BuildPart(*Sp, Rifle, R, FVector(46.f, 0.f, -3.f), &L)); }
	// center the rifle on its own length (butt to the end of the muzzle device) so the camera frames it whatever is on it
	float Tip = End;
	if (const FPart* M = L.Get(ESlot::Muzzle)) { const FString Id = M->Id; Tip += Id == TEXT("muzzle_can") ? 21.f : Id == TEXT("muzzle_brake") ? 7.f : Id == TEXT("muzzle_hider") ? 6.f : 1.f; }
	Rifle->SetRelativeLocation(FVector(-(Tip - 72.5f) * 0.5f, 0.f, 0.f));
}

void AOverwatchLoadoutStudio::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	Key->SetIntensity(CvStudioKey.GetValueOnGameThread());
	Rim->SetIntensity(CvStudioRim.GetValueOnGameThread());
	Fill->SetIntensity(CvStudioFill.GetValueOnGameThread());
	ThumbKey->SetIntensity(CvStudioKey.GetValueOnGameThread() * 0.6f);
	Cam->PostProcessSettings.AutoExposureBias = CvStudioExposure.GetValueOnGameThread();
	ThumbCam->PostProcessSettings.AutoExposureBias = CvStudioExposure.GetValueOnGameThread();

	// idle micro-sway: a slow breath on the rifle
	Rifle->SetRelativeRotation(FRotator(FMath::Sin(Time * 0.5f) * 0.5f, FMath::Sin(Time * 0.31f) * 1.6f, FMath::Sin(Time * 0.23f) * 0.4f));

	// the camera: the whole rifle side-on, or dollied in on the focused slot with the focus racked onto it
	const FVector RifleOff = Rifle->GetRelativeLocation();
	FVector Aim(0.f, 0.f, 0.f), Pos(-10.f, 205.f, 22.f);
	Pos = FVector(0.f, FrameDist, 30.f * FrameDist / 470.f);
	float WantDist = FrameDist, WantStop = 16.f;
	const int32 Forced = CvStudioFocus.GetValueOnGameThread();
	if (const FVector* A = Anchors.Find(Forced >= 0 ? Forced : int32(Focus)))
	{
		Aim = *A + RifleOff;
		Pos = Aim + FVector(-10.f, 170.f, 18.f);
		WantDist = 172.f;
		WantStop = 1.8f;
	}
	const float K = 1.f - FMath::Exp(-DeltaSeconds * 7.f);
	CamPos = CamPos.IsZero() ? Pos : FMath::Lerp(CamPos, Pos, K);
	CamAim = FMath::Lerp(CamAim, Aim, K);
	FocusDist = FMath::Lerp(FocusDist, WantDist, K);
	Fstop = FMath::Lerp(Fstop, WantStop, K);
	Cam->SetRelativeLocation(CamPos);
	Cam->SetRelativeRotation((CamAim - CamPos).Rotation());
	FPostProcessSettings& P = Cam->PostProcessSettings;
	P.bOverride_DepthOfFieldFocalDistance = true; P.DepthOfFieldFocalDistance = FocusDist;
	P.bOverride_DepthOfFieldFstop = true; P.DepthOfFieldFstop = Fstop;
	P.bOverride_DepthOfFieldSensorWidth = true; P.DepthOfFieldSensorWidth = 36.f;

	TickThumbs();
}

bool AOverwatchLoadoutStudio::AnchorUV(ESlot Slot, FVector2D& OutUv) const
{
	const FVector* A = Anchors.Find(int32(Slot));
	if (!A || !MainRT) { return false; }
	// a pinhole projection through the capture camera (horizontal FOV, the target's aspect)
	const FVector W = Rifle->GetComponentTransform().TransformPosition(*A - FVector::ZeroVector);
	const FTransform Cx = Cam->GetComponentTransform();
	const FVector L = Cx.InverseTransformPosition(W);   // x forward, y right, z up
	if (L.X <= 1.f) { return false; }
	const float TanH = FMath::Tan(FMath::DegreesToRadians(Cam->FOVAngle * 0.5f));
	const float Aspect = float(MainRT->SizeX) / float(FMath::Max(MainRT->SizeY, 1));
	const float Nx = (L.Y / L.X) / TanH;
	const float Ny = (L.Z / L.X) / (TanH / Aspect);
	OutUv = FVector2D(0.5f + Nx * 0.5f, 0.5f - Ny * 0.5f);
	return OutUv.X > -0.1 && OutUv.X < 1.1 && OutUv.Y > -0.1 && OutUv.Y < 1.1;
}

void AOverwatchLoadoutStudio::TickThumbs()
{
	const TArray<FPart>& Cat = Catalog();
	if (Time < 10.f) { return; }   // let the code-built paint finish compiling first, or the first parts engrave in the default checker
	if (bThumbPending)
	{
		// imported parts stream their textures in first; engraving the same frame left them white
		if (Time - ThumbBuiltAt < 0.7f) { return; }
		ThumbCam->CaptureScene();
		Engraved.Add(PendingThumb);
		bThumbPending = false;
		return;
	}
	for (UStaticMeshComponent* C : ThumbParts) { if (C) { C->DestroyComponent(); } }
	ThumbParts.Reset();
	while (ThumbNext < Cat.Num())
	{
		const FPart& P = Cat[ThumbNext++];
		if (Thumbs.Contains(P.Id)) { continue; }
		BuildPart(P, ThumbRoot, ThumbParts, FVector::ZeroVector, nullptr);
		if (ThumbParts.Num() == 0) { continue; }   // a "none" part: the tile keeps its line art
		FBox B(ForceInit);
		for (UStaticMeshComponent* C : ThumbParts) { C->UpdateComponentToWorld(); B += C->Bounds.GetBox(); }
		const FVector Center = B.GetCenter();
		const float Radius = FMath::Max(B.GetExtent().Size(), 2.f);
		// far enough for the width (the FOV is horizontal) and for the height of the 16:10 tile: a tall part (the magazine)
		// framed on width alone overfilled the tile top to bottom and read as a black slab
		const float TanH = FMath::Tan(FMath::DegreesToRadians(ThumbCam->FOVAngle * 0.5f)), TanV = TanH * 200.f / 320.f;
		const float Dist = FMath::Max(Radius / TanH, B.GetExtent().Z * 1.35f / TanV) * 1.05f;
		const FVector From = Center + FVector(-0.55f, 0.75f, 0.38f).GetSafeNormal() * Dist;   // a 3/4 view from the near side, a little above
		ThumbCam->SetWorldLocationAndRotation(From, (Center - From).Rotation());
		// a dark card behind the part, so black parts still read against it
		const FVector Back = Center + (Center - From).GetSafeNormal() * Radius * 2.5f;
		UStaticMeshComponent* Card = Add(ThumbRoot, ThumbParts, Cube, ThumbRoot->GetComponentTransform().InverseTransformPosition(Back), (Center - From).Rotation(), FVector(1.f, Radius * 12.f, Radius * 12.f), TEXT("card"));
		Card->CastShadow = false;
		UTextureRenderTarget2D* RT = MakeRT(this, 320, 200);
		ThumbCam->TextureTarget = RT;
		Thumbs.Add(P.Id, RT);
		PendingThumb = P.Id;
		for (UStaticMeshComponent* C : ThumbParts) { if (C) { C->PrestreamTextures(3.f, true); } }
		ThumbBuiltAt = Time;
		bThumbPending = true;
		return;
	}
}

// the editor bake (TheRangeBake.cpp) reaches the builder here
UMaterialInterface* TheRangeBake_OwStudioPaint() { return StudioMaster(); }
