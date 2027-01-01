#include "RollOpp.h"

#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodyInstance.h"
#include "TheRange.h"
#include "EngineUtils.h"

#include "OverwatchDummy.h"
#include "RollGore.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/SceneComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	TAutoConsoleVariable<int32> CvOppHitMax(TEXT("roll.OppHitMax"), 0, TEXT("Test: an opp stops taking wounds once it has N, and never dies (a hit-but-standing target for rivulet frames). 0 = off."));
TAutoConsoleVariable<float> CvGore(TEXT("roll.Gore"), 1.f, TEXT("Blood amount (0 = none)."));
	TAutoConsoleVariable<int32> CvOppCount(TEXT("roll.OppCount"), 30, TEXT("Opps posted along the route, passenger side first."));
	TAutoConsoleVariable<float> CvHeat(TEXT("roll.Heat"), 1.f, TEXT("Scales how fast the block wakes up and how well it shoots back."));
	TAutoConsoleVariable<float> CvArmed(TEXT("roll.Armed"), 0.5f, TEXT("Fraction of the crew carrying."));
	TAutoConsoleVariable<float> CvOppAccuracy(TEXT("roll.OppAccuracy"), 1.f, TEXT("Return-fire accuracy scale."));
	TAutoConsoleVariable<float> CvForceChase(TEXT("roll.ForceChase"), 0.f, TEXT("Test: seconds after start to pull a chaser regardless of heat (0 = off)."));
	TAutoConsoleVariable<int32> CvChasers(TEXT("roll.Chasers"), 0, TEXT("Cars that pull out after you once the block is hot (0 = none)."));
	TAutoConsoleVariable<int32> CvOppSeed(TEXT("roll.OppSeed"), 0, TEXT("0 = different crew every ride."));

	const TCHAR* const MannyPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	const TCHAR* const QuinnPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple");
	const TCHAR* const PhysPath = TEXT("/Game/Characters/Mannequins/Rigs/PA_Mannequin.PA_Mannequin");
	const TCHAR* const IdlePath = TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle");
	const TCHAR* const JogPath = TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd.MF_Unarmed_Jog_Fwd");
	const TCHAR* const AimPath = TEXT("/Game/Characters/Mannequins/Anims/Pistol/MF_Pistol_Idle_ADS.MF_Pistol_Idle_ADS");

	// Blood pool: one flat box per splat, recycled oldest first.
	TArray<TWeakObjectPtr<UStaticMeshComponent>> BloodPool;
	int32 BloodNext = 0;
	constexpr int32 BloodCap = 300;

	float RegionDamage(const FName& Bone, int32 Caliber)
	{
		const FString B = Bone.ToString();
		const float Cal = Caliber == 3 ? 2.2f : (Caliber >= 2 ? 1.6f : 1.f);
		if (B.Contains(TEXT("head")) || B.Contains(TEXT("neck"))) { return 100.f; }
		if (B.Contains(TEXT("spine")) || B.Contains(TEXT("pelvis")) || B.Contains(TEXT("clavicle"))) { return 45.f * Cal; }
		if (B.Contains(TEXT("thigh"))) { return 30.f * Cal; }
		return 18.f * Cal; // arms, calves, hands, feet
	}
}

ARollOpp::ARollOpp()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f)); // mannequin faces +Y in mesh space
	Mesh->SetCollisionProfileName(TEXT("Ragdoll"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->bEnablePhysicsOnDedicatedServer = false;
}

UStaticMeshComponent* ARollOpp::Attach(const TCHAR* Name, const FName& Bone, const FVector& Offset, const FRotator& Rot, const FVector& Size, const FLinearColor& Color)
{
	UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this, Name);
	Part->SetStaticMesh(CubeMesh);
	Part->SetupAttachment(Mesh, Bone);
	Part->SetRelativeLocationAndRotation(Offset, Rot);
	Part->SetRelativeScale3D(Size / 100.f);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetCastShadow(true);
	// One paint per colour across every opp on the block: thirty dressed bodies would otherwise be two thousand materials.
	static TMap<uint32, TWeakObjectPtr<UMaterialInstanceDynamic>> Shared;
	const uint32 Key = Color.ToFColor(false).ToPackedARGB();
	UMaterialInstanceDynamic* Paint = Shared.Contains(Key) ? Shared[Key].Get() : nullptr;
	if (!Paint)
	{
		Paint = UMaterialInstanceDynamic::Create(TheRangeSurfaceMaterial(BaseMaterial), GetTransientPackage());
		Paint->SetVectorParameterValue(TEXT("Color"), Color);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), Color);
		Shared.Add(Key, Paint);
	}
	Paints.Add(Paint);
	Part->SetMaterial(0, Paint);
	Part->RegisterComponent();
	Wear.Add(Part);
	return Part;
}

