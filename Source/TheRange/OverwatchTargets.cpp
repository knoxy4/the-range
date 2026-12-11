#include "OverwatchTargets.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "OverwatchFx.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "TheRange.h"

namespace
{
	TFunction<double(double, double)> GGround;

	const FColor Steel(178, 178, 182);
	const FColor Post(70, 60, 48);
	const FColor Soda(40, 120, 50);
	const FColor Cap(220, 40, 40);
	const FColor JugOrange(235, 110, 20);
	const FColor Rail(90, 90, 95);
	const FColor Fur(150, 125, 95);
	const FColor FurLight(200, 180, 150);
	const FColor Olive(96, 100, 70);
	const FColor Skin(190, 150, 120);
}

namespace OverwatchGround
{
	void Set(TFunction<double(double, double)> Fn) { GGround = MoveTemp(Fn); }
	double Z(double X, double Y) { return GGround ? GGround(X, Y) : 0.0; }
}

AOverwatchTarget::AOverwatchTarget()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicateMovement(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AOverwatchTarget::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AOverwatchTarget, Kind);
	DOREPLIFETIME(AOverwatchTarget, Seed);
	DOREPLIFETIME(AOverwatchTarget, ParamA);
	DOREPLIFETIME(AOverwatchTarget, ParamB);
	DOREPLIFETIME(AOverwatchTarget, bAlive);
	DOREPLIFETIME(AOverwatchTarget, CarriageY);
}

void AOverwatchTarget::Init(EOverwatchTargetKind InKind, int32 InSeed, float InParamA, float InParamB)
{
	Kind = InKind; Seed = InSeed; ParamA = InParamA; ParamB = InParamB;
	if (Kind == EOverwatchTargetKind::Mover || Kind == EOverwatchTargetKind::Rabbit) { SetReplicateMovement(true); }
}

void AOverwatchTarget::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

UMaterialInstanceDynamic* AOverwatchTarget::Paint(const FColor& Color, float Rough, float Emissive)
{
	UMaterialInterface* Parent = Master ? Master.Get() : BaseMaterial.Get();
	if (!Parent) { return nullptr; }
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Parent, this);
	M->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(Color));
	M->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor::FromSRGBColor(Color));
	if (Master)
	{
		M->SetScalarParameterValue(TEXT("TexStrength"), 0.f);
		M->SetScalarParameterValue(TEXT("NormStrength"), 0.f);
		M->SetScalarParameterValue(TEXT("Rough"), Rough);
		M->SetScalarParameterValue(TEXT("RoughVar"), 0.3f);
		M->SetScalarParameterValue(TEXT("Metal"), 0.f);
		M->SetScalarParameterValue(TEXT("Emissive"), Emissive);
	}
	Paints.Add(M);
	return M;
}

UStaticMeshComponent* AOverwatchTarget::Part(const TCHAR* Name, USceneComponent* Parent, const FVector& Center, const FVector& Size, const FColor& Color, bool bCollide, const FRotator& Rot)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, MakeUniqueObjectName(this, UStaticMeshComponent::StaticClass(), FName(Name)));
	C->SetStaticMesh(CubeMesh);
	C->SetupAttachment(Parent);
	C->SetRelativeLocation(Center);
	C->SetRelativeRotation(Rot);
	C->SetRelativeScale3D(Size / 100.f);
	C->SetCollisionProfileName(TEXT("BlockAll"));
	C->SetCollisionEnabled(bCollide ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	C->SetCastShadow(true);
	if (UMaterialInstanceDynamic* M = Paint(Color)) { C->SetMaterial(0, M); }
	C->RegisterComponent();
	Parts.Add(C);
	return C;
}

