#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverwatchBulletCam.generated.h"

class ARollOpp;
class UCameraComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/** OVERWATCH's x-ray glass (unlit, translucent, fresnel rim; "Color", "Glow", "Body"). Null outside the editor binary. */
THERANGE_API UMaterialInterface* OverwatchXrayGlass();

/** One killing round, as every machine plays it. */
struct FOverwatchBulletShot
{
	TArray<FVector> Path;          // muzzle to impact, world cm
	FVector Impact = FVector::ZeroVector;
	FVector Dir = FVector::ForwardVector;
	TWeakObjectPtr<ARollOpp> Opp;
	TArray<int32> HitPieces;       // indices into RollBuildAnatomy's list the round goes through
	float WoundCm = 30.f;
	bool bExited = true;
};

/**
 * The long-shot bullet-cam (Knox's playtest, 2026-11-22): the world all but stops, the camera rides the round down the range
 * with a high-speed-camera look, the body goes x-ray 5 m out, the round goes through it lighting what it hits, and the body
 * falls in slow motion with the x-ray held until it stops moving. Takes the place of ROLL's kill-cam for OVERWATCH's
 * killing body shots (ow.BulletCam); the server applies the hit at the impact beat.
 */
UCLASS()
class THERANGE_API AOverwatchBulletCam : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchBulletCam();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	static bool Enabled();
	static bool IsRunning(UWorld* World);
	/**
	 * Server: is this killing shot worth the full cam? ow.BulletCamGate 1 plays it for a vital or immediate kill, a shot past
	 * ow.BulletCamMinRange, or the last body standing - and never twice inside ow.BulletCamCool seconds (the last body
	 * ignores the cooldown). Routine kills apply at once and the game keeps moving. Records the play when it says yes.
	 */
	static bool Gate(UWorld* World, bool bVital, float RangeM, bool bLastStanding);
	/** End the running cam now, on this machine: the world back to speed, the view back to the seat, the hit applied. */
	static void Skip(UWorld* World);
	static AOverwatchBulletCam* Start(UWorld* World, const FOverwatchBulletShot& Shot, APawn* ReturnTo);
	/** Server: the hit to apply to Opp when its bullet-cam reaches the body. */
	static void QueueHit(ARollOpp* Opp, const FHitResult& Hit, const FVector& Dir, int32 Caliber, float Damage);
	/** Server: apply any queued hit on Opp now (no bullet-cam could start). */
	static void FlushQueued(ARollOpp* Opp);

private:
	enum class EPhase : uint8 { Flight, Wound, Fall };

	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<UCameraComponent> Cam;
	UPROPERTY() TObjectPtr<UStaticMesh> Cube;
	UPROPERTY() TObjectPtr<UStaticMesh> Cyl;
	UPROPERTY() TObjectPtr<UStaticMesh> Sphere;
	UPROPERTY() TObjectPtr<UStaticMesh> Cone;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Slug;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Nose;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Shock;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Trail;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> AnatParts;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> SavedSkin;
	TArray<TWeakObjectPtr<class USkeletalMeshComponent>> SkinComps;   // which skinned piece each saved paint came off
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Hidden;
	TArray<TWeakObjectPtr<AActor>> HiddenOpps;   // the other bodies, out of the fall frame (they were cut in half at its edge)
	TWeakObjectPtr<class UOverwatchAnatomyComponent> Hd;   // the HD anatomy when this body has one
	TArray<float> AnatAt;
	TArray<bool> AnatHit;

	FOverwatchBulletShot Shot;
	TWeakObjectPtr<APawn> Return;
	TArray<FVector> Pts;
	TArray<float> Len;
	FVector Dir = FVector::ForwardVector, Side = FVector::RightVector;
	EPhase Phase = EPhase::Flight;
	float PhaseT = 0.f;
	float Still = 0.f;
	FVector FallAim = FVector::ZeroVector;
	float SavedDilation = 1.f;
	bool bXray = false;
	bool bHitApplied = false;

	void Begin(const FOverwatchBulletShot& InShot, APawn* ReturnTo);
	UStaticMeshComponent* Part(UStaticMesh* Mesh, UMaterialInterface* Mat);
	UMaterialInstanceDynamic* GlassPaint(const FLinearColor& Color, float Glow, float Body);
	FVector PathAt(float Dist) const;
	void PlaceRound(const FVector& At, float TrailCm);
	void XrayOn();
	void XrayOff();
	void ShowOthers(bool bShow);
	/** Where to aim so the head stays in frame: Lift of the way from At up to the head bone. */
	FVector HeadAware(const FVector& At, float Lift) const;
	void ApplyHit();
	void Finish();
};