void ARollOpp::Build(int32 Seed, UStaticMesh* Cube, UMaterialInterface* Material)
{
	Rand.Initialize(Seed);
	CubeMesh = Cube;
	BaseMaterial = Material;

	// Base body: two mannequins, then stretched so nobody is the same height or build.
	const bool bQuinn = Rand.FRand() < 0.35f;
	USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, bQuinn ? QuinnPath : MannyPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UPhysicsAsset* Phys = Body ? LoadObject<UPhysicsAsset>(nullptr, PhysPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (!Body)
	{
		// No mannequin in this copy (it isn't shipped: FETCH_ASSETS.md). The code-built range dummy stands in, same bone names.
		Body = OverwatchDummy::Body();
		Phys = OverwatchDummy::Physics();
	}
	if (!Body)
	{
		UE_LOG(LogTheRange, Error, TEXT("ROLL opp: no mannequin at %s and no range dummy"), MannyPath);
		return;
	}
	Mesh->SetSkeletalMesh(Body);
	if (Phys) { Mesh->SetPhysicsAsset(Phys, true); }
	const float Height = Rand.FRandRange(0.92f, 1.08f);
	const float Build = Rand.FRandRange(0.94f, 1.1f);
	BodyScale = FVector(Build, Build, Height);
	Mesh->SetRelativeScale3D(BodyScale);

	// Skin and clothes through the toon surface: slot 0 is the body suit, slot 1 the trim on these meshes. Hoodie + pants.
	const FLinearColor Skins[] = { TheRangeColor(232, 190, 160), TheRangeColor(198, 150, 115), TheRangeColor(160, 110, 80), TheRangeColor(120, 80, 55), TheRangeColor(80, 52, 38), TheRangeColor(214, 172, 130) };
	const FLinearColor Cloth[] = { TheRangeColor(20, 20, 22), TheRangeColor(60, 60, 64), TheRangeColor(28, 34, 60), TheRangeColor(96, 24, 30), TheRangeColor(70, 80, 50), TheRangeColor(220, 220, 215), TheRangeColor(110, 60, 140), TheRangeColor(200, 90, 30) };
	const FLinearColor Skin = Skins[Rand.RandRange(0, UE_ARRAY_COUNT(Skins) - 1)];
	const FLinearColor Top = Cloth[Rand.RandRange(0, UE_ARRAY_COUNT(Cloth) - 1)];
	const FLinearColor Pants = Cloth[Rand.RandRange(0, 4)];
	UMaterialInterface* WoundParent = RollGore::FlatParent();   // toon + the wound array (M_RollWoundFlat), or null: the old flat paint
	TArray<UMaterialInstanceDynamic*> SkinMids;
	for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
	{
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(WoundParent ? WoundParent : TheRangeSurfaceMaterial(BaseMaterial), this);
		const FLinearColor C = Slot == 0 ? Pants : Top;
		Paint->SetVectorParameterValue(TEXT("Color"), C);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), C);
		Paints.Add(Paint);
		Mesh->SetMaterial(Slot, Paint);
		SkinMids.Add(Paint);
	}
	if (WoundParent)
	{
		// The mannequin is a coarse mesh: wounds are drawn 2.2x so a dent spans more than one vertex.
		GetWoundBuffer(true)->SetSkin(SkinMids, 2.2f);
	}
	// Worn on the bones. Everything is placed off the reference skeleton in mesh space (cm, before the body scale, which the
	// bones carry), so it fits whatever height and build this one rolled.
	const FLinearColor MaskColor = Rand.FRand() < 0.6f ? TheRangeColor(18, 18, 20) : Cloth[Rand.RandRange(0, UE_ARRAY_COUNT(Cloth) - 1)];
	const FReferenceSkeleton& Ref = Body->GetRefSkeleton();
	auto RefCS = [&Ref](const TCHAR* Name, FTransform& Out) -> bool
	{
		int32 I = Ref.FindBoneIndex(Name);
		if (I == INDEX_NONE) { return false; }
		FTransform T = Ref.GetRefBonePose()[I];
		for (int32 P = Ref.GetParentIndex(I); P != INDEX_NONE; P = Ref.GetParentIndex(P)) { T = T * Ref.GetRefBonePose()[P]; }
		Out = T;
		return true;
	};
	auto Loc = [&RefCS](const TCHAR* Name) { FTransform T; return RefCS(Name, T) ? T.GetLocation() : FVector::ZeroVector; };
	UStaticMesh* CylMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	// Piece in mesh space -> child of a bone, relative transform from the ref pose.
	auto Piece = [this, &RefCS](const TCHAR* Name, UStaticMesh* Shape, const TCHAR* Bone, const FTransform& CS, const FLinearColor& Color) -> UStaticMeshComponent*
	{
		FTransform BoneCS;
		if (!Shape || !RefCS(Bone, BoneCS)) { return nullptr; }
		UStaticMeshComponent* Part = Attach(Name, Bone, FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.f), Color);
		Part->SetStaticMesh(Shape);
		Part->SetRelativeTransform(CS.GetRelativeTransform(BoneCS));
		return Part;
	};
	auto Tube = [&](const TCHAR* Name, const TCHAR* BoneA, const TCHAR* BoneB, float Radius, const FLinearColor& Color, float Extend = 0.f)
	{
		const FVector A = Loc(BoneA), B = Loc(BoneB);
		FVector Axis = B - A;
		const float L = Axis.Size();
		if (L < 1.f) { return; }
		Axis /= L;
		const FTransform CS(FRotationMatrix::MakeFromZ(Axis).ToQuat(), (A + B) * 0.5f + Axis * Extend * 0.5f, FVector(Radius * 2.f, Radius * 2.f, L + Extend) / 100.f);
		Piece(Name, CylMesh, BoneA, CS, Color);
	};
	auto Blob = [&](const TCHAR* Name, UStaticMesh* Shape, const TCHAR* Bone, const FVector& Centre, const FQuat& Q, const FVector& Size, const FLinearColor& Color)
	{
		Piece(Name, Shape, Bone, FTransform(Q, Centre, Size / 100.f), Color);
	};
	// Body frame in mesh space: forward from the feet (ball bones are at the toes), up is up.
	FVector Fwd = Loc(TEXT("ball_l")) - Loc(TEXT("foot_l"));
	Fwd.Z = 0.f;
	Fwd = Fwd.IsNearlyZero() ? FVector(0.f, 1.f, 0.f) : Fwd.GetSafeNormal();
	const FVector UpV(0.f, 0.f, 1.f);
	const FVector RightV = FVector::CrossProduct(UpV, Fwd).GetSafeNormal();
	const FQuat BodyQ = FRotationMatrix::MakeFromXZ(Fwd, UpV).ToQuat();
	const FVector S2 = Loc(TEXT("spine_02")), S3 = Loc(TEXT("spine_03")), S4 = Loc(TEXT("spine_04")), S5 = Loc(TEXT("spine_05"));
	const FVector Neck = Loc(TEXT("neck_01")), Pelvis = Loc(TEXT("pelvis"));
	const float Shoulders = (Loc(TEXT("upperarm_r")) - Loc(TEXT("upperarm_l"))).Size();
	const float Baggy = Rand.FRandRange(0.9f, 1.25f);

	// Hoodie: chest, belly, hem, shoulder caps, kangaroo pocket, hood down the back.
	const FLinearColor TopDark = Top * 0.82f;
	Blob(TEXT("HoodieChest"), CubeMesh, TEXT("spine_04"), FMath::Lerp(S4, S5, 0.4f) + Fwd * 1.5f, BodyQ, FVector(29.f, Shoulders * 1.02f, 24.f) * FVector(Baggy, 1.f, 1.f), Top);
	Blob(TEXT("HoodieBelly"), CubeMesh, TEXT("spine_03"), S3 + Fwd * 1.f, BodyQ, FVector(28.f * Baggy, Shoulders * 0.96f, 20.f), Top);
	Blob(TEXT("HoodieHem"), CubeMesh, TEXT("spine_02"), FMath::Lerp(S2, Pelvis, 0.35f) + Fwd * 0.5f, BodyQ, FVector(29.f * Baggy, Shoulders * 0.98f, 18.f), Top);
	Blob(TEXT("Pocket"), CubeMesh, TEXT("spine_02"), S2 + Fwd * (14.f * Baggy), BodyQ, FVector(3.f, Shoulders * 0.55f, 13.f), TopDark);
	Blob(TEXT("ShoulderL"), SphereMesh, TEXT("clavicle_l"), Loc(TEXT("upperarm_l")) + UpV * 1.f, BodyQ, FVector(19.f, 19.f, 18.f), Top);
	Blob(TEXT("ShoulderR"), SphereMesh, TEXT("clavicle_r"), Loc(TEXT("upperarm_r")) + UpV * 1.f, BodyQ, FVector(19.f, 19.f, 18.f), Top);
	// Sleeves and cuffs.
	Tube(TEXT("SleeveUL"), TEXT("upperarm_l"), TEXT("lowerarm_l"), 6.2f * Baggy, Top, 4.f);
	Tube(TEXT("SleeveUR"), TEXT("upperarm_r"), TEXT("lowerarm_r"), 6.2f * Baggy, Top, 4.f);
	Tube(TEXT("SleeveLL"), TEXT("lowerarm_l"), TEXT("hand_l"), 5.2f * Baggy, Top, -2.f);
	Tube(TEXT("SleeveLR"), TEXT("lowerarm_r"), TEXT("hand_r"), 5.2f * Baggy, Top, -2.f);
	Blob(TEXT("CuffL"), SphereMesh, TEXT("lowerarm_l"), FMath::Lerp(Loc(TEXT("hand_l")), Loc(TEXT("lowerarm_l")), 0.12f), BodyQ, FVector(11.f, 11.f, 11.f), TopDark);
	Blob(TEXT("CuffR"), SphereMesh, TEXT("lowerarm_r"), FMath::Lerp(Loc(TEXT("hand_r")), Loc(TEXT("lowerarm_r")), 0.12f), BodyQ, FVector(11.f, 11.f, 11.f), TopDark);
	// Pants: waistband, legs.
	Blob(TEXT("Waist"), CubeMesh, TEXT("pelvis"), Pelvis + UpV * 2.f, BodyQ, FVector(26.f * Baggy, Shoulders * 0.88f, 14.f), Pants);
	Tube(TEXT("LegUL"), TEXT("thigh_l"), TEXT("calf_l"), 8.4f * Baggy, Pants, 6.f);
	Tube(TEXT("LegUR"), TEXT("thigh_r"), TEXT("calf_r"), 8.4f * Baggy, Pants, 6.f);
	Tube(TEXT("LegLL"), TEXT("calf_l"), TEXT("foot_l"), 7.0f * Baggy, Pants, -4.f);
	Tube(TEXT("LegLR"), TEXT("calf_r"), TEXT("foot_r"), 7.0f * Baggy, Pants, -4.f);
	// Sneakers: upper, sole, a stripe.
	const FLinearColor ShoeColors[] = { TheRangeColor(240, 240, 235), TheRangeColor(24, 24, 26), TheRangeColor(200, 40, 40), TheRangeColor(120, 120, 125), TheRangeColor(30, 50, 120) };
	const FLinearColor Shoe = ShoeColors[Rand.RandRange(0, UE_ARRAY_COUNT(ShoeColors) - 1)];
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TCHAR* Foot = Side == 0 ? TEXT("foot_l") : TEXT("foot_r");
		const FVector F = Loc(Foot);
		const FVector C = F + Fwd * 9.f - UpV * 4.f;
		Blob(Side == 0 ? TEXT("ShoeL") : TEXT("ShoeR"), CubeMesh, Foot, C, BodyQ, FVector(29.f, 12.f, 9.f), Shoe);
		Blob(Side == 0 ? TEXT("SoleL") : TEXT("SoleR"), CubeMesh, Foot, C - UpV * 5.5f, BodyQ, FVector(30.f, 13.f, 3.f), TheRangeColor(235, 232, 220));
		Blob(Side == 0 ? TEXT("StripeL") : TEXT("StripeR"), CubeMesh, Foot, C + RightV * (Side == 0 ? -6.2f : 6.2f), BodyQ, FVector(14.f, 0.6f, 4.f), Shoe == ShoeColors[0] ? TheRangeColor(30, 30, 30) : TheRangeColor(240, 240, 235));
	}
	// Head: a mask always, and something on top (hood up, cap, beanie, durag, or nothing).
	const int32 MaskKind = Rand.RandRange(0, 2);
	if (MaskKind == 0)      { Attach(TEXT("SkiMask"), TEXT("head"), FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(21.f, 20.f, 24.f), MaskColor); }
	else if (MaskKind == 1) { Attach(TEXT("Bandana"), TEXT("head"), FVector(-2.f, 6.f, 0.f), FRotator::ZeroRotator, FVector(14.f, 12.f, 21.f), MaskColor); }
	else                    { Attach(TEXT("Gaiter"), TEXT("head"), FVector(-3.f, 4.f, 0.f), FRotator::ZeroRotator, FVector(16.f, 14.f, 22.f), MaskColor); }
	if (MaskKind != 0)      { Attach(TEXT("Face"), TEXT("head"), FVector(2.f, 4.f, 0.f), FRotator::ZeroRotator, FVector(12.f, 8.f, 16.f), Skin); }
	const FVector Head = Loc(TEXT("head"));
	const int32 HatKind = Rand.RandRange(0, 4);
	if (HatKind == 0)
	{
		Attach(TEXT("Hood"), TEXT("head"), FVector(-4.f, -2.f, 0.f), FRotator::ZeroRotator, FVector(24.f, 24.f, 26.f), Top);
	}
	else
	{
		Blob(TEXT("HoodDown"), CubeMesh, TEXT("spine_05"), Neck - Fwd * 9.f + UpV * 3.f, BodyQ, FVector(10.f, 22.f, 13.f), TopDark);
		const FLinearColor HatColor = Rand.FRand() < 0.5f ? TheRangeColor(20, 20, 22) : Cloth[Rand.RandRange(0, UE_ARRAY_COUNT(Cloth) - 1)];
		if (HatKind == 1)
		{
			Blob(TEXT("Cap"), CubeMesh, TEXT("head"), Head + UpV * 15.f + Fwd * 1.f, BodyQ, FVector(19.f, 20.f, 8.f), HatColor);
			Blob(TEXT("Brim"), CubeMesh, TEXT("head"), Head + UpV * 12.f + Fwd * 13.f, FQuat(RightV, FMath::DegreesToRadians(-8.f)) * BodyQ, FVector(10.f, 17.f, 1.6f), HatColor);
		}
		else if (HatKind == 2)
		{
			Blob(TEXT("Beanie"), SphereMesh, TEXT("head"), Head + UpV * 12.f - Fwd * 1.f, BodyQ, FVector(21.f, 22.f, 20.f), HatColor);
		}
		else if (HatKind == 3)
		{
			Blob(TEXT("Durag"), SphereMesh, TEXT("head"), Head + UpV * 11.f - Fwd * 1.5f, BodyQ, FVector(20.f, 21.f, 17.f), HatColor);
			Blob(TEXT("DuragTail"), CubeMesh, TEXT("head"), Head - Fwd * 10.f + UpV * 2.f, FQuat(RightV, FMath::DegreesToRadians(25.f)) * BodyQ, FVector(3.f, 6.f, 22.f), HatColor);
		}
	}
	// A chain, some of them.
	if (Rand.FRand() < 0.4f)
	{
		const FLinearColor Gold = Rand.FRand() < 0.7f ? TheRangeColor(214, 176, 70) : TheRangeColor(220, 220, 225);
		const FVector Top0 = Neck + Fwd * 9.f - UpV * 2.f;
		const FVector Bottom = FMath::Lerp(S5, S4, 0.5f) + Fwd * 15.f;
		for (int32 I = 0; I < 9; ++I)
		{
			const float A = float(I) / 8.f;
			const float Side = (A - 0.5f) * 2.f;                 // -1..1 across the chest
			const FVector P = FMath::Lerp(Top0, Bottom, 1.f - FMath::Abs(Side)) + RightV * Side * 8.f;
			Blob(*FString::Printf(TEXT("Chain%d"), I), SphereMesh, TEXT("spine_05"), P, BodyQ, FVector(1.9f), Gold);
		}
	}
	Attach(TEXT("HandL"), TEXT("hand_l"), FVector(-4.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(9.f, 5.f, 10.f), Skin);
	Attach(TEXT("HandR"), TEXT("hand_r"), FVector(4.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(9.f, 5.f, 10.f), Skin);
	// Some of them are on their phones; it goes in the pocket when things start.
	if (Rand.FRand() < 0.35f)
	{
		Phone = Attach(TEXT("Phone"), TEXT("hand_l"), FVector(-6.f, 2.f, 2.f), FRotator(0.f, 0.f, 70.f), FVector(7.f, 0.8f, 14.f), TheRangeColor(20, 20, 24));
		Attach(TEXT("PhoneScreen"), TEXT("hand_l"), FVector(-6.f, 2.6f, 2.f), FRotator(0.f, 0.f, 70.f), FVector(6.f, 0.3f, 12.f), TheRangeColor(190, 210, 240));
	}
	bArmed = Rand.FRand() < CvArmed.GetValueOnGameThread();
	if (bArmed)
	{
		// A pistol in the right hand: slide, frame, grip. Hidden until they pull it.
		Pistol = Attach(TEXT("OppPistol"), TEXT("hand_r"), FVector(4.f, 9.f, -1.f), FRotator(0.f, 90.f, 0.f), FVector(16.f, 2.6f, 2.6f), TheRangeColor(30, 30, 34));
		Pistol->SetVisibility(false);
	}
	for (UStaticMeshComponent* Part : Wear) { TheRangeInkId(Part); }
	TheRangeInkId(Mesh);
}

void ARollOpp::SetJog(bool bJog)
{
	if (bJog == bJogging) { return; }
	bJogging = bJog;
	UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, bJog ? JogPath : (Mode == EState::Firing && bArmed ? AimPath : IdlePath));
	if (!Clip) { return; }
	Mesh->PlayAnimation(Clip, true);
	Mesh->SetPlayRate(bJog ? Rand.FRandRange(1.0f, 1.2f) : Rand.FRandRange(0.85f, 1.15f));
	Mesh->SetPosition(Rand.FRandRange(0.f, Clip->GetPlayLength()));
}