void AOverwatchTarget::Build()
{
	if (bBuilt) { return; }
	bBuilt = true;
	Rand.Initialize(Seed);
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Roll/Block/M_RollBlock.M_RollBlock"));
	HomeAt = GetActorLocation();
	MoveOrigin = GetActorLocation();

	switch (Kind)
	{
	case EOverwatchTargetKind::Gong:
	{
		// A-frame stand, crossbar, a 45 x 60 cm plate hanging from two straps: the round swings it.
		Part(TEXT("LegL"), RootComponent, FVector(0.f, -45.f, 95.f), FVector(6.f, 6.f, 190.f), Post, true, FRotator(0.f, 0.f, 12.f));
		Part(TEXT("LegR"), RootComponent, FVector(0.f, 45.f, 95.f), FVector(6.f, 6.f, 190.f), Post, true, FRotator(0.f, 0.f, -12.f));
		Part(TEXT("Bar"), RootComponent, FVector(0.f, 0.f, 186.f), FVector(6.f, 110.f, 6.f), Post, true);
		Hinge = NewObject<USceneComponent>(this, TEXT("Hinge"));
		Hinge->SetupAttachment(RootComponent);
		Hinge->SetRelativeLocation(FVector(0.f, 0.f, 183.f));
		Hinge->RegisterComponent();
		Part(TEXT("StrapL"), Hinge, FVector(0.f, -18.f, -20.f), FVector(1.f, 3.f, 40.f), Post, false);
		Part(TEXT("StrapR"), Hinge, FVector(0.f, 18.f, -20.f), FVector(1.f, 3.f, 40.f), Post, false);
		Body = Part(TEXT("Plate"), Hinge, FVector(0.f, 0.f, -70.f), FVector(2.5f, 45.f, 60.f), Steel, true);
		break;
	}
	case EOverwatchTargetKind::Bottle:
	{
		Part(TEXT("Stake"), RootComponent, FVector(0.f, 0.f, 50.f), FVector(5.f, 5.f, 100.f), Post, true);
		Part(TEXT("Shelf"), RootComponent, FVector(0.f, 0.f, 101.f), FVector(24.f, 24.f, 2.f), Post, true);
		Body = Part(TEXT("Bottle"), RootComponent, FVector(0.f, 0.f, 118.f), FVector(10.5f, 10.5f, 32.f), Soda, true);
		// Children of the bottle live in its scaled space (10.5 x 10.5 x 32): sizes and offsets are divided by the parent's scale.
		Part(TEXT("Neck"), Body, FVector(0.f, 0.f, 59.f), FVector(43.f, 43.f, 19.f), Soda, false);
		Part(TEXT("Cap"), Body, FVector(0.f, 0.f, 72.f), FVector(30.f, 30.f, 7.f), Cap, false);
		break;
	}
	case EOverwatchTargetKind::Jug:
	{
		Part(TEXT("Stake"), RootComponent, FVector(0.f, 0.f, 45.f), FVector(5.f, 5.f, 90.f), Post, true);
		Body = Part(TEXT("Jug"), RootComponent, FVector(0.f, 0.f, 104.f), FVector(24.f, 24.f, 30.f), JugOrange, true);
		Part(TEXT("Lid"), Body, FVector(0.f, 0.f, 57.f), FVector(50.f, 50.f, 12.f), FColor(30, 30, 30), false);
		break;
	}
	case EOverwatchTargetKind::Mover:
	{
		const float Half = FMath::Max(ParamA, 200.f);
		Part(TEXT("Rail"), RootComponent, FVector(0.f, 0.f, 12.f), FVector(10.f, Half * 2.f + 60.f, 6.f), Rail, true);
		Part(TEXT("EndL"), RootComponent, FVector(0.f, -Half - 30.f, 30.f), FVector(12.f, 8.f, 40.f), Rail, true);
		Part(TEXT("EndR"), RootComponent, FVector(0.f, Half + 30.f, 30.f), FVector(12.f, 8.f, 40.f), Rail, true);
		Hinge = NewObject<USceneComponent>(this, TEXT("Carriage"));
		Hinge->SetupAttachment(RootComponent);
		Hinge->RegisterComponent();
		Part(TEXT("Cart"), Hinge, FVector(0.f, 0.f, 18.f), FVector(16.f, 30.f, 8.f), Rail, true);
		Part(TEXT("Mast"), Hinge, FVector(0.f, 0.f, 70.f), FVector(5.f, 5.f, 100.f), Post, true);
		Body = Part(TEXT("Plate"), Hinge, FVector(0.f, 0.f, 150.f), FVector(2.5f, 50.f, 80.f), Steel, true);
		break;
	}
	case EOverwatchTargetKind::Rabbit:
	{
		Body = Part(TEXT("Body"), RootComponent, FVector(0.f, 0.f, 11.f), FVector(26.f, 12.f, 14.f), Fur, true);
		// Children in the body's scaled space (26 x 12 x 14) and the head's (11 x 9 x 10).
		Head = Part(TEXT("Head"), Body, FVector(58.f, 0.f, 50.f), FVector(42.f, 75.f, 71.f), Fur, true);
		Part(TEXT("EarL"), Head, FVector(-18.f, -33.f, 90.f), FVector(27.f, 28.f, 130.f), FurLight, false);
		Part(TEXT("EarR"), Head, FVector(-18.f, 33.f, 90.f), FVector(27.f, 28.f, 130.f), FurLight, false);
		Part(TEXT("Tail"), Body, FVector(-54.f, 0.f, 14.f), FVector(13.f, 33.f, 29.f), FurLight, false);
		NextHop = Rand.FRandRange(0.5f, 2.5f);
		break;
	}
	case EOverwatchTargetKind::Dummy:
	{
		// A silhouette on a post: torso, head, two arms, two legs. Attached until a hit; then they are a jointed physics body.
		Part(TEXT("Post"), RootComponent, FVector(0.f, 0.f, 60.f), FVector(8.f, 8.f, 120.f), Post, true);
		Body = Part(TEXT("Torso"), RootComponent, FVector(0.f, 0.f, 150.f), FVector(22.f, 40.f, 56.f), Olive, true);
		Head = Part(TEXT("Head"), RootComponent, FVector(0.f, 0.f, 192.f), FVector(20.f, 18.f, 24.f), Skin, true);
		Part(TEXT("ArmL"), RootComponent, FVector(0.f, -27.f, 142.f), FVector(12.f, 10.f, 58.f), Olive, true);
		Part(TEXT("ArmR"), RootComponent, FVector(0.f, 27.f, 142.f), FVector(12.f, 10.f, 58.f), Olive, true);
		Part(TEXT("LegL"), RootComponent, FVector(0.f, -11.f, 82.f), FVector(14.f, 14.f, 80.f), Olive, true);
		Part(TEXT("LegR"), RootComponent, FVector(0.f, 11.f, 82.f), FVector(14.f, 14.f, 80.f), Olive, true);
		break;
	}
	}
}

