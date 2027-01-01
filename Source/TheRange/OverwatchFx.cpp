#include "OverwatchFx.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "OverwatchBallistics.h"
#include "OverwatchGame.h"
#include "RollDebris.h"
#include "TheRange.h"

namespace
{
	TAutoConsoleVariable<float> CvFx(TEXT("ow.Fx"), 1.f, TEXT("Effects density scale (0 = none)."));
	TAutoConsoleVariable<float> CvFxFlash(TEXT("ow.FxFlash"), 40000.f, TEXT("Muzzle light intensity for two frames."));
	TAutoConsoleVariable<int32> CvFxCards(TEXT("ow.FxCards"), 320, TEXT("Card pool size (the ambient smoke and dust take ~60 of them)."));
	TAutoConsoleVariable<float> CvFxScale(TEXT("ow.FxScale"), 2.2f, TEXT("Size and hang-time scale on what happens at the target (impact dirt, sparks, blood, bursts, blasts). The splash is the spotter's whole job: it has to read at 25x from 1500 m."));
	TAutoConsoleVariable<int32> CvFxCensus(TEXT("ow.FxCensus"), 0, TEXT("1 = log every visible card and spike four times a second (what is that square?)."));

	constexpr float SmokeCardMax = 96.f;
	const FLinearColor SmokeGrey(0.58f, 0.58f, 0.60f);
	const FLinearColor DustTan(0.64f, 0.54f, 0.38f);
	const FLinearColor DustDark(0.46f, 0.38f, 0.27f);
	const FLinearColor FlashHot(1.0f, 0.78f, 0.42f);
	const FLinearColor FlashCore(1.0f, 0.95f, 0.80f);
	const FLinearColor Spark(1.0f, 0.82f, 0.50f);
	const FLinearColor SteelGrey(0.50f, 0.50f, 0.52f);
}

AOverwatchFx::AOverwatchFx()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;   // after the pawns have moved: the cards face this frame's camera
	bReplicates = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Rand.Initialize(4242);
}

AOverwatchFx* AOverwatchFx::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<AOverwatchFx> It(World); It; ++It) { return *It; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AOverwatchFx* F = World->SpawnActor<AOverwatchFx>(AOverwatchFx::StaticClass(), FTransform::Identity, P);
	if (F) { F->Build(); F->SetActorTickEnabled(true); }
	return F;
}

void AOverwatchFx::Build()
{
	if (bBuilt) { return; }
	bBuilt = true;
	PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	MistMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Mist.M_KotH_Mist"));
	BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* CardMat = MistMat ? MistMat.Get() : BaseMaterial.Get();
	UE_LOG(LogTheRange, Display, TEXT("OW fx: mist material %s"), MistMat ? TEXT("loaded") : TEXT("MISSING (run make_look): flat cards"));

	const int32 N = FMath::Clamp(CvFxCards.GetValueOnGameThread(), 16, 256);
	for (int32 I = 0; I < N; ++I)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Card%d"), I));
		C->SetStaticMesh(PlaneMesh);
		C->SetupAttachment(RootComponent);
		C->SetAbsolute(true, true, true);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetVisibility(false);
		if (CardMat)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(CardMat, this);
			M->SetVectorParameterValue(TEXT("Color"), SmokeGrey);
			M->SetVectorParameterValue(TEXT("Edge"), SmokeGrey * 0.85f);
			M->SetScalarParameterValue(TEXT("Seed"), float(I) * 7.3f);
			M->SetScalarParameterValue(TEXT("Opacity"), 0.f);
			C->SetMaterial(0, M);
			CardPaint.Add(M);
		}
		else { CardPaint.Add(nullptr); }
		C->RegisterComponent();
		Cards.Add(C);
		Sim.Add(FCard());
	}

	// The flash star: nine thin emissive boxes on ROLL's block master (Emissive drives bloom), hidden until a shot.
	if (UMaterialInterface* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Roll/Block/M_RollBlock.M_RollBlock")))
	{
		SpikePaint = UMaterialInstanceDynamic::Create(Master, this);
		SpikePaint->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.62f, 0.22f));
		SpikePaint->SetVectorParameterValue(TEXT("BaseColor"), FLinearColor(1.0f, 0.62f, 0.22f));
		SpikePaint->SetScalarParameterValue(TEXT("TexStrength"), 0.f);
		SpikePaint->SetScalarParameterValue(TEXT("NormStrength"), 0.f);
		SpikePaint->SetScalarParameterValue(TEXT("Rough"), 1.f);
		SpikePaint->SetScalarParameterValue(TEXT("Metal"), 0.f);
		SpikePaint->SetScalarParameterValue(TEXT("Emissive"), 12.f);
	}
	else if (BaseMaterial)
	{
		SpikePaint = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		SpikePaint->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.62f, 0.22f));
	}
	for (int32 I = 0; I < 9; ++I)
	{
		UStaticMeshComponent* S = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Spike%d"), I));
		S->SetStaticMesh(CubeMesh);
		S->SetupAttachment(RootComponent);
		S->SetAbsolute(true, true, true);
		S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		S->SetCastShadow(false);
		S->SetVisibility(false);
		if (SpikePaint) { S->SetMaterial(0, SpikePaint); }
		S->RegisterComponent();
		Spikes.Add(S);
	}

	Light = NewObject<UPointLightComponent>(this, TEXT("MuzzleLight"));
	Light->SetupAttachment(RootComponent);
	Light->SetAbsolute(true, true, true);
	Light->SetIntensity(0.f);
	Light->SetLightColor(FlashHot);
	Light->SetAttenuationRadius(1600.f);
	Light->SetCastShadows(false);
	Light->RegisterComponent();
}

