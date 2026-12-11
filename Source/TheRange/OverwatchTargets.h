#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverwatchTargets.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPhysicsConstraintComponent;
class UStaticMesh;
class UStaticMeshComponent;
class AOverwatchFx;

UENUM()
enum class EOverwatchTargetKind : uint8
{
	Gong,     // steel plate on a hinge: swings when hit
	Bottle,   // 2-liter on a post: bursts and flies
	Jug,      // binary exploding target on a stake: goes up, pushes the neighbours
	Mover,    // steel plate on a rail: lead practice
	Rabbit,   // hops about, spooks off impacts, tumbles when hit
	Dummy,    // multi-box silhouette on a post: a physics ragdoll when hit
};

/** What a hit on a target amounts to, for the shooter's feedback. */
UENUM()
enum class EOverwatchHitKind : uint8 { None, Dirt, Steel, Bottle, Boom, Critter, Body, Headshot };

/**
 * Something to shoot at. Server-spawned and replicated; each machine builds the same parts from Kind + Seed in BeginPlay.
 * The server resolves the hit (from the ballistics trace) and multicasts it; every client plays the reaction locally -
 * swings, bursts, blasts, tumbles and ragdolls are all cosmetic, so they can diverge a little between seats.
 */
UCLASS()
class THERANGE_API AOverwatchTarget : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchTarget();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Server: set before spawn finishes (SpawnActorDeferred + FinishSpawning). */
	void Init(EOverwatchTargetKind InKind, int32 InSeed, float InParamA = 0.f, float InParamB = 0.f);

	/** Server: a round arrived. Returns what it amounted to and the label for the pop. */
	EOverwatchHitKind TakeHit(const FHitResult& Hit, const FVector& Dir, float SpeedMs, FString& OutLabel);
	/** Server: a blast nearby - pushes, kills, topples. */
	void Blast(const FVector& From, float Radius, float Strength);
	/** Server: something landed near a rabbit. */
	void Spook(const FVector& From);

	EOverwatchTargetKind GetKind() const { return Kind; }
	bool IsAlive() const { return bAlive; }
	float RangeFromHideM() const { return GetActorLocation().Size2D() * 0.01f; }

private:
	void Build();
	UStaticMeshComponent* Part(const TCHAR* Name, USceneComponent* Parent, const FVector& Center, const FVector& Size, const FColor& Color, bool bCollide, const FRotator& Rot = FRotator::ZeroRotator);
	UMaterialInstanceDynamic* Paint(const FColor& Color, float Rough = 0.8f, float Emissive = 0.f);

	UFUNCTION(NetMulticast, Reliable) void MulticastHit(FVector_NetQuantize At, FVector_NetQuantizeNormal Dir, float Speed, uint8 HitKind, uint8 PartIndex);
	UFUNCTION(NetMulticast, Reliable) void MulticastBlast(FVector_NetQuantize From, float Strength);
	void React(const FVector& At, const FVector& Dir, float Speed, EOverwatchHitKind HitKind, int32 PartIndex);
	void Ragdoll(const FVector& At, const FVector& Impulse);

	UPROPERTY(Replicated) EOverwatchTargetKind Kind = EOverwatchTargetKind::Gong;
	UPROPERTY(Replicated) int32 Seed = 0;
	UPROPERTY(Replicated) float ParamA = 0.f;   // mover: half travel cm; rabbit: wander radius cm
	UPROPERTY(Replicated) float ParamB = 0.f;   // mover: speed cm/s
	UPROPERTY(Replicated) bool bAlive = true;
	UPROPERTY(Replicated) float CarriageY = 0.f;   // mover: where the carriage is on the rail

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> Master;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Paints;
	UPROPERTY() TArray<TObjectPtr<UPhysicsConstraintComponent>> Joints;
	UPROPERTY() TObjectPtr<USceneComponent> Hinge;       // gong: the plate swings on this
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Head;   // dummy / rabbit
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;   // the main hit part
	bool bBuilt = false;
	FRandomStream Rand;

	// Gong pendulum (local sim, kicked by the multicast).
	float SwingAngle = 0.f, SwingVel = 0.f, SwingAxis = 0.f;
	// Mover.
	float MoveT = 0.f;
	FVector MoveOrigin = FVector::ZeroVector;
	float FlipT = 99.f;
	// Rabbit.
	float HopT = 0.f, HopDur = 0.f, NextHop = 1.f;
	FVector HopFrom = FVector::ZeroVector, HopTo = FVector::ZeroVector;
	FVector HomeAt = FVector::ZeroVector;
	float SpookUntil = 0.f;
	FVector SpookFrom = FVector::ZeroVector;
	// Dummy.
	bool bRagdolled = false;
	float DeadAt = 0.f;
};

/** Ground height query the targets use to sit on the valley; set by the range when it builds. */
namespace OverwatchGround
{
	void Set(TFunction<double(double, double)> Fn);
	double Z(double X, double Y);
}