void ARollOpp::FireAt(AActor* Car, float Heat)
{
	if (!Car || !bArmed) { return; }
	const FVector Muzzle = Mesh->GetBoneLocation(TEXT("hand_r")) + FVector(0.f, 0.f, 5.f);
	const FVector Target = Car->GetActorLocation() + FVector(0.f, 0.f, 95.f) + FVector(Rand.FRandRange(-60.f, 60.f), Rand.FRandRange(-60.f, 60.f), Rand.FRandRange(-20.f, 25.f));
	// Accuracy: bad at first, better the longer the car hangs around. Spread in degrees.
	const float Spread = FMath::Lerp(9.f, 2.f, FMath::Clamp(Heat, 0.f, 1.f)) / FMath::Max(CvOppAccuracy.GetValueOnGameThread(), 0.1f);
	FRotator Aim = (Target - Muzzle).Rotation();
	Aim.Pitch += Rand.FRandRange(-Spread, Spread);
	Aim.Yaw += Rand.FRandRange(-Spread, Spread);
	const FVector Dir = Aim.Vector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollOppShot), false, this);
	FHitResult Hit;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Muzzle, Muzzle + Dir * 6000.f, ECC_Visibility, Params);
	if (bHit && Hit.GetActor() == Car)
	{
		const bool bGlass = Hit.ImpactPoint.Z > Car->GetActorLocation().Z + 70.f;
		for (TActorIterator<ARollHeat> It(GetWorld()); It; ++It) { It->OnCarHit(Muzzle, Hit.ImpactPoint, bGlass); break; }
	}
	// Muzzle pop: a brief light at the hand.
	FlashAt = GetWorld()->GetTimeSeconds();
	// Sound: their pistol, far side of the glass.
	for (TActorIterator<ARollHeat> It(GetWorld()); It; ++It) { It->ShotsRecent += 1.f; break; }
}