int32 AOverwatchFx::Spawn(const FCard& C)
{
	if (Cards.Num() == 0) { return -1; }
	const int32 I = Next++ % Cards.Num();
	Sim[I] = C;
	Sim[I].Age = 0.f;
	Cards[I]->SetWorldLocation(C.Pos);
	Cards[I]->SetRelativeScale3D(FVector(C.Size0 / 100.f));
	Cards[I]->SetVisibility(true);
	if (CardPaint[I])
	{
		CardPaint[I]->SetVectorParameterValue(TEXT("Color"), C.Color);
		CardPaint[I]->SetVectorParameterValue(TEXT("Edge"), C.Color * 0.8f);
		CardPaint[I]->SetScalarParameterValue(TEXT("Seed"), Rand.FRandRange(0.f, 60.f));
		CardPaint[I]->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		CardPaint[I]->SetVectorParameterValue(TEXT("BaseColor"), C.Color);
	}
	return I;
}

void AOverwatchFx::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	if (!bTickSeen) { bTickSeen = true; UE_LOG(LogTheRange, Display, TEXT("OW fx: ticking (%d cards)."), Cards.Num()); }

	for (int32 I = Later.Num() - 1; I >= 0; --I)
	{
		FLater& L = Later[I];
		L.T -= Dt;
		if (L.T > 0.f) { continue; }
		// A low ring of fines rolling out from the strike, ground-hugging, slow to go.
		for (int32 J = 0; J < 6; ++J)
		{
			const float A = Rand.FRandRange(0.f, 2.f * PI);
			const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
			FCard C; C.Life = Rand.FRandRange(3.5f, 5.5f) * FMath::Sqrt(FMath::Max(L.Scale, 0.2f)); C.Attack = 0.2f; C.Peak = 0.32f; C.Drag = 2.f; C.Rise = 6.f; C.Roll = Rand.FRandRange(-0.2f, 0.2f);
			C.Color = L.Color; C.Pos = L.At + L.N * 25.f * L.Scale + Out * Rand.FRandRange(20.f, 70.f) * L.Scale;
			C.Vel = Out * Rand.FRandRange(60.f, 140.f) * L.Scale;
			C.Size0 = Rand.FRandRange(80.f, 130.f) * L.Scale; C.Size1 = Rand.FRandRange(280.f, 420.f) * L.Scale;
			Spawn(C);
		}
		Later.RemoveAtSwap(I);
	}

	if (LightFrames > 0.f)
	{
		LightFrames -= 1.f;
		if (LightFrames <= 0.f)
		{
			if (Light) { Light->SetIntensity(0.f); }
			for (UStaticMeshComponent* S : Spikes) { if (S) { S->SetVisibility(false); } }
		}
	}

	FVector CamAt = FVector::ZeroVector;
	if (APlayerController* Pc = GetWorld()->GetFirstPlayerController()) { if (Pc->PlayerCameraManager) { CamAt = Pc->PlayerCameraManager->GetCameraLocation(); } }

	if (CvFxCensus.GetValueOnGameThread() != 0)
	{
		CensusAt += Dt;
		if (CensusAt >= 0.25f)
		{
			CensusAt = 0.f;
			int32 Vis = 0;
			for (int32 I = 0; I < Cards.Num(); ++I)
			{
				if (!Cards[I]->IsVisible()) { continue; }
				++Vis;
				const FCard& C = Sim[I];
				if (Vis <= 12) { UE_LOG(LogTheRange, Display, TEXT("OW census: card %d age %.2f/%.2f size %.0f col %.2f %.2f %.2f dist %.0f"), I, C.Age, C.Life, FMath::Lerp(C.Size0, C.Size1, FMath::Sqrt(FMath::Clamp(C.Age / C.Life, 0.f, 1.f))), C.Color.R, C.Color.G, C.Color.B, FVector::Dist(C.Pos, CamAt)); }
			}
			int32 SpVis = 0; for (UStaticMeshComponent* S : Spikes) { if (S && S->IsVisible()) { ++SpVis; } }
			UE_LOG(LogTheRange, Display, TEXT("OW census: %d cards visible, %d spikes visible, light %.0f"), Vis, SpVis, Light ? Light->Intensity : -1.f);
		}
	}

	for (int32 I = 0; I < Sim.Num(); ++I)
	{
		FCard& C = Sim[I];
		if (C.Age > C.Life) { continue; }
		C.Age += Dt;
		const float A = C.Age / C.Life;
		if (A >= 1.f) { Cards[I]->SetVisibility(false); C.Age = 99.f; continue; }

		FVector Air = FVector(0.f, 0.f, C.Rise);
		if (C.bWind) { Air += OverwatchBallistics::WindAt(C.Pos, C.Pos, FVector::ForwardVector) * 100.f; }
		C.Vel += (Air - C.Vel) * FMath::Clamp(C.Drag * Dt, 0.f, 1.f);
		C.Vel.Z -= C.Gravity * Dt;
		C.Pos += C.Vel * Dt;
		Cards[I]->SetWorldLocation(C.Pos);

		const float Size = FMath::Lerp(C.Size0, C.Size1, FMath::Sqrt(A));
		Cards[I]->SetRelativeScale3D(FVector(Size / 100.f));
		const FQuat Face = C.bFlat ? FQuat::Identity : FRotationMatrix::MakeFromZ((CamAt - C.Pos).GetSafeNormal()).ToQuat();
		Cards[I]->SetWorldRotation((Face * FQuat(FVector::UpVector, float(I) * 1.7f + C.Age * C.Roll)).Rotator());
		if (CardPaint[I])
		{
			const float Op = C.Peak * FMath::Min(1.f, A / FMath::Max(C.Attack, 0.001f)) * (1.f - A) * CvFx.GetValueOnGameThread();
			CardPaint[I]->SetScalarParameterValue(TEXT("Opacity"), FMath::Clamp(Op, 0.f, 1.f));
		}
	}
}

