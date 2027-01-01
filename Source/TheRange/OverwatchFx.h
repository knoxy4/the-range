#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverwatchFx.generated.h"

class ARollDebris;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * OVERWATCH effects, no assets: a pool of camera-facing noise cards on ROLL's mist material (the v4 card path) driven by a
 * small particle sim - drag toward the local air (the ballistic wind field), rise, gravity for thrown dirt, a size and
 * opacity curve - plus a muzzle light and ROLL's physics brass. One per world; every client runs its own from the
 * replicated shot report, so the partner sees the same blast from their seat.
 */
UCLASS()
class THERANGE_API AOverwatchFx : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchFx();
	virtual void Tick(float DeltaSeconds) override;
	static AOverwatchFx* Get(UWorld* World);

	/** The shot leaves the brake: flash cards and light, muzzle smoke forward and to both sides, the dust the blast lifts off the ground. */
	void MuzzleBlast(const FVector& Muzzle, const FVector& Dir, const FVector& Right);
	/** The round arrives: thrown dirt and a hanging cloud, or sparks and a grey puff off steel. */
	void Impact(const FVector& At, const FVector& Normal, const FVector& RoundDir, bool bSteel, bool bIncendiary = false);
	/** The bolt comes back: a .338 case out of the port. Local physics, not replicated. */
	void Brass(const FVector& Port, const FRotator& Rot, const FVector& Velocity);
	/** A 2-liter takes a round: a fan of spray along the round's line, a mist that hangs. */
	void Burst(const FVector& At, const FVector& RoundDir);
	/** A binary target goes up: fireball, flash star, dust dome, a flat shockwave ring, thrown dirt, a long light. Scale 1 = a one-pound jug. */
	void Explosion(const FVector& At, float Scale);
	/** Flesh takes a round: a dark spray out the far side. */
	void Blood(const FVector& At, const FVector& RoundDir);
	/** Ambient: one puff of a standing smoke column (a cook fire, a burn pile). Call it a few times a second; the wind leans it. */
	void Smoke(const FVector& At, float Scale, const FLinearColor& Color);
	/** Ambient: one wisp of dust the wind lifts off the floor and carries. Big, faint, slow. */
	void Dust(const FVector& At, float Scale);

private:
	struct FCard
	{
		float Age = 99.f, Life = 1.f;
		FVector Pos = FVector::ZeroVector, Vel = FVector::ZeroVector;
		float Size0 = 10.f, Size1 = 100.f;
		FLinearColor Color = FLinearColor::White;
		float Peak = 0.5f;        // opacity at its densest
		float Attack = 0.08f;     // fraction of life to reach Peak
		float Drag = 3.f;         // 1/s toward the local air
		float Rise = 0.f;         // cm/s buoyancy
		float Gravity = 0.f;      // cm/s^2 down
		float Roll = 0.f;         // rad/s card spin
		bool bWind = true;
		bool bFlat = false;       // lies on the ground instead of facing the eye (the shock ring)
	};
	int32 Spawn(const FCard& C);
	void Build();
	void Chunk(const FVector& At, const FVector& Size, const FLinearColor& Color, float MassGrams, const FVector& Velocity);

	UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> MistMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Cards;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> CardPaint;
	UPROPERTY() TObjectPtr<UPointLightComponent> Light;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Spikes;   // the flash star: emissive boxes, two frames
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SpikePaint;
	UPROPERTY() TArray<TObjectPtr<ARollDebris>> Shells;
	TArray<FCard> Sim;
	/** The second, slower bloom of an impact: the fines that went up with the column come back down and roll out. */
	struct FLater { FVector At; FVector N; FLinearColor Color; float Scale; float T; };
	TArray<FLater> Later;
	/** Soil colour at a ground point, from the range's layer weights: tan dirt, grey rock, pale straw in the wadi, dark on the track. */
	FLinearColor SoilAt(const FVector& At, float& OutRock) const;
	int32 Next = 0;
	float LightFrames = 0.f;
	FRandomStream Rand;
	bool bBuilt = false;
	bool bTickSeen = false;
	float CensusAt = 0.f;
};
