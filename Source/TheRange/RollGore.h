#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "RollGore.generated.h"

class ARollOpp;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * ROLL gore (roll lane). Two parts:
 *  - URollWoundBuffer: up to eight entry/exit wounds on one opp, kept in bone-local space and written every frame, in world space, into
 *    the opp's skin materials (M_RollWoundSkin / M_RollWoundFlat), whose world-position offset dents the skin at an entry and
 *    pushes a ragged crater out at an exit. Also the blood that runs down from each wound, and the streaks it leaves.
 *  - ARollGore: the pools. Droplets (one instanced mesh), mist puffs, tissue and bone chunks (physics). All capped and recycled
 *    oldest-first; roll.Gore gates them and roll.GoreCap scales the caps.
 */

struct FRollWoundRec
{
	FName Bone;
	FVector LocalPos = FVector::ZeroVector;
	FVector LocalDir = FVector::ForwardVector;   // travel direction of the round, bone space
	float Radius = 2.f;   // outer (WPO) radius, cm
	float Core = 0.4f;    // the hole itself, cm
	float Depth = 1.f;
	float Ragged = 0.f;
	float BornAt = 0.f;
	float RunClock = 0.f;
	float BornReal = 0.f;     // real-time clock: the welling must run under the kill-cam's slow-mo
	float WellClock = 0.f;
	bool bExit = false;
	float Bleed = 1.f;        // gore5: by site (femoral / abdominal aorta 2.2-2.4, limb 0.7, lung 0.8-0.9): scales this wound's share of the pool
};

/** A bead of blood sliding down the skin. */
struct FRollRun
{
	FName Bone;
	FVector LocalPos = FVector::ZeroVector;
	FVector LocalN = FVector::UpVector;
	float Dist = 0.f;     // since the last streak
	float Life = 0.f;
	float Travelled = 0.f;   // cm down the body
	int32 LastSlot = -1;     // the streak slot of its newest segment (rounded into a bead when the run lets go)
	float LastBorn = -1.f;
	float Seed = 0.f;
};

UCLASS()
class THERANGE_API URollWoundBuffer : public UActorComponent
{
	GENERATED_BODY()

public:
	URollWoundBuffer();
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** The skin materials to feed, and how much to enlarge wounds for coarse meshes (Manny). Replaces any earlier set. */
	void SetSkin(const TArray<UMaterialInstanceDynamic*>& Mids, float InSizeScale);
	void Add(FName Bone, const FVector& LocalPos, const FVector& LocalDir, bool bExit, float DiameterCm, float Ragged);
	/** More materials to feed with the same wound arrays (the dressed GUY's fitted outfit). */
	void AddSkin(const TArray<UMaterialInstanceDynamic*>& Mids);
	bool HasSkin() const { return Skin.Num() > 0; }
	int32 Num() const { return Wounds.Num(); }
	int32 NumExits() const { return ExitCount; }
	/** Bleed rate in pool units per second (entry 0.35, exit 1.0, fading over ~30 s of real time): the pool under the body integrates it. */
	float BleedRate() const;
	/** Bones of up to Max exit wounds (newest last), for the sub-pools under a body. */
	void ExitBones(TArray<FName>& Out, int32 Max) const;
	/** gore6: the dark cavity backers behind every hole hide with the skin under the kill-cam's x-ray and come back with it. */
	void SetBackersVisible(bool bVisible);
	/** gore7 (test cams): the newest entry (bWantExit false) or exit wound, world position and the direction out of the body there. */
	bool LatestWound(USkeletalMeshComponent* Mesh, bool bWantExit, FVector& OutPos, FVector& OutOut) const;

private:
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Skin;
	TArray<FRollWoundRec> Wounds;
	TArray<float> DripClock;   // per wound slot: real time of the next drip
	TArray<FRollRun> Runs;     // gore5: beads sliding down the body, each leaving a 4 cm streak decal every 4 cm
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> StreakComp;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> StreakMid;
	UPROPERTY() TObjectPtr<UStaticMesh> StreakPlane;
	UPROPERTY() TObjectPtr<UMaterialInterface> StreakMat;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> BackerDisc;   // gore6: per wound slot, 1.5 cm inside the surface, facing out
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> BackerRing;   // exits only: the lighter torn-tissue ring around it
	bool bBackersVisible = true;
	void PlaceBacker(int32 Slot, USkeletalMeshComponent* Mesh);
	TArray<float> StreakBorn;
	int32 PlaceStreak(USkeletalMeshComponent* Mesh, FName Bone, const FVector& P, const FVector& N, const FVector& T, float RealNow, float Seed, float S0, float Run);
	float SizeScale = 1.f;
	int32 ExitCount = 0;
	void Push(USkeletalMeshComponent* Mesh, float Now, float RealNow);
	void TickDrips(USkeletalMeshComponent* Mesh, float RealNow);
};

UCLASS()
class THERANGE_API ARollGore : public AActor
{
	GENERATED_BODY()

public:
	ARollGore();
	virtual void Tick(float Dt) override;
	static ARollGore* Get(UWorld* World);