void AOverwatchFx::MuzzleBlast(const FVector& Muzzle, const FVector& Dir, const FVector& Right)
{
	Build();
	const float K = CvFx.GetValueOnGameThread();
	if (K <= 0.f) { return; }

	// Flash: a star of emissive spikes off the brake - a long tongue forward, two diagonals, two side jets (what a brake does),
	// two short verticals, two stubs - each with its own length and a random roll about the bore, lit for two frames with the light.
	{
		const FVector Up = FVector::CrossProduct(Dir, Right).GetSafeNormal();
		const float Roll = Rand.FRandRange(0.f, 2.f * PI);
		const FVector R2 = Right * FMath::Cos(Roll) + Up * FMath::Sin(Roll);
		const FVector U2 = Up * FMath::Cos(Roll) - Right * FMath::Sin(Roll);
		struct FSpike { FVector Axis; float Len, Thick, Back; };
		const FSpike Set[9] = {
			{ Dir, 62.f, 5.f, 0.f },
			{ (Dir * 2.f + R2).GetSafeNormal(), 36.f, 3.f, 0.f }, { (Dir * 2.f - R2).GetSafeNormal(), 36.f, 3.f, 0.f },
			{ Right, 30.f, 3.5f, 0.f }, { -Right, 30.f, 3.5f, 0.f },
			{ (Dir + U2).GetSafeNormal(), 22.f, 2.5f, 0.f }, { (Dir - U2).GetSafeNormal(), 22.f, 2.5f, 0.f },
			{ U2, 14.f, 2.5f, 0.f }, { -U2, 14.f, 2.5f, 0.f },
		};
		for (int32 I = 0; I < 9 && I < Spikes.Num(); ++I)
		{
			UStaticMeshComponent* S = Spikes[I];
			if (!S) { continue; }
			const float Len = Set[I].Len * Rand.FRandRange(0.7f, 1.3f);
			const float Th = Set[I].Thick * Rand.FRandRange(0.8f, 1.2f);
			S->SetWorldLocation(Muzzle + Dir * 2.f + Set[I].Axis * (Len * 0.5f));
			S->SetWorldRotation(FRotationMatrix::MakeFromX(Set[I].Axis).Rotator());
			S->SetWorldScale3D(FVector(Len, Th, Th) / 100.f);
			S->SetVisibility(true);
		}
		// A soft glow behind the star, faint, so the bloom has something to sit on.
		FCard F; F.Life = 0.07f; F.Attack = 0.01f; F.Peak = 0.3f; F.Drag = 0.f; F.bWind = false; F.Roll = 0.f;
		F.Color = FlashHot; F.Pos = Muzzle + Dir * 16.f; F.Size0 = 30.f; F.Size1 = 44.f; Spawn(F);
	}
	if (Light)
	{
		Light->SetWorldLocation(Muzzle + Dir * 20.f);
		Light->SetAttenuationRadius(1600.f);
		Light->SetIntensity(CvFxFlash.GetValueOnGameThread());
	}
	LightFrames = 2.f;

	// Muzzle smoke: forward plume and the two side plumes, grey, 2.8 s, settles into the wind and rises a little.
	const int32 Fwd = FMath::RoundToInt(9.f * K), Side = FMath::RoundToInt(5.f * K);
	for (int32 I = 0; I < Fwd; ++I)
	{
		FCard S; S.Life = Rand.FRandRange(2.2f, 3.2f); S.Attack = 0.05f; S.Peak = 0.42f; S.Drag = 2.8f; S.Rise = 14.f; S.Roll = Rand.FRandRange(-0.6f, 0.6f);
		S.Color = SmokeGrey; S.Pos = Muzzle + Dir * Rand.FRandRange(4.f, 40.f) + Right * Rand.FRandRange(-6.f, 6.f);
		S.Vel = Dir * Rand.FRandRange(180.f, 460.f) + Right * Rand.FRandRange(-50.f, 50.f) + FVector(0.f, 0.f, Rand.FRandRange(10.f, 40.f));
		S.Size0 = Rand.FRandRange(12.f, 22.f); S.Size1 = Rand.FRandRange(80.f, 130.f);
		Spawn(S);
	}
	for (int32 I = 0; I < Side * 2; ++I)
	{
		const float Sg = (I & 1) ? 1.f : -1.f;
		FCard S; S.Life = Rand.FRandRange(1.8f, 2.6f); S.Attack = 0.05f; S.Peak = 0.38f; S.Drag = 3.2f; S.Rise = 12.f; S.Roll = Rand.FRandRange(-0.6f, 0.6f);
		S.Color = SmokeGrey; S.Pos = Muzzle + Right * Sg * Rand.FRandRange(8.f, 24.f) + Dir * Rand.FRandRange(0.f, 10.f);
		S.Vel = Right * Sg * Rand.FRandRange(160.f, 340.f) + Dir * Rand.FRandRange(0.f, 80.f) + FVector(0.f, 0.f, Rand.FRandRange(0.f, 30.f));
		S.Size0 = Rand.FRandRange(10.f, 18.f); S.Size1 = Rand.FRandRange(60.f, 100.f);
		Spawn(S);
	}

	// Ground dust: prone, the brake sits a hand above the dirt and the blast throws it forward and out to the sides.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(OverwatchFxGround), true);
	for (TActorIterator<APawn> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }
	if (GetWorld()->LineTraceSingleByChannel(Hit, Muzzle, Muzzle - FVector(0.f, 0.f, 160.f), ECC_Visibility, Params) && Hit.bBlockingHit)
	{
		const FVector G = Hit.ImpactPoint;
		const int32 Dust = FMath::RoundToInt(16.f * K);
		for (int32 I = 0; I < Dust; ++I)
		{
			FCard D; D.Life = Rand.FRandRange(1.6f, 2.6f); D.Attack = 0.06f; D.Peak = 0.62f; D.Drag = 2.2f; D.Rise = 6.f; D.Gravity = 25.f; D.Roll = Rand.FRandRange(-0.5f, 0.5f);
			D.Color = (I & 3) ? DustTan : DustDark;
			D.Pos = G + Dir * Rand.FRandRange(10.f, 150.f) + Right * Rand.FRandRange(-90.f, 90.f) + FVector(0.f, 0.f, Rand.FRandRange(5.f, 25.f));
			D.Vel = Dir * Rand.FRandRange(90.f, 300.f) + Right * Rand.FRandRange(-160.f, 160.f) + FVector(0.f, 0.f, Rand.FRandRange(40.f, 120.f));
			D.Size0 = Rand.FRandRange(25.f, 45.f); D.Size1 = Rand.FRandRange(150.f, 260.f);
			Spawn(D);
		}
	}
}

