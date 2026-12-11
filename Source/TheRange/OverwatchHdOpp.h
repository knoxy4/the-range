#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/ActorComponent.h"
#include "OverwatchHdOpp.generated.h"

class ARollOpp;
class UDecalComponent;
class UGroomComponent;
class UMaterialInterface;
class USkeletalMeshComponent;

/**
 * The HD body's standing pose: the MetaHuman's reference A-pose with the arms brought down to the sides and the elbows a little
 * bent, the chest breathing. A real evaluated pose (not a leader-pose trick), so the physics bodies, the attached anatomy and
 * the ragdoll all start from what you see. ROLL's idle clip only plays on the mannequin's skeleton.
 */
struct FOwHdPoseProxy : public FAnimInstanceProxy
{
	FOwHdPoseProxy() = default;
	explicit FOwHdPoseProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	TArray<int32> MeshIdx;        // mesh bone index per posed bone
	TArray<FQuat> Rest;           // its local rotation in the stance
	TArray<FVector> BreathAxis;   // local axis the breath bends it about (zero: none)
	TArray<float> BreathAmp;      // radians
	float Time = 0.f, Rate = 1.f, Phase = 0.f;
	bool bInit = false;
};

UCLASS(Transient, NotBlueprintable)
class THERANGE_API UOwHdPoseAnimInstance : public UAnimInstance
{
	GENERATED_BODY()
protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FOwHdPoseProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }
};

/**
 * OVERWATCH's HD opp (overwatch lane, M2): a ROLL opp re-dressed after Build as the MetaHuman GUY - body, face, grooms, Epic's
 * free MetaHuman outfits (ROLL's wardrobe list), his physics asset for the ragdoll and ROLL's wound skin fed at true size
 * (SizeScale 1). Stays an ARollOpp so ROLL's kill-cam, wound model and the bullet-cam take it as they are. Tagged "OwHd": the
 * pawn's repaint leaves it alone. Entry and exit wound marks are decals on the skin, revealed when the hit lands (the bullet-cam
 * applies it at the impact beat).
 */
UCLASS()
class THERANGE_API UOverwatchHdOppComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UOverwatchHdOppComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** ow.HdOpps (default 1). */
	static bool Enabled();
	/** Re-dress Opp (after Build / FinishSpawning). Seed picks the outfit. Returns false (opp untouched) if GUY does not load. */
	static bool Upgrade(ARollOpp* Opp, int32 Seed, int32 Slot);
	static bool IsHd(const AActor* Actor);
	/**
	 * Server: the round that is about to hit Opp. Entry mark at the impact (a ~1 cm hole in an abrasion ring for a .338-class
	 * round), exit mark where the path leaves the body (larger; torn and star-shaped when the round had yawed). Hidden until
	 * the opp's health drops or it dies.
	 */
	static void MarkWound(ARollOpp* Opp, const FHitResult& Hit, const FVector& Dir, bool bExited, float WoundCm, bool bYawed, float CaliberMm);

private:
	struct FMark { TWeakObjectPtr<UDecalComponent> Decal; float Health = 0.f; bool bExit = false; FVector Normal = FVector::UpVector; };
	TArray<FMark> Marks;
	UPROPERTY() TArray<TObjectPtr<UGroomComponent>> Grooms;
	bool bStrands = false;
	bool bGlass = false;
	TArray<TWeakObjectPtr<USceneComponent>> GlassHidden;
	void TickGlass(ARollOpp* Opp);
	void TickMarkCam(ARollOpp* Opp);
	void TickView(ARollOpp* Opp);
	double NextView = 0.0;
	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Shell;   // a full MetaHuman body leader-posed on GUY: the glass shell (his own is culled under the outfit)
	bool bShellOn = false;
	float NextCheck = 0.f;
	void AddMark(USkeletalMeshComponent* Body, const FVector& At, const FVector& Normal, bool bExit, float RadiusCm, float Stellate);
};