EOverwatchHitKind AOverwatchTarget::TakeHit(const FHitResult& Hit, const FVector& Dir, float SpeedMs, FString& OutLabel)
{
	if (!HasAuthority()) { return EOverwatchHitKind::None; }
	int32 PartIndex = -1;
	for (int32 I = 0; I < Parts.Num(); ++I) { if (Parts[I] == Hit.GetComponent()) { PartIndex = I; break; } }
	EOverwatchHitKind K = EOverwatchHitKind::Steel;
	switch (Kind)
	{
	case EOverwatchTargetKind::Gong:  K = (Hit.GetComponent() == Body) ? EOverwatchHitKind::Steel : EOverwatchHitKind::Dirt; OutLabel = K == EOverwatchHitKind::Steel ? TEXT("GONG") : TEXT("STAND"); break;
	case EOverwatchTargetKind::Mover: K = (Hit.GetComponent() == Body) ? EOverwatchHitKind::Steel : EOverwatchHitKind::Dirt; OutLabel = K == EOverwatchHitKind::Steel ? TEXT("MOVER") : TEXT("RAIL"); break;
	case EOverwatchTargetKind::Bottle:
		if (!bAlive || Hit.GetComponent() != Body) { K = EOverwatchHitKind::Dirt; OutLabel = TEXT("STAKE"); break; }
		K = EOverwatchHitKind::Bottle; OutLabel = TEXT("2-LITER"); bAlive = false; break;
	case EOverwatchTargetKind::Jug:
		if (!bAlive || Hit.GetComponent() != Body) { K = EOverwatchHitKind::Dirt; OutLabel = TEXT("STAKE"); break; }
		K = EOverwatchHitKind::Boom; OutLabel = TEXT("TANNERITE"); bAlive = false;
		// The blast reaches the neighbours.
		for (TActorIterator<AOverwatchTarget> It(GetWorld()); It; ++It) { if (*It != this && FVector::Dist(It->GetActorLocation(), GetActorLocation()) < 1500.f) { It->Blast(GetActorLocation(), 1500.f, 1.f); } }
		break;
	case EOverwatchTargetKind::Rabbit:
		if (!bAlive) { K = EOverwatchHitKind::Dirt; OutLabel = TEXT("CARCASS"); break; }
		K = EOverwatchHitKind::Critter; OutLabel = TEXT("RABBIT"); bAlive = false; break;
	case EOverwatchTargetKind::Dummy:
		if (Hit.GetComponent() == Head) { K = EOverwatchHitKind::Headshot; OutLabel = TEXT("HEADSHOT"); }
		else if (Hit.GetComponent() == Body) { K = EOverwatchHitKind::Body; OutLabel = TEXT("CENTER MASS"); }
		else if (PartIndex > 0) { K = EOverwatchHitKind::Body; OutLabel = TEXT("LIMB"); }
		else { K = EOverwatchHitKind::Dirt; OutLabel = TEXT("POST"); }
		if (K != EOverwatchHitKind::Dirt) { bAlive = false; }
		break;
	}
	MulticastHit(Hit.ImpactPoint, Dir, SpeedMs, uint8(K), uint8(FMath::Max(PartIndex, 0)));
	return K;
}