void AOverwatchFx::Impact(const FVector& At, const FVector& Normal, const FVector& RoundDir, bool bSteel, bool bIncendiary)
{
	Build();
	const float K = CvFx.GetValueOnGameThread();
	if (K <= 0.f) { return; }
	const float X = FMath::Max(CvFxScale.GetValueOnGameThread(), 0.2f);
	const FVector N = Normal.GetSafeNormal();
	const FVector Reflect = (RoundDir - 2.f * FVector::DotProduct(RoundDir, N) * N).GetSafeNormal();

	// An incendiary round on something hard: a white-hot flash at the face and a short orange bloom, the tell a spotter reads
	// at 1500 m (controls audit CTL-3: it splashed like ball). Dirt takes it with a smaller flash.
	if (bIncendiary)
	{
		const float Hard = bSteel ? 1.f : 0.5f;
		FCard F; F.Life = 0.12f; F.Attack = 0.05f; F.Peak = 1.f; F.Drag = 0.f; F.bWind = false; F.Roll = 0.f;
		F.Color = FLinearColor(1.f, 0.95f, 0.8f); F.Pos = At + N * 5.f; F.Size0 = 60.f * X * Hard; F.Size1 = 140.f * X * Hard;
		Spawn(F);
		const int32 Blooms = FMath::RoundToInt(4.f * K * Hard);
		for (int32 I = 0; I < Blooms; ++I)
		{
			FCard B; B.Life = Rand.FRandRange(0.3f, 0.6f); B.Attack = 0.05f; B.Peak = 0.9f; B.Drag = 2.f; B.Rise = 60.f; B.bWind = true;
			B.Color = FLinearColor(1.f, 0.45f, 0.08f); B.Pos = At + N * 8.f + FVector(Rand.FRandRange(-10.f, 10.f), Rand.FRandRange(-10.f, 10.f), Rand.FRandRange(0.f, 10.f)) * X;
			B.Vel = (N + FVector(Rand.FRandRange(-0.4f, 0.4f), Rand.FRandRange(-0.4f, 0.4f), 0.3f)) * Rand.FRandRange(80.f, 200.f) * X;
			B.Size0 = 25.f * X; B.Size1 = 70.f * X;
			Spawn(B);
		}
	}

	if (bSteel)
	{
		// Sparks: tiny hot cards thrown off the face under gravity, a quarter second. Then a grey puff that hangs.
		const int32 Sparks = FMath::RoundToInt(10.f * K);
		for (int32 I = 0; I < Sparks; ++I)
		{
			FCard S; S.Life = Rand.FRandRange(0.25f, 0.5f) * FMath::Sqrt(X); S.Attack = 0.02f; S.Peak = 1.f; S.Drag = 0.4f; S.Gravity = 980.f; S.bWind = false; S.Roll = 0.f;
			S.Color = Spark; S.Pos = At + N * 3.f;
			S.Vel = (Reflect * Rand.FRandRange(0.3f, 1.f) + N * Rand.FRandRange(0.2f, 1.f) + FVector(Rand.FRandRange(-0.5f, 0.5f), Rand.FRandRange(-0.5f, 0.5f), Rand.FRandRange(0.f, 0.6f))).GetSafeNormal() * Rand.FRandRange(350.f, 800.f) * FMath::Sqrt(X);
			S.Size0 = 9.f * X; S.Size1 = 3.f * X;
			Spawn(S);
		}
		const int32 Puffs = FMath::RoundToInt(5.f * K);
		for (int32 I = 0; I < Puffs; ++I)
		{
			FCard P; P.Life = Rand.FRandRange(1.4f, 2.4f) * FMath::Sqrt(X); P.Attack = 0.06f; P.Peak = 0.5f; P.Drag = 3.f; P.Rise = 10.f; P.Roll = Rand.FRandRange(-0.6f, 0.6f);
			P.Color = SteelGrey; P.Pos = At + N * Rand.FRandRange(2.f, 12.f);
			P.Vel = N * Rand.FRandRange(60.f, 160.f) + Reflect * Rand.FRandRange(0.f, 80.f);
			P.Size0 = Rand.FRandRange(10.f, 18.f) * X; P.Size1 = Rand.FRandRange(50.f, 90.f) * X;
			Spawn(P);
		}
		return;
	}

	// Dirt: a column thrown up and forward along the round's line, falling back under gravity, and a wide cloud that hangs on
	// the wind. Coloured by what it hit (rock kicks less dust and greyer, the wadi kicks pale straw), shaped by the angle it
	// arrived at: a steep round throws a tall narrow column, a grazing one skips and drags a long low plume downrange.
	float RockW = 0.f;
	const FLinearColor Soil = SoilAt(At, RockW);
	const FLinearColor SoilDark(Soil.R * 0.72f, Soil.G * 0.72f, Soil.B * 0.72f, 1.f);
	const float Steep = FMath::Clamp(FMath::Abs(FVector::DotProduct(RoundDir.GetSafeNormal(), N)), 0.f, 1.f);   // 1 = straight in, ~0.1 = grazing
	const float Tall = FMath::Lerp(0.45f, 1.25f, Steep);
	const float Long = FMath::Lerp(2.2f, 0.6f, Steep);
	const float Fines = FMath::Lerp(1.f, 0.45f, RockW);
	const int32 Thrown = FMath::RoundToInt(18.f * K * FMath::Lerp(1.f, 0.7f, RockW));
	for (int32 I = 0; I < Thrown; ++I)
	{
		FCard D; D.Life = Rand.FRandRange(1.8f, 3.0f) * FMath::Sqrt(X); D.Attack = 0.05f; D.Peak = 0.75f * FMath::Lerp(1.f, 0.8f, RockW); D.Drag = 1.2f; D.Gravity = 260.f; D.Roll = Rand.FRandRange(-0.8f, 0.8f);
		D.Color = (I & 3) ? Soil : SoilDark; D.Pos = At + N * Rand.FRandRange(5.f, 30.f) * X;
		D.Vel = (N * Rand.FRandRange(220.f, 520.f) * Tall + Reflect * Rand.FRandRange(40.f, 220.f) * Long + FVector(Rand.FRandRange(-120.f, 120.f), Rand.FRandRange(-120.f, 120.f), 0.f)) * FMath::Sqrt(X);
		D.Size0 = Rand.FRandRange(30.f, 60.f) * X; D.Size1 = Rand.FRandRange(160.f, 320.f) * X;
		Spawn(D);
	}
	const int32 Hang = FMath::RoundToInt(7.f * K * Fines);
	for (int32 I = 0; I < Hang; ++I)
	{
		FCard H; H.Life = Rand.FRandRange(4.f, 6.5f) * FMath::Sqrt(X); H.Attack = 0.12f; H.Peak = 0.4f; H.Drag = 2.5f; H.Rise = 18.f; H.Roll = Rand.FRandRange(-0.3f, 0.3f);
		H.Color = Soil; H.Pos = At + N * Rand.FRandRange(40.f, 120.f) * X + FVector(Rand.FRandRange(-60.f, 60.f), Rand.FRandRange(-60.f, 60.f), 0.f) * X + Reflect * Rand.FRandRange(0.f, 150.f) * (Long - 0.6f) * X;
		H.Vel = N * Rand.FRandRange(40.f, 120.f) * X;
		H.Size0 = Rand.FRandRange(120.f, 180.f) * X; H.Size1 = Rand.FRandRange(360.f, 520.f) * X;
		Spawn(H);
	}
	// The fines come back down a beat later and roll out low around the strike: at 25x that second bloom is what tells a
	// spotter where the round actually went in, after the column has already blown off.
	Later.Add({ At, N, Soil, X * Fines, float(Rand.FRandRange(0.35f, 0.6f)) });
}