void ARollOpp::TickBehavior(float Dt, AActor* Car, float Heat, float CarSpeed)
{
	if (bDead || !Car) { return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const FVector Me = GetActorLocation();
	const FVector CarPos = Car->GetActorLocation();
	const float Dist = FVector::Dist2D(Me, CarPos);
	const float H = CvHeat.GetValueOnGameThread();
	switch (Mode)
	{
	case EState::Posted:
		// Wake on heat (shots fired nearby) or a car creeping past slow and close.
		if ((Heat > 0.05f && Dist < 3500.f) || (Dist < 900.f && CarSpeed < 7.f * 44.7f && Rand.FRand() < Dt * 0.6f * H))
		{
			Mode = EState::Alert; StateAt = Now + Rand.FRandRange(0.2f, 0.9f) / H;
			PostSpot = Me;
		}
		break;
	case EState::Alert:
		if (Now > StateAt)
		{
			// Cover: straight away from the street, 5-9 m, at a random angle off the back. The lot geometry is cover enough.
			// The runner does the opposite: he comes at the car.
			const FVector Away = (Me - CarPos).GetSafeNormal2D();
			const FRotator Spin(0.f, Rand.FRandRange(-40.f, 40.f), 0.f);
			CoverSpot = bRunner ? CarPos : Me + Spin.RotateVector(Away) * Rand.FRandRange(500.f, 900.f);
			Mode = EState::Running; StateAt = Now + (bRunner ? 14.f : 6.f);
			SetJog(true);
			if (Pistol) { Pistol->SetVisibility(true); }
			for (UStaticMeshComponent* W : Wear) { if (W && W->GetName().StartsWith(TEXT("Phone"))) { W->SetVisibility(false); } }
		}
		break;
	case EState::Running:
	{
		if (bRunner) { CoverSpot = CarPos; }
		const FVector To = CoverSpot - Me;
		const float D = To.Size2D();
		if ((bRunner && D < 700.f && Rand.FRand() < Dt * 2.f) || (!bRunner && D < 40.f) || Now > StateAt)
		{
			Mode = bArmed ? EState::Firing : EState::Cover; StateAt = Now;
			NextShot = Now + Rand.FRandRange(0.4f, 1.4f) / H;
			SetJog(false);
			// Face the street.
			SetActorRotation(FRotator(0.f, (CarPos - Me).Rotation().Yaw, 0.f));
			break;
		}
		const FVector Step = To.GetSafeNormal2D() * FMath::Min(D, (bRunner ? 470.f : 380.f) * Dt);
		// Stay on the ground: trace down for the floor under the next step.
		FVector Next = Me + Step;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RollOppWalk), false, this);
		FHitResult Floor;
		if (GetWorld()->LineTraceSingleByChannel(Floor, Next + FVector(0.f, 0.f, 120.f), Next - FVector(0.f, 0.f, 120.f), ECC_Visibility, Params)) { Next.Z = Floor.ImpactPoint.Z + 2.f; }
		FHitResult Wall;
		if (GetWorld()->LineTraceSingleByChannel(Wall, Me + FVector(0.f, 0.f, 60.f), Next + FVector(0.f, 0.f, 60.f) + Step.GetSafeNormal() * 30.f, ECC_Visibility, Params))
		{
			// Something in the way: that is the cover, stop here.
			Mode = bArmed ? EState::Firing : EState::Cover; StateAt = Now; NextShot = Now + Rand.FRandRange(0.4f, 1.4f) / H; SetJog(false);
			SetActorRotation(FRotator(0.f, (CarPos - Me).Rotation().Yaw, 0.f));
			break;
		}
		SetActorLocationAndRotation(Next, FRotator(0.f, Step.Rotation().Yaw, 0.f));
		break;
	}
	case EState::Cover:
		// Unarmed: stays put, turns to watch the car.
		SetActorRotation(FRotator(0.f, (CarPos - Me).Rotation().Yaw, 0.f));
		break;
	case EState::Firing:
		SetActorRotation(FRotator(0.f, (CarPos - Me).Rotation().Yaw, 0.f));
		if (bRunner && Dist > 1600.f && Dist < 6000.f && Now - StateAt > 2.f)
		{
			Mode = EState::Running; StateAt = Now + 14.f; SetJog(true);
			break;
		}
		if (Dist < 4500.f && Now >= NextShot)
		{
			FireAt(Car, Heat);
			NextShot = Now + Rand.FRandRange(0.5f, 1.6f) / FMath::Max(H, 0.1f);
		}
		break;
	}
	if (Pistol && FlashAt > 0.f && Now - FlashAt < 0.06f) { Pistol->SetRelativeScale3D(FVector(0.2f, 0.05f, 0.05f)); }
	else if (Pistol) { Pistol->SetRelativeScale3D(FVector(0.16f, 0.026f, 0.026f)); }
}

// ---------------------------------------------------------------- heat

ARollHeat::ARollHeat()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ARollHeat::OnShotFired()
{
	Heat = FMath::Min(Heat + 0.06f * CvHeat.GetValueOnGameThread(), 1.f);
	++Shots;
}

void ARollHeat::EndPlay(const EEndPlayReason::Type Reason)
{
	WriteLedger(TEXT("end"));
	Super::EndPlay(Reason);
}

void ARollHeat::WriteLedger(const TCHAR* Why)
{
	// The ride's numbers, one JSON line per ride (and one when the rider goes down), so a session can be read back later.
	const FString Line = FString::Printf(TEXT("{\"when\":\"%s\",\"why\":\"%s\",\"seconds\":%.0f,\"shots\":%d,\"hits\":%d,\"kills\":%d,\"rider_hits\":%d,\"rider_deaths\":%d,\"peak_heat\":%.2f}\n"),
		*FDateTime::Now().ToIso8601(), Why, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f, Shots, Hits, Kills, RiderHits, RiderDeaths, PeakHeat);
	FFileHelper::SaveStringToFile(Line, *(FPaths::ProjectSavedDir() / TEXT("roll_results.jsonl")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	UE_LOG(LogTheRange, Display, TEXT("ROLL results: %s"), *Line.TrimEnd());
}

void ARollHeat::OnCarHit(const FVector& From, const FVector& At, bool bWindshield)
{
	++HitsTaken;
	LastHitAt = GetWorld()->GetTimeSeconds();
	LastHitDir = (At - From).GetSafeNormal();
	(void)bWindshield;   // no player car in The Range
}

void ARollHeat::Tick(float Dt)
{
	Super::Tick(Dt);
	// Heat cools slowly when nothing is happening; opps all tick off this one actor so the mode stays simple.
	Heat = FMath::Max(Heat - Dt * 0.015f, 0.f);
	ShotsRecent = FMath::Max(ShotsRecent - Dt * 2.f, 0.f);
	// The Range has no player car, so ROLL's heat/chase loop has nothing to drive; opps stay in their idle.
}

void ARollOpp::BeginPlay()
{
	Super::BeginPlay();
	BornAt = GetWorld()->GetTimeSeconds();
	if (!Mesh->GetSkeletalMeshAsset()) { return; }
	// Idle on a single node, started at a random phase and rate so a row of them never moves in step.
	if (UAnimSequence* Idle = LoadObject<UAnimSequence>(nullptr, IdlePath))
	{
		Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		Mesh->PlayAnimation(Idle, true);
		Mesh->SetPlayRate(Rand.FRandRange(0.85f, 1.15f));
		Mesh->SetPosition(Rand.FRandRange(0.f, Idle->GetPlayLength()));
	}
	// Live bodies are animation only: kinematic physics bodies take the hits, nothing simulates until a kill.
	Mesh->SetAllBodiesSimulatePhysics(false);
	Mesh->SetAllBodiesPhysicsBlendWeight(0.f);
	Mesh->AddRelativeLocation(FVector(0.f, 0.f, 2.f)); // feet clear of the ground, so the ragdoll doesn't start in it
	// Weight: the physics asset's bodies are light. Scale them to a man (80 kg, more for a big build) and damp them so a
	// body folds and stays down instead of bouncing.
	const float Mass = Mesh->GetMass();
	const float Want = 80.f * BodyScale.X * BodyScale.Y * BodyScale.Z;
	if (Mass > 1.f) { Mesh->SetAllMassScale(Want / Mass); }
	for (FBodyInstance* B : Mesh->Bodies)
	{
		if (!B) { continue; }
		B->LinearDamping = 0.7f;
		B->AngularDamping = 4.f;
		B->UpdateDampingProperties();
		B->PositionSolverIterationCount = 12;
		B->VelocitySolverIterationCount = 4;
	}
	UE_LOG(LogTheRange, Verbose, TEXT("ROLL opp mass %.0f kg -> %.0f"), Mass, Want);
}

URollWoundBuffer* ARollOpp::GetWoundBuffer(bool bCreate)
{
	if (!WoundBuf && bCreate)
	{
		WoundBuf = NewObject<URollWoundBuffer>(this, TEXT("WoundBuffer"));
		WoundBuf->RegisterComponent();
	}
	return WoundBuf;
}

bool ARollOpp::TakeHit(const FHitResult& Hit, const FVector& Dir, int32 Caliber, float Damage)
{
	if (bDead) { Mesh->AddImpulseAtLocation(Dir * (Caliber == 3 ? 1500.f : (Caliber >= 2 ? 900.f : 500.f)), Hit.ImpactPoint, Hit.BoneName); return false; }
	const int32 HitMax = CvOppHitMax.GetValueOnGameThread();
	if (HitMax > 0 && WoundBuf && WoundBuf->Num() >= HitMax) { return false; }
	const float Dmg = Damage >= 0.f ? Damage : RegionDamage(Hit.BoneName, Caliber);
	Health -= Dmg;
	if (HitMax > 0) { Health = FMath::Max(Health, 1.f); }
	for (TActorIterator<ARollHeat> It(GetWorld()); It; ++It) { It->Heat = FMath::Min(It->Heat + 0.15f, 1.f); ++It->Hits; if (Health <= 0.f) { ++It->Kills; } break; }
	const float Now = GetWorld()->GetTimeSeconds();
	// Blood: a splat on whatever is behind, a spit at the wound.
	const float Gore = CvGore.GetValueOnGameThread();
	if (Gore > 0.f)
	{
		if (!(WoundBuf && WoundBuf->HasSkin())) // a deforming wound skin draws its own entry; the flat splat would float over the dent
		{
			if (UStaticMeshComponent* Wound = SpawnBlood(GetWorld(), Hit.ImpactPoint, -Dir, 6.f * Gore, CubeMesh, BaseMaterial))
			{
				Wound->AttachToComponent(Mesh, FAttachmentTransformRules::KeepWorldTransform, Hit.BoneName); // rides the body
			}
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RollBlood), false, this);
		FHitResult Wall;
		if (GetWorld()->LineTraceSingleByChannel(Wall, Hit.ImpactPoint + Dir * 10.f, Hit.ImpactPoint + Dir * 350.f, ECC_Visibility, Params))
		{
			for (int32 I = 0; I < 2 + Caliber; ++I)
			{
				const FVector Jit = FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f)) * (8.f + Caliber * 6.f);
				SpawnBlood(GetWorld(), Wall.ImpactPoint + Jit, Wall.ImpactNormal, Rand.FRandRange(4.f, 12.f + Caliber * 5.f) * Gore, CubeMesh, BaseMaterial);
			}
		}
	}
	if (Gore > 0.f) { SpatterFloor(Hit.ImpactPoint, Dir, Caliber, Health <= 0.f); }
	if (Health <= 0.f)
	{
		BeginReact(Hit, Dir, Caliber, true);
		Die(Dir, Hit.BoneName, Caliber == 3 ? 1500.f : (Caliber >= 2 ? 900.f : 500.f));
		return true;
	}
	// Flinch: the hit limb (or the upper body on a torso hit) goes physical for a moment under the idle, takes the shove,
	// and blends back. The idle never stops, so there is nothing to snap back to.
	const FString B = Hit.BoneName.ToString();
	FName From = Hit.BoneName;
	if (B.Contains(TEXT("pelvis")) || B.Contains(TEXT("spine_01"))) { From = TEXT("spine_02"); }
	else if (B.Contains(TEXT("thigh"))) { From = B.Contains(TEXT("_l")) ? TEXT("thigh_l") : TEXT("thigh_r"); } // the leg goes first: it buckles under him
	else if (B.Contains(TEXT("spine")) || B.Contains(TEXT("clavicle")) || B.Contains(TEXT("neck"))) { From = TEXT("spine_02"); }
	if (FlinchBone != NAME_None && FlinchBone != From) { Mesh->SetAllBodiesBelowSimulatePhysics(FlinchBone, false, true); }
	FlinchBone = From;
	Mesh->SetAllBodiesBelowSimulatePhysics(From, true, true);
	const bool bLegHit = B.Contains(TEXT("thigh")) || B.Contains(TEXT("calf")) || B.Contains(TEXT("foot"));
	const float FlinchW = bLegHit ? 0.85f : 0.7f;
	Mesh->SetAllBodiesBelowPhysicsBlendWeight(From, FlinchW, false, true);
	FlinchWeight = FlinchW;
	Mesh->AddImpulseAtLocation(Dir * (Caliber == 3 ? 1800.f : (Caliber >= 2 ? 1100.f : 650.f)), Hit.ImpactPoint, Hit.BoneName);
	StaggerUntil = Now + 0.7f;
	BeginReact(Hit, Dir, Caliber, false);
	return false;
}