void AOverwatchTarget::Spook(const FVector& From)
{
	if (Kind != EOverwatchTargetKind::Rabbit || !HasAuthority() || !bAlive) { return; }
	SpookUntil = GetWorld()->GetTimeSeconds() + 4.f;
	SpookFrom = From;
	NextHop = FMath::Min(NextHop, GetWorld()->GetTimeSeconds() + 0.1f);
}

void AOverwatchTarget::Blast(const FVector& From, float Radius, float Strength)
{
	if (!HasAuthority()) { return; }
	const float D = FVector::Dist(From, GetActorLocation());
	const float S = Strength * FMath::Clamp(1.f - D / Radius, 0.f, 1.f);
	if (S <= 0.f) { return; }
	if (Kind == EOverwatchTargetKind::Bottle || Kind == EOverwatchTargetKind::Rabbit || Kind == EOverwatchTargetKind::Dummy) { bAlive = false; }
	MulticastBlast(From, S);
}

void AOverwatchTarget::MulticastHit_Implementation(FVector_NetQuantize At, FVector_NetQuantizeNormal Dir, float Speed, uint8 HitKind, uint8 PartIndex)
{
	React(At, Dir, Speed, EOverwatchHitKind(HitKind), int32(PartIndex));
}

void AOverwatchTarget::MulticastBlast_Implementation(FVector_NetQuantize From, float Strength)
{
	const FVector Away = (GetActorLocation() - FVector(From)).GetSafeNormal();
	const FVector Push = (Away * 0.8f + FVector::UpVector * 0.6f).GetSafeNormal() * Strength;
	switch (Kind)
	{
	case EOverwatchTargetKind::Gong: SwingVel += Strength * 9.f; SwingAxis = FMath::Sign(Away.X + 0.01f); break;
	case EOverwatchTargetKind::Bottle:
		if (Body && !Body->IsSimulatingPhysics()) { Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); Body->SetSimulatePhysics(true); Body->SetMassOverrideInKg(NAME_None, 2.2f, true); Body->AddImpulse(Push * 2200.f * 2.2f); Body->AddAngularImpulseInDegrees(FVector(Rand.FRandRange(-2000.f, 2000.f), Rand.FRandRange(-2000.f, 2000.f), 0.f)); }
		break;
	case EOverwatchTargetKind::Rabbit:
		if (Body && !Body->IsSimulatingPhysics()) { Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); Body->SetSimulatePhysics(true); Body->SetMassOverrideInKg(NAME_None, 1.8f, true); Body->AddImpulse(Push * 1800.f * 1.8f); }
		break;
	case EOverwatchTargetKind::Dummy: Ragdoll(GetActorLocation() + FVector(0.f, 0.f, 150.f), Push * 60000.f); break;
	default: break;
	}
}