FLinearColor AOverwatchFx::SoilAt(const FVector& At, float& OutRock) const
{
	OutRock = 0.f;
	const AOverwatchRange* R = nullptr;
	if (UWorld* W = GetWorld()) { for (TActorIterator<AOverwatchRange> It(W); It; ++It) { R = *It; break; } }
	if (!R) { return DustTan; }
	const FLinearColor Mix = R->SurfaceMix(At.X, At.Y);
	// Only trust the layer weights when the strike is on the ground itself; a berm, wall or rock above it keeps plain dirt.
	if (FMath::Abs(At.Z - R->GroundZ(At.X, At.Y)) > 150.0) { return DustTan; }
	OutRock = Mix.R;
	const FLinearColor Rock(0.50f, 0.48f, 0.45f), Straw(0.72f, 0.64f, 0.45f), Track(0.48f, 0.40f, 0.29f);
	FLinearColor C = FMath::Lerp(DustTan, Rock, Mix.R);
	C = FMath::Lerp(C, Straw, Mix.G * 0.7f);
	C = FMath::Lerp(C, Track, Mix.B * 0.6f);
	return C;
}

void AOverwatchFx::Smoke(const FVector& At, float Scale, const FLinearColor& Color)
{
	Build();
	if (CvFx.GetValueOnGameThread() <= 0.f) { return; }
	// One puff, born small and dense at the source, swelling and thinning as it rises; the drag toward the air is what bends
	// the column downwind. A new one every third of a second reads as a standing column from 1500 m.
	FCard S; S.Life = Rand.FRandRange(7.f, 10.f); S.Attack = 0.05f; S.Peak = 0.42f; S.Drag = 1.4f; S.Rise = Rand.FRandRange(70.f, 110.f) * Scale; S.Roll = Rand.FRandRange(-0.25f, 0.25f);
	S.Color = Color; S.Pos = At + FVector(Rand.FRandRange(-15.f, 15.f), Rand.FRandRange(-15.f, 15.f), 0.f) * Scale;
	S.Vel = FVector(0.f, 0.f, Rand.FRandRange(80.f, 140.f) * Scale);
	S.Size0 = Rand.FRandRange(50.f, 80.f) * Scale; S.Size1 = Rand.FRandRange(420.f, 640.f) * Scale;
	Spawn(S);
}