// The body answers a round (gore v3). A torso hit: the upper body folds toward the wound and the hand on that side goes to it; a leg hit: the
// leg buckles (thigh simulated, knee pushed back, hip down). Spring forces run for 0.7 s of game time; a kill carries on into the ragdoll.
void ARollOpp::BeginReact(const FHitResult& Hit, const FVector& Dir, int32 Caliber, bool bKill)
{
	const int32 Bi = Mesh->GetBoneIndex(Hit.BoneName);
	if (Bi == INDEX_NONE) { return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const FString B = Hit.BoneName.ToString();
	ReactBone = Hit.BoneName;
	ReactLocal = Mesh->GetBoneTransform(Bi).InverseTransformPosition(Hit.ImpactPoint);
	ReactUntil = Now + 0.7f;
	bReactKick = false;
	bReactLeg = B.Contains(TEXT("thigh")) || B.Contains(TEXT("calf")) || B.Contains(TEXT("foot"));
	ReactHand = NAME_None;
	const bool bTorso = B.Contains(TEXT("spine")) || B.Contains(TEXT("pelvis")) || B.Contains(TEXT("clavicle")) || B.Contains(TEXT("neck"));
	if (bTorso)
	{
		const bool bLeft = FVector::DistSquared(Mesh->GetBoneLocation(TEXT("hand_l")), Hit.ImpactPoint) < FVector::DistSquared(Mesh->GetBoneLocation(TEXT("hand_r")), Hit.ImpactPoint);
		ReactHand = bLeft ? TEXT("hand_l") : TEXT("hand_r");
		const FName Arm = bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r");
		if (!bKill)
		{
			Mesh->SetAllBodiesBelowSimulatePhysics(Arm, true, true);
			Mesh->SetAllBodiesBelowPhysicsBlendWeight(Arm, 0.85f, false, true);
			ReactArm = Arm;
			bReactKick = true;
			FVector To = Hit.ImpactPoint - Mesh->GetBoneLocation(TEXT("spine_04"));
			To.Z = 0.0;
			To = To.GetSafeNormal();
			Mesh->AddImpulse(To * (Caliber >= 2 ? 230.f : 150.f) + FVector(0.0, 0.0, -70.0), TEXT("spine_05"), true);   // folds toward the wound
		}
	}
	else if (bReactLeg && !bKill)
	{
		const bool bLeft = B.Contains(TEXT("_l"));
		const FVector Back = -GetActorForwardVector();
		Mesh->AddImpulse(FVector(0.0, 0.0, -110.0) + Back * 90.0, bLeft ? TEXT("thigh_l") : TEXT("thigh_r"), true);
		Mesh->AddImpulse(Back * 230.0, bLeft ? TEXT("calf_l") : TEXT("calf_r"), true);   // the knee goes
		bReactKick = true;
	}
}

void ARollOpp::TickReact(float Dt)
{
	if (ReactUntil <= 0.f || ReactBone == NAME_None) { return; }
	const float Now = GetWorld()->GetTimeSeconds();
	if (Now >= ReactUntil)
	{
		if (!bDead && ReactArm != NAME_None)
		{
			Mesh->SetAllBodiesBelowSimulatePhysics(ReactArm, false, true);
			Mesh->SetAllBodiesBelowPhysicsBlendWeight(ReactArm, 0.f, false, true);
		}
		ReactArm = NAME_None;
		ReactUntil = 0.f;
		return;
	}
	if (bDead && MotorStrength < 0.3f) { return; }
	if (bDead && !bReactKick)
	{
		// A kill: once the pose lets go, the same fold (torso) or buckle (leg) goes into the falling body.
		bReactKick = true;
		const FString B = ReactBone.ToString();
		if (bReactLeg)
		{
			const bool bLeft = B.Contains(TEXT("_l"));
			Mesh->AddImpulse(-GetActorForwardVector() * 260.0 + FVector(0.0, 0.0, -90.0), bLeft ? TEXT("calf_l") : TEXT("calf_r"), true);
		}
		else if (ReactHand != NAME_None)
		{
			FVector To = Mesh->GetBoneTransform(Mesh->GetBoneIndex(ReactBone)).TransformPosition(ReactLocal) - Mesh->GetBoneLocation(TEXT("spine_04"));
			To.Z = 0.0;
			Mesh->AddImpulse(To.GetSafeNormal() * 200.0 + FVector(0.0, 0.0, -80.0), TEXT("spine_05"), true);
		}
	}
	if (ReactHand != NAME_None)
	{
		FBodyInstance* Bi = Mesh->GetBodyInstance(ReactHand);
		const int32 B = Mesh->GetBoneIndex(ReactBone);
		if (Bi && Bi->IsInstanceSimulatingPhysics() && B != INDEX_NONE)
		{
			const FVector Target = Mesh->GetBoneTransform(B).TransformPosition(ReactLocal);
			const FVector HandP = Mesh->GetBoneLocation(ReactHand);
			const FVector Vel = Mesh->GetPhysicsLinearVelocity(ReactHand);
			const FVector Acc = ((Target - HandP) * 70.0 - Vel * 10.0).GetClampedToMaxSize(5000.0);   // a spring to the wound, damped
			Mesh->AddForce(Acc, ReactHand, true);
		}
	}
	if (!bDead && ReactArm != NAME_None)
	{
		const float Left = ReactUntil - Now;
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(ReactArm, 0.85f * FMath::Clamp(Left / 0.25f, 0.f, 1.f), false, true);
	}
	(void)Dt;
}

void ARollOpp::SetXray(bool bOn, UMaterialInterface* XrayMat)
{
	if (bOn == bXray) { return; }
	bXray = bOn;
	if (bOn)
	{
		SavedSkin.Reset();
		for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot) { SavedSkin.Add(Mesh->GetMaterial(Slot)); }
		if (XrayMat)
		{
			UMaterialInstanceDynamic* Glass = UMaterialInstanceDynamic::Create(XrayMat, this);
			Glass->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.42f, 0.66f, 1.f));
			Glass->SetScalarParameterValue(TEXT("Opacity"), 0.26f);
			for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot) { Mesh->SetMaterial(Slot, Glass); }
			Mesh->SetCastShadow(false);
		}
		else { Mesh->SetVisibility(false, false); }
		for (UStaticMeshComponent* W : Wear) { if (W) { W->SetVisibility(false); } }
		if (Pistol) { Pistol->SetVisibility(false); }
		if (WoundBuf) { WoundBuf->SetBackersVisible(false); }   // gore6: the cavity backers go with the skin
	}
	else
	{
		for (int32 Slot = 0; Slot < SavedSkin.Num() && Slot < Mesh->GetNumMaterials(); ++Slot) { Mesh->SetMaterial(Slot, SavedSkin[Slot]); }
		Mesh->SetVisibility(true, false);
		Mesh->SetCastShadow(true);
		for (UStaticMeshComponent* W : Wear) { if (W) { W->SetVisibility(true); } }
		if (Pistol && bArmed) { Pistol->SetVisibility(true); }
		if (WoundBuf) { WoundBuf->SetBackersVisible(true); }
	}
}