	/** Entry back-spatter: a cone of droplets back along -Dir plus a dark puff. */
	void Spatter(const FVector& At, const FVector& Dir, float Scale);
	/** Exit: a tight jet of droplets along Dir, tissue (and bone, if bBone) chunks, mist, and a big splat on whatever it hits within 2 m. */
	void ExitJet(const FVector& At, const FVector& Dir, float DiameterCm, bool bBone, float Scale, AActor* Ignore);
	/** Generic wet burst (organ ruptures): N droplets round V. */
	void Burst(const FVector& At, const FVector& V, int32 N, float SizeCm, float Speed);
	/** Bone or tissue chunks thrown forward. */
	void Chunks(const FVector& At, const FVector& Dir, int32 N, float SizeCm, float Speed, bool bBone);
	void Mist(const FVector& At, float RadiusCm, float Opacity = 0.6f);
	/** gore5: N dark cards thrown along Dir at SpeedLo..SpeedHi cm/s that fade in LifeReal REAL seconds (the kill-cam's slow-mo does not stretch them; they move at 1/10 of their speed there). */
	void MistBurst(const FVector& At, const FVector& Dir, int32 N, float SpeedLo, float SpeedHi, float RadiusCm, float LifeReal, float ConeDeg);
	/** A bead falling off the lowest point of a blood run: lands as an irregular splat. */
	void Drip(const FVector& At, float SizeCm);
	/** Thin translucent streaks along the exit cone, 0.4 s each. */
	void MistStreaks(const FVector& At, const FVector& Dir, int32 N);
	/** Kill-cam hold clutter cap: only the newest KeepChunks chunks (of which KeepBone bone fragments) stay visible. */
	void CapVisible(int32 KeepChunks, int32 KeepBone);

	FString Summary() const;
	/** Cube + base material the decal pool (ARollOpp::SpawnBlood) wants. */
	UStaticMesh* CubeMesh() const { return Cube; }
	UMaterialInterface* BaseMat() const { return Basic; }
	/** gore6: the shared cavity-backer meshes (radius 50 units, facing +Z) and their paints. */
	UStaticMesh* BackerDiscMesh() const { return DiscMesh; }
	UStaticMesh* BackerRingMesh() const { return RingMesh; }
	UMaterialInstanceDynamic* BackerDiscMid() const { return DiscMid; }
	UMaterialInstanceDynamic* BackerRingMid() const { return RingMid; }

private:
	void Setup();
	void Emit(const FVector& P, const FVector& V, float SizeCm, float Life, bool bTrace, float Drag = 1.2f, float SplatK = 1.f);
	float DropSizeCm(float Rel = 1.f);
	UStaticMeshComponent* NextChunk();
	void LaunchChunk(const FVector& At, const FVector& V, float SizeCm, bool bBone);

	struct FDrop { FVector P = FVector::ZeroVector, V = FVector::ZeroVector; float Age = 0.f, Life = 0.f, Size = 1.f; bool bLive = false, bTrace = false; float Drag = 1.2f; float SplatK = 1.f; };
	struct FStreak { FVector P = FVector::ZeroVector, V = FVector::ZeroVector; float Age = 0.f, Life = 0.4f, Len = 10.f, Roll = 0.f; bool bLive = false; };
	struct FPuff { FVector P = FVector::ZeroVector, V = FVector::ZeroVector; float Age = 0.f, Life = 0.f, R0 = 1.f, R1 = 4.f, Roll = 0.f, Spin = 0.f, Seed = 0.f, Peak = 0.45f; bool bLive = false, bReal = false; };

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cards;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Trails;   // streak quad behind each fast droplet
	UPROPERTY() TObjectPtr<UStaticMesh> Teardrop;
	UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TrailMid;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CardMid;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> ChunkPool;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> ChunkMeshes;       // gore6: tissue lumps
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> ChunkMeshesBone;   // gore6: broken bone, flat-shaded
	UPROPERTY() TObjectPtr<UStaticMesh> DiscMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> RingMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DiscMid;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMid;
	UPROPERTY() TObjectPtr<UStaticMesh> Sphere;
	UPROPERTY() TObjectPtr<UStaticMesh> Cube;
	UPROPERTY() TObjectPtr<UMaterialInterface> Basic;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BloodMid;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FleshMid;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BoneMid;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MistMid;
	TArray<FDrop> DropState;
	TArray<FPuff> PuffState;
	TArray<FStreak> CardState;
	TArray<FTransform> DropXf, PuffXf, CardXf, TrailXf;
	FVector CamLoc = FVector::ZeroVector;
	TArray<float> ChunkBorn;
	TArray<bool> ChunkSim;
	TArray<bool> ChunkBoneFlag;
	int32 CardNext = 0, CardsLive = 0;
	bool bCardsDirty = false;
	int32 DropNext = 0, PuffNext = 0, ChunkNext = 0, TraceCursor = 0;
	int32 DropsLive = 0, PuffsLive = 0;
	bool bDropsDirty = false, bPuffsDirty = false;
	FRandomStream Rand;
	// stats for the "ROLL gore:" line
	int32 NDrops = 0, NChunks = 0, NPuffs = 0, NDecals = 0;
};

namespace RollGore
{
	/** The one entry point for a wound. Bone-local position and travel direction; the buffer on the opp is made on first use. */
	void AddWound(ARollOpp* Opp, FName Bone, const FVector& LocalPos, const FVector& LocalDir, bool bExit, float DiameterCm, float Raggedness);
	/** Wound skin for a dressed Manny: M_RollWoundFlat as the parent for the slot paints, or null (then the old toon paint is used). */
	UMaterialInterface* FlatParent();
	/** Gives a MetaHuman body (GUY) the wound skin: copies the three baked VT textures from its own material into M_RollWoundSkin. */
	bool SkinMetaHuman(ARollOpp* Opp);
	/** The face mesh's baked head skin materials -> M_RollWoundSkin MIDs fed by the same wound buffer (call after SkinMetaHuman). */
	bool SkinFace(ARollOpp* Opp, USkeletalMeshComponent* Face);
	int32 TotalWounds();
}