void AOverwatchFx::Dust(const FVector& At, float Scale)
{
	Build();
	if (CvFx.GetValueOnGameThread() <= 0.f) { return; }
	FCard D; D.Life = Rand.FRandRange(5.f, 8.f); D.Attack = 0.25f; D.Peak = 0.16f; D.Drag = 0.9f; D.Rise = 12.f; D.Roll = Rand.FRandRange(-0.15f, 0.15f);
	D.Color = DustTan; D.Pos = At + FVector(0.f, 0.f, Rand.FRandRange(60.f, 180.f) * Scale);
	D.Vel = FVector::ZeroVector;
	D.Size0 = Rand.FRandRange(300.f, 500.f) * Scale; D.Size1 = Rand.FRandRange(900.f, 1500.f) * Scale;
	Spawn(D);
}

void AOverwatchFx::Burst(const FVector& At, const FVector& RoundDir)
{
	Build();
	const float K = CvFx.GetValueOnGameThread();
	if (K <= 0.f) { return; }
	const float X = FMath::Max(CvFxScale.GetValueOnGameThread(), 0.2f);
	const FVector D = RoundDir.GetSafeNormal();
	const FLinearColor Spray(0.80f, 0.88f, 0.92f);
	// Exit fan: a cone of fast droplets out the far side under gravity; entry side gets a little back-spray.
	const int32 N = FMath::RoundToInt(24.f * K);
	for (int32 I = 0; I < N; ++I)
	{
		FCard S; S.Life = Rand.FRandRange(0.6f, 1.3f) * FMath::Sqrt(X); S.Attack = 0.03f; S.Peak = 0.8f; S.Drag = 0.6f; S.Gravity = 980.f; S.bWind = false; S.Roll = Rand.FRandRange(-2.f, 2.f);
		S.Color = Spray; S.Pos = At + D * Rand.FRandRange(2.f, 12.f);
		const FVector J(Rand.FRandRange(-0.6f, 0.6f), Rand.FRandRange(-0.6f, 0.6f), Rand.FRandRange(-0.3f, 0.8f));
		S.Vel = (D + J).GetSafeNormal() * Rand.FRandRange(250.f, 700.f) * FMath::Sqrt(X);
		S.Size0 = Rand.FRandRange(6.f, 12.f) * X; S.Size1 = Rand.FRandRange(20.f, 40.f) * X;
		Spawn(S);
	}
	for (int32 I = 0; I < 4; ++I)
	{
		FCard B; B.Life = 0.5f; B.Attack = 0.05f; B.Peak = 0.5f; B.Drag = 1.f; B.Gravity = 980.f; B.bWind = false;
		B.Color = Spray; B.Pos = At - D * 4.f; B.Vel = (-D + FVector(0.f, 0.f, 0.5f)).GetSafeNormal() * Rand.FRandRange(150.f, 300.f);
		B.Size0 = 6.f; B.Size1 = 18.f;
		Spawn(B);
	}
	// The mist that hangs where the bottle was.
	for (int32 I = 0; I < 6; ++I)
	{
		FCard M; M.Life = Rand.FRandRange(2.f, 3.5f) * FMath::Sqrt(X); M.Attack = 0.1f; M.Peak = 0.4f; M.Drag = 3.f; M.Rise = 8.f;
		M.Color = Spray; M.Pos = At + FVector(Rand.FRandRange(-10.f, 10.f), Rand.FRandRange(-10.f, 10.f), Rand.FRandRange(-5.f, 15.f));
		M.Vel = D * Rand.FRandRange(20.f, 80.f);
		M.Size0 = 20.f * X; M.Size1 = Rand.FRandRange(70.f, 110.f) * X;
		Spawn(M);
	}
}

