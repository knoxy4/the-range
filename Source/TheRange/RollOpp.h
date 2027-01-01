#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RollOpp.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class URollWoundBuffer;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * An opp posted on the block: a mannequin body on physical-animation motors following an idle, so a hit shoves it and it
 * staggers back onto the pose; a kill lets the motors go over a third of a second and it crumples where it stood. Each
 * one is randomized at spawn (height, build, skin, clothes, mask, idle phase) so no two read as clones.
 */
UCLASS()
class THERANGE_API ARollOpp : public AActor
{
	GENERATED_BODY()

public:
	ARollOpp();
	virtual void Tick(float DeltaSeconds) override;

	/** Spawns the body. Seed decides the look. */
	void Build(int32 Seed, UStaticMesh* Cube, UMaterialInterface* BaseMaterial);
	/** A round arrived. Caliber: 1 = 9mm, 2 = 7.62. Returns true if it killed. */
	bool TakeHit(const FHitResult& Hit, const FVector& Dir, int32 Caliber, float Damage = -1.f);
	bool IsDead() const { return bDead; }
	float GetHealth() const { return Health; }
	USkeletalMeshComponent* GetMesh() const { return Mesh; }
	/** Kill-cam: the skin goes to glass (or hides, with no material), clothes and gun hide; off restores everything. */
	void SetXray(bool bOn, UMaterialInterface* XrayMat);
	bool IsArmed() const { return bArmed; }
	/** Wound buffer (entry dents, exit craters, runs): made on first use. Skin materials are fed by it. */
	URollWoundBuffer* GetWoundBuffer(bool bCreate);
	URollWoundBuffer* PeekWoundBuffer() const { return WoundBuf; }
	void SetRunner() { bRunner = true; }

	/** OVERWATCH: the body's number on the range, the same on every machine (each machine builds the bodies from the seed). */
	int32 RangeId = -1;
	static ARollOpp* FindRangeOpp(UWorld* World, int32 Id);
	/** OVERWATCH: a crack or a report it heard. It jogs 4-8 m to new ground, off the line it came from, then faces the hide
	 *  again. Seed picks the side and the distance, so every machine moves it the same way. */
	void Spook(const FVector& From, int32 Seed);

	/** M4: the block reacts. Called by the spawner each tick with the car and the current heat. */
	void TickBehavior(float Dt, AActor* Car, float Heat, float CarSpeed);
	enum class EState : uint8 { Posted, Alert, Running, Cover, Firing };
	EState State() const { return Mode; }

	// Blood pool shared by all opps: dark flattened boxes placed by the one that bled.
	static UStaticMeshComponent* SpawnBlood(UWorld* World, const FVector& At, const FVector& Normal, float Size, UStaticMesh* Cube, UMaterialInterface* BaseMaterial);

protected:
	virtual void BeginPlay() override;

private:
	UStaticMeshComponent* Attach(const TCHAR* Name, const FName& Bone, const FVector& Offset, const FRotator& Rot, const FVector& Size, const FLinearColor& Color);
	void Die(const FVector& Dir, const FName& Bone, float Impulse);
	/** The body answers a round: fold toward a torso wound, hand to it; a leg buckles. Spring forces run in Tick for 0.7 s. */
	void BeginReact(const FHitResult& Hit, const FVector& Dir, int32 Caliber, bool bKill);
	void TickReact(float Dt);
	/** gore8: the round's spray lands on the pad and on anything solid within ~5 m on the exit side, not only on a wall within 3.5 m. */
	void SpatterFloor(const FVector& From, const FVector& Dir, int32 Caliber, bool bKill);

	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Mesh;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Wear;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Paints;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TObjectPtr<URollWoundBuffer> WoundBuf;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Pool;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> SubPools;   // gore4: one pool under the torso, one under each exit (up to 2), merging at the edges
	TArray<FName> SubPoolBone;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> SavedSkin;
	bool bXray = false;

	FVector BodyScale = FVector::OneVector;
	float Health = 100.f;
	bool bDead = false;
	float DeadAt = 0.f;
	float MotorStrength = 0.f;   // dead: physics blend weight ramp
	FVector DeathImpulse = FVector::ZeroVector;
	FName DeathBone;
	bool bImpulsed = false;
	float StaggerUntil = 0.f;
	FName FlinchBone;
	float FlinchWeight = 0.f;
	float PoolSize = 0.f;
	float PoolArea = 0.f;          // cm^3 of blood on the floor (gore4), integrated from the wounds' bleed rate
	float PoolRelocAt = 0.f;
	float DeadReal = 0.f;          // gore8: real-time clock at death; the pool and the bleed run on it, not on the kill-cam's dilated world time
	float PoolDbgAt = -1e9f;
	// body reaction
	float ReactUntil = 0.f;
	FName ReactBone;               // bone the wound is on
	FName ReactArm;
	bool bReactKick = false;
	bool bPoolLiquid = false;
	FVector ReactLocal = FVector::ZeroVector;
	FName ReactHand;               // the hand that goes to it (torso hits)
	bool bReactLeg = false;
	float BornAt = 0.f;
	bool bReported = false;
	// M4 behaviour
	EState Mode = EState::Posted;
	FVector CoverSpot = FVector::ZeroVector;
	FVector PostSpot = FVector::ZeroVector;
	float StateAt = 0.f;
	float NextShot = 0.f;
	bool bArmed = false;
	bool bRunner = false;   // the one who comes at the car instead of running from it
	bool bJogging = false;
	float FlashAt = -1.f;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Pistol;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Phone;
	void SetJog(bool bJog);
	void FireAt(AActor* Car, float Heat);
	// OVERWATCH spook: where it is going, until when, and the post it keeps near
	void TickSpook(float Dt);
	bool bSpooked = false;
	float SpookUntil = 0.f;
	FVector SpookTo = FVector::ZeroVector;
	FVector SpookHome = FVector::ZeroVector;
	bool bSpookHomeSet = false;
	FRandomStream Rand;
};

/** Spawns opps on the block's Post_* markers (roll.OppCount of them, random posts, random looks). */
void RollSpawnOpps(UWorld* World, AActor* Block, const TArray<FVector>& Route);

/** M4 driver: heat and the crew's reactions. One per world; ticked by the game mode. */
UCLASS()
class THERANGE_API ARollHeat : public AActor
{
	GENERATED_BODY()

public:
	ARollHeat();
	virtual void Tick(float DeltaSeconds) override;
	float Heat = 0.f;        // 0..1
	void OnShotFired();      // the rider fired
	void OnCarHit(const FVector& From, const FVector& At, bool bWindshield);
	int32 HitsTaken = 0;
	float LastHitAt = -10.f;
	FVector LastHitDir = FVector::ZeroVector;
	float ShotsRecent = 0.f;
	float LastChaseAt = -100.f;
	// The ride's ledger, written to Saved/roll_results.jsonl when the world goes.
	int32 Shots = 0, Hits = 0, Kills = 0, RiderHits = 0, RiderDeaths = 0;
	float PeakHeat = 0.f;
	void WriteLedger(const TCHAR* Why);
protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};