void ARollOpp::Die(const FVector& Dir, const FName& Bone, float Impulse)
{
	bDead = true;
	DeadAt = GetWorld()->GetTimeSeconds();
	DeadReal = GetWorld()->GetRealTimeSeconds();
	UE_LOG(LogTheRange, Display, TEXT("ROLL die: %s real %.1f s, wounds in the buffer %d (%s), bleed %.2f, world dilation %.3f"), *GetName(), DeadReal, WoundBuf ? WoundBuf->Num() : -1,
		WoundBuf && WoundBuf->Num() > 0 ? TEXT("kill-cam drew them") : TEXT("no wounds drawn"), WoundBuf ? WoundBuf->BleedRate() : -1.f, UGameplayStatics::GetGlobalTimeDilation(this));
	DeathImpulse = Dir * Impulse;
	DeathBone = Bone;
	Mesh->SetAllBodiesSimulatePhysics(true);
	Mesh->SetAllBodiesPhysicsBlendWeight(0.f); // Tick ramps it: the pose lets go over a third of a second
	Mesh->SetCollisionProfileName(TEXT("Ragdoll"));
	MotorStrength = 0.f;
}

ARollOpp* ARollOpp::FindRangeOpp(UWorld* World, int32 Id)
{
	if (!World || Id < 0) { return nullptr; }
	for (TActorIterator<ARollOpp> It(World); It; ++It) { if (It->RangeId == Id) { return *It; } }
	return nullptr;
}

void ARollOpp::Spook(const FVector& From, int32 Seed)
{
	if (bDead || !GetWorld()) { return; }
	const FVector Me = GetActorLocation();
	if (!bSpookHomeSet) { SpookHome = Me; bSpookHomeSet = true; }
	FRandomStream S(Seed);
	// Off the line the sound came along, a little away from it; back toward the post once it has wandered 10 m.
	const FVector Away = (Me - From).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Away).GetSafeNormal2D() * (S.FRand() < 0.5f ? -1.f : 1.f);
	FVector Dir = (Side + Away * 0.4f).GetSafeNormal2D();
	const float Dist = S.FRandRange(400.f, 800.f);
	if (FVector::Dist2D(Me + Dir * Dist, SpookHome) > 1000.f) { Dir = (SpookHome - Me).GetSafeNormal2D(); }
	if (Dir.IsNearlyZero()) { return; }
	SpookTo = Me + Dir * Dist;
	SpookUntil = GetWorld()->GetTimeSeconds() + 6.f;
	bSpooked = true;
	SetJog(true);
}

void ARollOpp::TickSpook(float Dt)
{
	if (!bSpooked || bDead) { return; }
	const FVector Me = GetActorLocation();
	const FVector To = SpookTo - Me;
	const float D = To.Size2D();
	auto Stop = [this, &Me]()
	{
		bSpooked = false;
		SetJog(false);
		SetActorRotation(FRotator(0.f, (FVector::ZeroVector - Me).Rotation().Yaw, 0.f));   // the hide is at the origin
	};
	if (D < 40.f || GetWorld()->GetTimeSeconds() > SpookUntil) { Stop(); return; }
	const FVector Step = To.GetSafeNormal2D() * FMath::Min(D, 380.f * Dt);
	FVector Next = Me + Step;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollOppSpook), false, this);
	FHitResult Floor;
	if (GetWorld()->LineTraceSingleByChannel(Floor, Next + FVector(0.f, 0.f, 120.f), Next - FVector(0.f, 0.f, 120.f), ECC_Visibility, Params)) { Next.Z = Floor.ImpactPoint.Z + 2.f; }
	FHitResult Wall;
	if (GetWorld()->LineTraceSingleByChannel(Wall, Me + FVector(0.f, 0.f, 60.f), Next + FVector(0.f, 0.f, 60.f) + Step.GetSafeNormal() * 30.f, ECC_Visibility, Params)) { Stop(); return; }
	SetActorLocationAndRotation(Next, FRotator(0.f, Step.Rotation().Yaw, 0.f));
}