void AOverwatchFx::Blood(const FVector& At, const FVector& RoundDir)
{
	Build();
	const float K = CvFx.GetValueOnGameThread();
	if (K <= 0.f) { return; }
	const float X = FMath::Max(CvFxScale.GetValueOnGameThread(), 0.2f);
	const FVector D = RoundDir.GetSafeNormal();
	const FLinearColor Dark(0.30f, 0.03f, 0.03f);
	const int32 N = FMath::RoundToInt(14.f * K);
	for (int32 I = 0; I < N; ++I)
	{
		FCard S; S.Life = Rand.FRandRange(0.45f, 1.f) * FMath::Sqrt(X); S.Attack = 0.03f; S.Peak = 0.85f; S.Drag = 0.8f; S.Gravity = 980.f; S.bWind = false; S.Roll = Rand.FRandRange(-2.f, 2.f);
		S.Color = Dark; S.Pos = At + D * Rand.FRandRange(4.f, 16.f);
		const FVector J(Rand.FRandRange(-0.5f, 0.5f), Rand.FRandRange(-0.5f, 0.5f), Rand.FRandRange(-0.2f, 0.6f));
		S.Vel = (D + J).GetSafeNormal() * Rand.FRandRange(200.f, 600.f) * FMath::Sqrt(X);
		S.Size0 = Rand.FRandRange(5.f, 10.f) * X; S.Size1 = Rand.FRandRange(14.f, 30.f) * X;
		Spawn(S);
	}
}