void AOverwatchTarget::Ragdoll(const FVector& At, const FVector& Impulse)
{
	if (bRagdolled || Kind != EOverwatchTargetKind::Dummy) { return; }
	bRagdolled = true;
	// Parts 1..6 are torso, head, arm, arm, leg, leg (0 is the post). Joints: each limb to the torso, the head to the torso.
	TArray<UStaticMeshComponent*> Bones;
	for (int32 I = 1; I < Parts.Num(); ++I) { Bones.Add(Parts[I]); }
	for (UStaticMeshComponent* B : Bones)
	{
		B->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		B->SetSimulatePhysics(true);
		B->SetMassOverrideInKg(NAME_None, B == Body ? 30.f : (B == Head ? 5.f : 8.f), true);
		B->SetLinearDamping(0.3f);
		B->SetAngularDamping(1.2f);
	}
	const FVector JointAt[5] = {
		FVector(0.f, 0.f, 180.f),    // head
		FVector(0.f, -27.f, 170.f),  // arm L shoulder
		FVector(0.f, 27.f, 170.f),   // arm R shoulder
		FVector(0.f, -11.f, 122.f),  // hip L
		FVector(0.f, 11.f, 122.f),   // hip R
	};
	const FTransform T = GetActorTransform();
	for (int32 J = 0; J < 5 && J + 1 < Bones.Num(); ++J)
	{
		UPhysicsConstraintComponent* C = NewObject<UPhysicsConstraintComponent>(this, *FString::Printf(TEXT("Joint%d"), J));
		C->SetupAttachment(RootComponent);
		C->SetWorldLocation(T.TransformPosition(JointAt[J]));
		C->RegisterComponent();
		C->SetConstrainedComponents(Bones[0], NAME_None, Bones[J + 1], NAME_None);
		C->SetLinearXLimit(LCM_Locked, 0.f); C->SetLinearYLimit(LCM_Locked, 0.f); C->SetLinearZLimit(LCM_Locked, 0.f);
		C->SetAngularSwing1Limit(ACM_Limited, J == 0 ? 35.f : 70.f);
		C->SetAngularSwing2Limit(ACM_Limited, J == 0 ? 35.f : 70.f);
		C->SetAngularTwistLimit(ACM_Limited, J == 0 ? 30.f : 45.f);
		C->SetDisableCollision(true);
		Joints.Add(C);
	}
	// The hit part takes the round; the rest follows.
	UStaticMeshComponent* Struck = Body;
	float Best = 1e9f;
	for (UStaticMeshComponent* B : Bones) { const float D = FVector::Dist(B->GetComponentLocation(), At); if (D < Best) { Best = D; Struck = B; } }
	if (Struck) { Struck->AddImpulseAtLocation(Impulse, At); }
	DeadAt = GetWorld()->GetTimeSeconds();
}