void ARollOpp::Tick(float Dt)
{
	Super::Tick(Dt);
	const float Now = GetWorld()->GetTimeSeconds();
	TickReact(Dt);
	TickSpook(Dt);
	if (bDead)
	{
		if (MotorStrength < 1.f)
		{
			MotorStrength = FMath::Min(MotorStrength + Dt / 0.45f, 1.f);
			Mesh->SetAllBodiesPhysicsBlendWeight(MotorStrength);
			if (!bImpulsed && MotorStrength > 0.25f)
			{
				bImpulsed = true;
				Mesh->AddImpulseAtLocation(DeathImpulse, Mesh->GetBoneLocation(DeathBone), DeathBone);
			}
		}
		// Pool under the body: its area is the integral of the wounds' bleed rate (entry 0.35, exit 1.0, fading over ~30 s), so five rounds and three exits
		// leave a lake and one 9mm in the arm leaves a puddle. Liquid material (M_RollPool): dark, glossy, a meniscus at the edge.
		// gore8: the pool runs on REAL time since the death. It used to wait 0.6 s of WORLD time, which under the kill-cam's 0.012 dilation is 50 real seconds, while the wounds'
		// bleed already decayed on the real clock; and a body whose kill never went through the kill-cam has a wound buffer with no wounds, a rate of 0 and no pool at all.
		const float Real = GetWorld()->GetRealTimeSeconds();
		const float RealDead = Real - DeadReal;
		const bool bWounded = WoundBuf && WoundBuf->Num() > 0;
		const float Rate = bWounded ? WoundBuf->BleedRate() : 1.5f * FMath::Exp(-RealDead / 30.f);
		if (RealDead < 75.f && Real - PoolDbgAt > 2.f)
		{
			PoolDbgAt = Real;
			UE_LOG(LogTheRange, Display, TEXT("ROLL pool dbg: %s dead %.1f s real / %.2f s world, wounds %d, rate %.2f, volume %.0f cm3, pools %d, awake %d, dilation %.3f"), *GetName(), RealDead, Now - DeadAt, WoundBuf ? WoundBuf->Num() : -1, Rate, PoolArea,
				(Pool ? 1 : 0) + SubPools.Num(), Mesh->IsAnyRigidBodyAwake() ? 1 : 0, UGameplayStatics::GetGlobalTimeDilation(this));
		}
		if (CvGore.GetValueOnGameThread() > 0.f && RealDead > 0.6f)
		{
			const float RealDt = FMath::Min(float(GetWorld()->DeltaRealTimeSeconds), 0.1f);
			// gore4: V in cm^3 (gore8: 34 cm^3/s per unit of bleed rate); each pool spreads as r = sqrt(V_i / (pi * 0.3)), a 3 mm film, capped at 120 cm.
			PoolArea = FMath::Min(PoolArea + Rate * 34.f * RealDt, 0.3f * PI * 120.f * 120.f);
			static UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
			UMaterialInterface* PoolMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollPool.M_RollPool"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			// Pools: torso first, then under each exit wound (the pelvis if there is none): the share of the volume is 55 % torso, the rest split.
			TArray<FName> Bones;
			// gore7: the first pool sits under the lowest point of the torso (whichever of spine_01..03 is nearest the pad), so a body face down or on its side bleeds onto the pad under its chest.
			FName Low = TEXT("spine_02");
			{
				float LowZ = 1e9f;
				for (const TCHAR* Bn : { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03") })
				{
					if (Mesh->GetBoneIndex(FName(Bn)) == INDEX_NONE) { continue; }
					const float Z = float(Mesh->GetBoneLocation(FName(Bn)).Z);
					if (Z < LowZ) { LowZ = Z; Low = FName(Bn); }
				}
			}
			Bones.Add(Low);
			if (WoundBuf) { WoundBuf->ExitBones(Bones, 3); }
			if (Bones.Num() < 2) { Bones.Add(TEXT("pelvis")); }
			Bones.SetNum(FMath::Min(Bones.Num(), 3));
			const float Vol = PoolArea * CvGore.GetValueOnGameThread();
			float Rmax = 0.f;
			for (int32 Pi = 0; Pi < Bones.Num(); ++Pi)
			{
				const float Share = Pi == 0 ? 0.55f : 0.45f / float(Bones.Num() - 1);
				const float R = FMath::Min(FMath::Sqrt(Vol * Share / (PI * 0.3f)), 120.f);
				Rmax = FMath::Max(Rmax, R);
				UStaticMeshComponent* Pc = Pi == 0 ? Pool.Get() : (SubPools.IsValidIndex(Pi - 1) ? SubPools[Pi - 1].Get() : nullptr);
				const FVector Under = Mesh->GetBoneLocation(Bones[Pi]);
				if (!Pc && R > 4.f)
				{
					FCollisionQueryParams Params(SCENE_QUERY_STAT(RollPool), false, this);
					FHitResult Ground;
					if (GetWorld()->LineTraceSingleByChannel(Ground, Under, Under - FVector(0.f, 0.f, 220.f), ECC_Visibility, Params))
					{
						Pc = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Pool%d"), Pi));
						Pc->SetStaticMesh(PoolMat && PlaneMesh ? PlaneMesh : CubeMesh.Get());
						Pc->SetAbsolute(true, true, true);
						Pc->SetWorldLocationAndRotation(Ground.ImpactPoint + Ground.ImpactNormal * (0.3f + 0.06f * float(Pi)), FRotationMatrix::MakeFromZ(Ground.ImpactNormal).Rotator());
						Pc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
						Pc->SetCastShadow(false);
						if (PoolMat && PlaneMesh)
						{
							UMaterialInstanceDynamic* Liquid = UMaterialInstanceDynamic::Create(PoolMat, this);
							Liquid->SetScalarParameterValue(TEXT("Seed"), Rand.FRandRange(1.f, 50.f));
							Liquid->SetScalarParameterValue(TEXT("Birth"), Now);   // drying runs 30 s of game time from here
							Paints.Add(Liquid);
							Pc->SetMaterial(0, Liquid);
							bPoolLiquid = true;
						}
						else
						{
							UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(TheRangeSurfaceMaterial(BaseMaterial), this);
							Paint->SetVectorParameterValue(TEXT("Color"), TheRangeColor(70, 8, 8));
							Paint->SetVectorParameterValue(TEXT("BaseColor"), TheRangeColor(70, 8, 8));
							Paints.Add(Paint);
							Pc->SetMaterial(0, Paint);
						}
						Pc->SetupAttachment(GetRootComponent());
						Pc->RegisterComponent();
						if (Pi == 0) { Pool = Pc; } else { SubPools.SetNum(FMath::Max(SubPools.Num(), Pi)); SubPools[Pi - 1] = Pc; }
						PoolRelocAt = Real;
						UE_LOG(LogTheRange, Display, TEXT("ROLL pool %d: spawned under %s at (%.0f, %.0f, %.1f), radius %.0f cm"), Pi, *Bones[Pi].ToString(), float(Ground.ImpactPoint.X), float(Ground.ImpactPoint.Y), float(Ground.ImpactPoint.Z), R);
					}
				}
				if (Pc)
				{
					// It seeps from under the body: gore8 it follows the bone every 0.2 s while it is still growing (the body used to have to be asleep first, and a ragdoll that is still creeping never is).
					if (Rate > 0.03f && Real - PoolRelocAt > 0.2f)
					{
						FCollisionQueryParams Params(SCENE_QUERY_STAT(RollPool), false, this);
						FHitResult Ground;
						if (GetWorld()->LineTraceSingleByChannel(Ground, Under, Under - FVector(0.f, 0.f, 220.f), ECC_Visibility, Params))
						{
							Pc->SetWorldLocation(FMath::Lerp(Pc->GetComponentLocation(), Ground.ImpactPoint + Ground.ImpactNormal * (0.3f + 0.06f * float(Pi)), 0.5f));
						}
						if (Pi == Bones.Num() - 1) { PoolRelocAt = Real; }
					}
					const float Ell = 0.86f + 0.1f * float(Pi);
					if (bPoolLiquid) { Pc->SetWorldScale3D(FVector(R * 2.5f, R * 2.5f * Ell, 1.f) / 100.f); }   // the plane is 100 cm; the material's edge sits at ~0.8 of its half-width
					else { Pc->SetWorldScale3D(FVector(R * 1.3f, R, 0.4f) / 100.f); }
				}
			}
			PoolSize = FMath::Min(Rmax / 130.f, 1.f);
			static float LastPoolLog = 0.f;
			if (Real - LastPoolLog > 10.f) { LastPoolLog = Real; UE_LOG(LogTheRange, Display, TEXT("ROLL pool: %s radius %.0f cm (bleed %.2f)"), *GetName(), Rmax, Rate); }
		}
		// Settle: once still, stop ticking the physics so twelve bodies don't cost a frame each.
		if (Now - DeadAt > 6.f && Mesh->IsAnyRigidBodyAwake() == false && Rate < 0.03f) { PrimaryActorTick.bCanEverTick = false; }
		return;
	}
	if (StaggerUntil > 0.f)
	{
		const float Left = StaggerUntil - Now;
		FlinchWeight = FMath::Clamp(Left / 0.3f, 0.f, 1.f) * (bReactLeg ? 0.85f : 0.7f);
		Mesh->SetAllBodiesBelowPhysicsBlendWeight(FlinchBone, FlinchWeight, false, true);
		if (Left <= 0.f)
		{
			StaggerUntil = 0.f;
			Mesh->SetAllBodiesBelowSimulatePhysics(FlinchBone, false, true);
			Mesh->SetAllBodiesBelowPhysicsBlendWeight(FlinchBone, 0.f, false, true);
			FlinchBone = NAME_None;
		}
	}
	// M3 telemetry: where did the body end up, two seconds in.
	if (!bReported && Now - BornAt > 2.f)
	{
		bReported = true;
		const FVector A = GetActorLocation();
		const FVector P = Mesh->GetBoneLocation(TEXT("pelvis"));
		const FBoxSphereBounds B = Mesh->Bounds;
		UE_LOG(LogTheRange, Display, TEXT("ROLL opp %s: actor (%.0f %.0f %.0f) pelvis (%.0f %.0f %.0f) bounds r %.0f visible %d mesh %s anim %s bodies %d"),
			*GetName(), A.X, A.Y, A.Z, P.X, P.Y, P.Z, B.SphereRadius, Mesh->IsVisible() ? 1 : 0, Mesh->GetSkeletalMeshAsset() ? TEXT("ok") : TEXT("NONE"),
			Mesh->GetSingleNodeInstance() ? TEXT("single") : TEXT("none"), Mesh->Bodies.Num());
	}
}

// gore8: the spray of a hit. A kill throws 7-9 spots, a wound 3-5, down the exit side in a 30 degree cone biased toward the floor (the jet and the falling drops), anything solid within 5 m
// takes one (the pad, a wall, never another body), big near the body and small far from it.
void ARollOpp::SpatterFloor(const FVector& From, const FVector& Dir, int32 Caliber, bool bKill)
{
	const float Gore = CvGore.GetValueOnGameThread();
	if (Gore <= 0.f || !GetWorld()) { return; }
	const int32 N = (bKill ? 7 : 3) + (Caliber >= 2 ? 2 : 0);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollSpatter), false, this);
	const FVector Fwd = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
	const FVector Start = From + Dir * 25.f;
	for (int32 I = 0; I < N; ++I)
	{
		const float Dn = Rand.FRandRange(0.2f, 0.8f);
		FVector D = (Fwd * Rand.FRandRange(0.6f, 1.f) + FVector(Rand.FRandRange(-0.5f, 0.5f), Rand.FRandRange(-0.5f, 0.5f), 0.f)).GetSafeNormal();
		D = (D * (1.f - Dn) + FVector(0.f, 0.f, -Dn)).GetSafeNormal();
		FHitResult H;
		if (!GetWorld()->LineTraceSingleByChannel(H, Start, Start + D * 520.f, ECC_Visibility, Params)) { continue; }
		if (Cast<ARollOpp>(H.GetActor())) { continue; }
		const float T = FMath::Clamp(H.Distance / 520.f, 0.f, 1.f);
		const float Size = Rand.FRandRange(3.5f, 9.f) * (1.2f - 0.7f * T) * (bKill ? 1.25f : 0.8f) * Gore;
		SpawnBlood(GetWorld(), H.ImpactPoint, H.ImpactNormal, Size, CubeMesh, BaseMaterial);
	}
}