void AOverwatchFx::Explosion(const FVector& At, float Scale)
{
	Build();
	const float K = CvFx.GetValueOnGameThread();
	if (K <= 0.f) { return; }
	const float S = FMath::Max(Scale, 0.2f) * FMath::Max(CvFxScale.GetValueOnGameThread(), 0.2f) * 0.8f;

	// The star, eight times the muzzle's, for three frames with a big light.
	{
		const float Roll = Rand.FRandRange(0.f, 2.f * PI);
		for (int32 I = 0; I < Spikes.Num(); ++I)
		{
			UStaticMeshComponent* Sp = Spikes[I];
			if (!Sp) { continue; }
			const float A = Roll + I * (2.f * PI / 9.f);
			const FVector Axis = (FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * FMath::Cos(I * 0.7f) + FVector::UpVector * FMath::Abs(FMath::Sin(I * 0.7f)) + FVector(0.f, 0.f, 0.3f)).GetSafeNormal();
			const float Len = Rand.FRandRange(180.f, 420.f) * S;
			Sp->SetWorldLocation(At + Axis * (Len * 0.5f));
			Sp->SetWorldRotation(FRotationMatrix::MakeFromX(Axis).Rotator());
			Sp->SetWorldScale3D(FVector(Len, 14.f * S, 14.f * S) / 100.f);
			Sp->SetVisibility(true);
		}
		if (Light) { Light->SetWorldLocation(At + FVector(0.f, 0.f, 120.f * S)); Light->SetAttenuationRadius(6000.f * S); Light->SetIntensity(CvFxFlash.GetValueOnGameThread() * 12.f * S); }
		LightFrames = 3.f;
	}
	// Fireball: orange cards, fast up and out, short, then they go dark.
	const int32 Fire = FMath::RoundToInt(14.f * K);
	for (int32 I = 0; I < Fire; ++I)
	{
		FCard F; F.Life = Rand.FRandRange(0.35f, 0.7f); F.Attack = 0.05f; F.Peak = 0.85f; F.Drag = 2.f; F.Rise = 300.f; F.bWind = false; F.Roll = Rand.FRandRange(-1.5f, 1.5f);
		F.Color = FLinearColor(1.0f, Rand.FRandRange(0.35f, 0.6f), 0.08f);
		F.Pos = At + FVector(Rand.FRandRange(-30.f, 30.f), Rand.FRandRange(-30.f, 30.f), Rand.FRandRange(0.f, 60.f)) * S;
		F.Vel = (FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(0.6f, 1.6f))).GetSafeNormal() * Rand.FRandRange(300.f, 800.f) * S;
		F.Size0 = 60.f * S; F.Size1 = Rand.FRandRange(220.f, 360.f) * S;
		Spawn(F);
	}
	// The shock ring: one flat card on the ground, out to 25 m in half a second.
	{
		FCard R; R.Life = 0.5f; R.Attack = 0.02f; R.Peak = 0.45f; R.Drag = 0.f; R.bWind = false; R.bFlat = true; R.Roll = 0.f;
		R.Color = FLinearColor(0.9f, 0.88f, 0.8f); R.Pos = At + FVector(0.f, 0.f, 30.f);
		R.Size0 = 150.f * S; R.Size1 = 2600.f * S;
		Spawn(R);
	}
	// Dust dome: a lot of it, slow, hangs for seconds and leans with the wind.
	const int32 Dust = FMath::RoundToInt(36.f * K);
	for (int32 I = 0; I < Dust; ++I)
	{
		FCard D; D.Life = Rand.FRandRange(3.f, 6.f); D.Attack = 0.08f; D.Peak = 0.6f; D.Drag = 1.4f; D.Rise = 25.f; D.Gravity = 40.f; D.Roll = Rand.FRandRange(-0.4f, 0.4f);
		D.Color = (I & 3) ? DustTan : DustDark;
		D.Pos = At + FVector(Rand.FRandRange(-60.f, 60.f), Rand.FRandRange(-60.f, 60.f), Rand.FRandRange(0.f, 80.f)) * S;
		D.Vel = (FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(0.3f, 1.4f))).GetSafeNormal() * Rand.FRandRange(250.f, 700.f) * S;
		D.Size0 = Rand.FRandRange(80.f, 140.f) * S; D.Size1 = Rand.FRandRange(400.f, 700.f) * S;
		Spawn(D);
	}
	// Thrown dirt: physics chunks out of the crater.
	for (int32 I = 0; I < 8; ++I)
	{
		const FVector V = (FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(1.f, 2.5f))).GetSafeNormal() * Rand.FRandRange(900.f, 1800.f) * S;
		Chunk(At + FVector(0.f, 0.f, 20.f), FVector(Rand.FRandRange(10.f, 28.f), Rand.FRandRange(10.f, 28.f), Rand.FRandRange(8.f, 20.f)) * S, FLinearColor(0.30f, 0.24f, 0.16f), 1200.f, V);
	}
}

void AOverwatchFx::Chunk(const FVector& At, const FVector& Size, const FLinearColor& Color, float MassGrams, const FVector& Velocity)
{
	ARollDebris* D = nullptr;
	if (Shells.Num() < 16)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		D = GetWorld()->SpawnActor<ARollDebris>(ARollDebris::StaticClass(), FTransform(FVector(0.f, 0.f, -100000.f)), P);
		if (!D) { return; }
		D->Mesh->SetStaticMesh(CubeMesh);
		if (BaseMaterial) { D->Paint = UMaterialInstanceDynamic::Create(BaseMaterial, D); D->Mesh->SetMaterial(0, D->Paint); }
		Shells.Add(D);
	}
	else
	{
		int32 Oldest = 0;
		for (int32 I = 1; I < Shells.Num(); ++I) { if (Shells[I]->BornAt < Shells[Oldest]->BornAt) { Oldest = I; } }
		D = Shells[Oldest];
	}
	D->Launch(At, FRotator(Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f), 0.f), Size, Color, MassGrams, Velocity,
		FVector(Rand.FRandRange(-700.f, 700.f), Rand.FRandRange(-700.f, 700.f), Rand.FRandRange(-700.f, 700.f)));
}

void AOverwatchFx::Brass(const FVector& Port, const FRotator& Rot, const FVector& Velocity)
{
	Build();
	ARollDebris* Shell = nullptr;
	if (Shells.Num() < 16)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Shell = GetWorld()->SpawnActor<ARollDebris>(ARollDebris::StaticClass(), FTransform(FVector(0.f, 0.f, -100000.f)), P);
		if (!Shell) { return; }
		Shell->Mesh->SetStaticMesh(CubeMesh);
		if (BaseMaterial) { Shell->Paint = UMaterialInstanceDynamic::Create(BaseMaterial, Shell); Shell->Mesh->SetMaterial(0, Shell->Paint); }
		Shells.Add(Shell);
	}
	else
	{
		int32 Oldest = 0;
		for (int32 I = 1; I < Shells.Num(); ++I) { if (Shells[I]->BornAt < Shells[Oldest]->BornAt) { Oldest = I; } }
		Shell = Shells[Oldest];
	}
	// .338 Norma case: 63.6 x 14.9 mm, ~24 g empty.
	Shell->Launch(Port, Rot, FVector(6.4f, 1.5f, 1.5f), FLinearColor(0.78f, 0.62f, 0.27f), 24.f, Velocity,
		FVector(Rand.FRandRange(-700.f, 700.f), Rand.FRandRange(-1500.f, 1500.f), Rand.FRandRange(-700.f, 700.f)));
}