void AOverwatchTarget::React(const FVector& At, const FVector& Dir, float Speed, EOverwatchHitKind HitKind, int32 PartIndex)
{
	AOverwatchFx* Fx = AOverwatchFx::Get(GetWorld());
	const FVector N = (-Dir).GetSafeNormal();
	switch (Kind)
	{
	case EOverwatchTargetKind::Gong:
		if (HitKind == EOverwatchHitKind::Steel)
		{
			// 300 gr at 500 m/s into a 7 kg plate on a 70 cm arm: it swings hard.
			SwingVel += (Speed / 500.f) * 11.f * FMath::Sign(Dir.X + 0.01f);
			if (Fx) { Fx->Impact(At, N, Dir, true); }
		}
		else if (Fx) { Fx->Impact(At, N, Dir, true); }
		break;
	case EOverwatchTargetKind::Mover:
		if (HitKind == EOverwatchHitKind::Steel) { FlipT = 0.f; }
		if (Fx) { Fx->Impact(At, N, Dir, true); }
		break;
	case EOverwatchTargetKind::Bottle:
		if (HitKind == EOverwatchHitKind::Bottle && Body)
		{
			if (Fx) { Fx->Burst(At, Dir); }
			Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Body->SetSimulatePhysics(true);
			Body->SetMassOverrideInKg(NAME_None, 2.2f, true);
			Body->AddImpulseAtLocation(Dir * 2.2f * 900.f + FVector(0.f, 0.f, 2.2f * 500.f), At);
			Body->AddAngularImpulseInDegrees(FVector(Rand.FRandRange(-4000.f, 4000.f), Rand.FRandRange(-4000.f, 4000.f), Rand.FRandRange(-2000.f, 2000.f)));
		}
		else if (Fx) { Fx->Impact(At, N, Dir, false); }
		break;
	case EOverwatchTargetKind::Jug:
		if (HitKind == EOverwatchHitKind::Boom)
		{
			if (Fx) { Fx->Explosion(Body ? Body->GetComponentLocation() : At, 1.f); }
			if (Body) { Body->SetVisibility(false, true); Body->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
		}
		else if (Fx) { Fx->Impact(At, N, Dir, false); }
		break;
	case EOverwatchTargetKind::Rabbit:
		if (HitKind == EOverwatchHitKind::Critter && Body)
		{
			if (Fx) { Fx->Impact(At, N, Dir, false); Fx->Blood(At, Dir); }
			Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Body->SetSimulatePhysics(true);
			Body->SetMassOverrideInKg(NAME_None, 1.8f, true);
			Body->AddImpulseAtLocation(Dir * 1.8f * 700.f + FVector(0.f, 0.f, 1.8f * 300.f), At);
			HopDur = 0.f;
		}
		else if (Fx) { Fx->Impact(At, N, Dir, false); }
		break;
	case EOverwatchTargetKind::Dummy:
		if (HitKind == EOverwatchHitKind::Headshot || HitKind == EOverwatchHitKind::Body)
		{
			if (Fx) { Fx->Impact(At, N, Dir, false); Fx->Blood(At, Dir); }
			Ragdoll(At, Dir * 30000.f * (HitKind == EOverwatchHitKind::Headshot ? 0.6f : 1.f) + FVector(0.f, 0.f, 4000.f));
		}
		else if (Fx) { Fx->Impact(At, N, Dir, true); }
		break;
	}
}

void AOverwatchTarget::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	const float Now = GetWorld()->GetTimeSeconds();

	switch (Kind)
	{
	case EOverwatchTargetKind::Gong:
	{
		// A pendulum about the crossbar: 70 cm arm, air and strap damping.
		const float L = 0.7f, G = 9.81f;
		const float Acc = -(G / L) * FMath::Sin(SwingAngle) - 0.9f * SwingVel;
		SwingVel += Acc * Dt;
		SwingAngle += SwingVel * Dt;
		if (Hinge) { Hinge->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(SwingAngle), 0.f, 0.f)); }
		break;
	}
	case EOverwatchTargetKind::Mover:
	{
		if (HasAuthority())
		{
			const float Half = FMath::Max(ParamA, 200.f), Speed = FMath::Max(ParamB, 50.f);
			MoveT += Dt;
			const float Period = (Half * 4.f) / Speed;
			const float Phase = FMath::Fmod(MoveT, Period) / Period;   // 0..1: out, back
			const float Y = Phase < 0.5f ? FMath::Lerp(-Half, Half, Phase * 2.f) : FMath::Lerp(Half, -Half, (Phase - 0.5f) * 2.f);
			if (Hinge) { Hinge->SetRelativeLocation(FVector(0.f, Y, 0.f)); }
			CarriageY = Y;
		}
		else if (Hinge) { Hinge->SetRelativeLocation(FVector(0.f, CarriageY, 0.f)); }
		FlipT += Dt;
		if (Body) { Body->SetRelativeRotation(FRotator(0.f, FlipT < 1.2f ? FMath::Sin(FMath::Clamp(FlipT / 1.2f, 0.f, 1.f) * PI) * 80.f : 0.f, 0.f)); }
		break;
	}
	case EOverwatchTargetKind::Rabbit:
	{
		if (!bAlive || !HasAuthority() || !Body || Body->IsSimulatingPhysics()) { break; }
		if (HopDur > 0.f)
		{
			HopT += Dt;
			const float A = FMath::Clamp(HopT / HopDur, 0.f, 1.f);
			FVector P = FMath::Lerp(HopFrom, HopTo, A);
			P.Z = float(OverwatchGround::Z(P.X, P.Y)) + FMath::Sin(A * PI) * (Now < SpookUntil ? 30.f : 18.f);
			SetActorLocation(P);
			if (A >= 1.f) { HopDur = 0.f; NextHop = Now + (Now < SpookUntil ? Rand.FRandRange(0.05f, 0.2f) : Rand.FRandRange(0.6f, 3.f)); }
		}
		else if (Now >= NextHop)
		{
			FVector Dir;
			if (Now < SpookUntil) { Dir = (GetActorLocation() - SpookFrom).GetSafeNormal2D(); Dir = (Dir + FVector(Rand.FRandRange(-0.4f, 0.4f), Rand.FRandRange(-0.4f, 0.4f), 0.f)).GetSafeNormal2D(); }
			else
			{
				const FVector ToHome = HomeAt - GetActorLocation();
				Dir = ToHome.Size2D() > FMath::Max(ParamA, 500.f) ? ToHome.GetSafeNormal2D() : FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), 0.f).GetSafeNormal2D();
			}
			const float Len = Now < SpookUntil ? Rand.FRandRange(90.f, 140.f) : Rand.FRandRange(30.f, 70.f);
			HopFrom = GetActorLocation();
			HopTo = HopFrom + Dir * Len;
			HopDur = Now < SpookUntil ? 0.28f : 0.4f;
			HopT = 0.f;
			SetActorRotation(Dir.Rotation());
		}
		break;
	}
	default: break;
	}
}