UStaticMeshComponent* ARollOpp::SpawnBlood(UWorld* World, const FVector& At, const FVector& Normal, float Size, UStaticMesh* Cube, UMaterialInterface* BaseMaterial)
{
	// Splats are thin planes under M_KotH_Splat (masked, a procedural irregular shape: overlapping noisy discs, satellite dots, a few spikes), one MID each
	// (a Seed, so no two match) and a random roll about the surface normal. Without the material (run make_look) they are the old flat boxes.
	static TWeakObjectPtr<UMaterialInstanceDynamic> BloodPaint;
	static TWeakObjectPtr<AActor> Holder;
	static TWeakObjectPtr<UMaterialInterface> SplatMat;
	static TWeakObjectPtr<UStaticMesh> PlaneMesh;
	static TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> SplatMids;
	if (!Holder.IsValid())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		USceneComponent* Root = NewObject<USceneComponent>(Holder.Get(), TEXT("Root"));
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();
		BloodPool.Reset();
		SplatMids.Reset();
		BloodNext = 0;
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(TheRangeSurfaceMaterial(BaseMaterial), Holder.Get());
		Paint->SetVectorParameterValue(TEXT("Color"), TheRangeColor(92, 10, 12));
		Paint->SetVectorParameterValue(TEXT("BaseColor"), TheRangeColor(92, 10, 12));
		BloodPaint = Paint;
		SplatMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Splat.M_KotH_Splat"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	}
	const bool bSplat = SplatMat.IsValid() && PlaneMesh.IsValid();
	UStaticMeshComponent* Splat = nullptr;
	int32 Slot = 0;
	if (BloodPool.Num() < BloodCap)
	{
		Slot = BloodPool.Num();
		Splat = NewObject<UStaticMeshComponent>(Holder.Get(), *FString::Printf(TEXT("Blood%d"), BloodPool.Num()));
		Splat->SetStaticMesh(bSplat ? PlaneMesh.Get() : Cube);
		Splat->SetAbsolute(true, true, true);
		Splat->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Splat->SetCastShadow(false);
		if (bSplat)
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(SplatMat.Get(), Holder.Get());
			SplatMids.Add(Mid);
			Splat->SetMaterial(0, Mid);
		}
		else { SplatMids.Add(nullptr); Splat->SetMaterial(0, BloodPaint.Get()); }
		Splat->SetupAttachment(Holder->GetRootComponent());
		Splat->RegisterComponent();
		BloodPool.Add(Splat);
	}
	else
	{
		Slot = BloodNext;
		Splat = BloodPool[BloodNext].Get();
		BloodNext = (BloodNext + 1) % BloodPool.Num();
	}
	if (!Splat) { return nullptr; }
	Splat->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform); // a recycled wound splat may still ride a bone
	Splat->SetAbsolute(true, true, true);
	if (bSplat && SplatMids.IsValidIndex(Slot) && SplatMids[Slot].IsValid())
	{
		SplatMids[Slot]->SetScalarParameterValue(TEXT("Seed"), FMath::FRandRange(1.f, 97.f));
		SplatMids[Slot]->SetScalarParameterValue(TEXT("Birth"), World->GetTimeSeconds());   // gore4: the blood dries over 30 s from here
		const float Aspect = FMath::FRandRange(0.7f, 1.5f);
		// The plane is 100 cm; the shape fills about 70% of it. Drive the world size from Size (cm).
		const float W = FMath::Max(Size, 1.5f) * 1.7f;
		FRotator Face = FRotationMatrix::MakeFromZ(Normal).Rotator();
		Face.Roll += FMath::FRandRange(0.f, 360.f);
		Splat->SetWorldLocationAndRotation(At + Normal * 0.25f, Face);
		Splat->SetWorldScale3D(FVector(W * Aspect, W / Aspect, 1.f) / 100.f);
	}
	else
	{
		const FRotator Face = Normal.Rotation();
		Splat->SetWorldLocationAndRotation(At + Normal * 0.35f, Face);
		Splat->SetWorldScale3D(FVector(0.4f, Size * FMath::FRandRange(0.6f, 1.4f), Size * FMath::FRandRange(0.6f, 1.4f)) / 100.f);
	}
	Splat->SetVisibility(true);
	return Splat;
}

// ---------------------------------------------------------------- spawner

void RollSpawnOpps(UWorld* World, AActor* Block, const TArray<FVector>& Route)
{
	if (!World || !Block) { return; }
	// Posts the car drives past, sorted passenger-side first: the rider shoots out the right window, so the right of the
	// direction of travel is where the crew should be. Left-side posts only fill in if the right runs dry.
	auto Side = [&Route](const FVector& P, float& OutDist) -> int32 // 1 right, -1 left, 0 too far
	{
		OutDist = TNumericLimits<float>::Max();
		int32 Best = 0;
		if (Route.Num() < 2) { return 1; }
		for (int32 I = 0; I < Route.Num(); ++I)
		{
			const FVector A(Route[I].X, Route[I].Y, 0.f), B(Route[(I + 1) % Route.Num()].X, Route[(I + 1) % Route.Num()].Y, 0.f);
			const FVector Q(P.X, P.Y, 0.f);
			const float D = FMath::PointDistToSegment(Q, A, B);
			if (D < OutDist)
			{
				OutDist = D;
				const FVector Fwd = (B - A).GetSafeNormal();
				Best = FVector::CrossProduct(Fwd, Q - A).Z > 0.f ? 1 : -1; // X forward, Y right: right of travel is +Z
			}
		}
		return OutDist < 2500.f ? Best : 0;
	};
	TArray<USceneComponent*> Right, Left;
	int32 Total = 0;
	TInlineComponentArray<USceneComponent*> All(Block);
	for (USceneComponent* C : All)
	{
		if (C && C->GetName().StartsWith(TEXT("Post_")))
		{
			++Total;
			float D;
			const int32 S = Side(C->GetComponentLocation(), D);
			if (S > 0) { Right.Add(C); } else if (S < 0) { Left.Add(C); }
		}
	}
	if (Right.Num() + Left.Num() == 0)
	{
		UE_LOG(LogTheRange, Warning, TEXT("ROLL opps: the block has no Post_* markers near the route; nobody spawned."));
		return;
	}
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	const int32 Seed = CvOppSeed.GetValueOnGameThread() != 0 ? CvOppSeed.GetValueOnGameThread() : int32(FPlatformTime::Cycles() & 0x7fffffff);
	FRandomStream Pick(Seed);
	for (int32 I = Right.Num() - 1; I > 0; --I) { Right.Swap(I, Pick.RandRange(0, I)); }
	for (int32 I = Left.Num() - 1; I > 0; --I) { Left.Swap(I, Pick.RandRange(0, I)); }
	TArray<USceneComponent*> Posts = Right;
	Posts.Append(Left);
	const int32 Want = FMath::Min(CvOppCount.GetValueOnGameThread(), Posts.Num());
	int32 Spawned = 0;
	for (int32 I = 0; I < Want; ++I)
	{
		const FTransform Tm = Posts[I]->GetComponentTransform();
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARollOpp* Opp = World->SpawnActorDeferred<ARollOpp>(ARollOpp::StaticClass(), FTransform(FRotator(0.f, Tm.Rotator().Yaw + Pick.FRandRange(-25.f, 25.f), 0.f), Tm.GetLocation()));
		if (!Opp) { continue; }
		Opp->Build(Seed * 31 + I * 7919, Cube, Material);
		if (Opp->IsArmed() && Pick.FRand() < 0.14f) { Opp->SetRunner(); }
		Opp->FinishSpawning(FTransform(FRotator(0.f, Tm.Rotator().Yaw + Pick.FRandRange(-25.f, 25.f), 0.f), Tm.GetLocation()));
		++Spawned;
	}
	{
		FActorSpawnParameters HP;
		HP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		World->SpawnActor<ARollHeat>(ARollHeat::StaticClass(), FTransform::Identity, HP);
	}
	UE_LOG(LogTheRange, Display, TEXT("ROLL opps: %d posted (%d right-side marks, %d left, %d total, seed %d)."), Spawned, Right.Num(), Left.Num(), Total, Seed);
}
