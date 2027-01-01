#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "OverwatchAnatomy.generated.h"

class ARollOpp;
class UMaterialInstanceDynamic;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/** What a structure is made of, for its paint and (M3) for how it takes a round. */
enum class EOwTissue : uint8 { Bone, Cartilage, Brain, Cord, Heart, Lung, Liver, Spleen, Kidney, Pancreas, Gut, Bowel, Bladder, Muscle, Airway, Artery, Vein };

/** One structure the round went through, in path order. */
struct FOwStructureHit
{
	int32 Part = INDEX_NONE;      // index into UOverwatchAnatomyComponent::GetParts()
	FString Label;                // "left fourth rib", "heart"
	EOwTissue Tissue = EOwTissue::Bone;
	FVector In = FVector::ZeroVector, Out = FVector::ZeroVector;   // world, where the path enters and leaves its surface
	float InCm = 0.f, OutCm = 0.f;                                  // along the path from its start
	bool bThrough = true;         // false: the path stops inside it (no exit surface before the end)
};

/** One structure on the body: a real Z-Anatomy mesh riding one bone. */
struct FOwAnatomyPart
{
	FName Name;                   // asset name, SM_OWA_<Name>; split long structures are <Structure>__<bone>
	FString Label;
	EOwTissue Tissue = EOwTissue::Bone;
	FName Bone;
	TObjectPtr<UStaticMeshComponent> Comp = nullptr;
	TObjectPtr<UMaterialInstanceDynamic> Paint = nullptr;
	float Glow = 0.f;             // highlight, decays
};

/**
 * OVERWATCH's HD anatomy (overwatch lane): ~110 structures from the Z-Anatomy atlas (CC BY-SA 4.0, from BodyParts3D) - skull,
 * brain, every vertebra and rib, the long bones, hands and feet, the thoracic and abdominal organs and the great vessels -
 * fitted per body mesh (tools/overwatch_anatomy, Content/Overwatch/Anatomy/fit_<body>.txt) and attached to its bones, so it
 * rides the idle and the ragdoll. Lit tissue paint built in code. Hidden until shown; traceable while hidden.
 *
 * API for the cams (ROLL's kill-cam, OVERWATCH's bullet-cam) and the wound model:
 *   UOverwatchAnatomyComponent::Ensure(Actor, Body)   build (once) on a body
 *   SetShown(true/false)                               the x-ray view
 *   Trace(Start, Dir, Len, Hits)                       the structures a straight path crosses, in order, entry and exit
 *   Light(Hit, Strength)                               a struck structure glows (decays on its own)
 */
UCLASS()
class THERANGE_API UOverwatchAnatomyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UOverwatchAnatomyComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

	/** The anatomy on Owner's Body, built on first call. Null if this body mesh has no fit table or the parts are not imported. */
	static UOverwatchAnatomyComponent* Ensure(AActor* Owner, USkeletalMeshComponent* Body);
	static UOverwatchAnatomyComponent* Find(const AActor* Owner);
	/** Start streaming every part mesh (once). */
	static void Preload();
	/** Build the anatomy on Owner's Body a few parts a frame in the background (Ensure finishes it at once if it is still going). */
	static void Prewarm(AActor* Owner, USkeletalMeshComponent* Body);
	/** True when Content/Overwatch/Anatomy has a fit for this body mesh. */
	static bool HasFit(const USkeletalMeshComponent* Body);

	void SetShown(bool bShow);
	bool IsShown() const { return bShown; }
	/** Structures crossed by Start + Dir * [0, LenCm], sorted by entry. Returns the count. */
	int32 Trace(const FVector& Start, const FVector& Dir, float LenCm, TArray<FOwStructureHit>& Out) const;
	/** Glow one part (1 = struck; decays to a held 0.35 over about a second of real time). */
	void Light(int32 Part, float Strength = 1.f);
	void ClearLight();
	const TArray<FOwAnatomyPart>& GetParts() const { return Parts; }
	USkeletalMeshComponent* GetBody() const { return Body.Get(); }

	/**
	 * The wound on the anatomy itself (world cm, converted to each part's local space so it rides the ragdoll): every part the
	 * track crosses opens its surface inside CutR of the track (the channel's lumen shows through) and is torn, dark and wet out
	 * to its TearR (per part; default CutR). StretchR: how far the temporary cavity's push reaches.
	 */
	void SetWound(const FVector& Entry, const FVector& Exit, float CutRcm, const TMap<int32, float>& TearRcm, float StretchRcm);
	/** Temporary cavity right now: parts near the track pushed out by up to Cm (0 = at rest). */
	void SetStretch(float Cm);
	void ClearWound();

	/** The cam's track on this body: the anatomy lights each structure as the round reaches it. */
	void SetTrack(const FVector& Start, const FVector& Dir, float LenCm);
	void FeedRound(const FVector& RoundPos);
	bool HasTrack() const { return bTrack; }

	static FString TissueName(EOwTissue T);

private:
	TWeakObjectPtr<USkeletalMeshComponent> Body;
	TArray<FOwAnatomyPart> Parts;
	TArray<FOwStructureHit> TrackHits;
	FVector TrackStart = FVector::ZeroVector, TrackDir = FVector::ForwardVector;
	bool bTrack = false;
	bool bShown = false;
	bool bBuilt = false;
	bool bBuilding = false;
	bool bUsed = false;   // a hit or a cam has needed this anatomy: a prewarm never takes it back
	/** Drop the parts of a body that was only prewarmed (the glass moved on before a shot): one spare HD anatomy at a time. */
	void ReleasePrewarm();
	int32 BuildIdx = 0, BuildMissing = 0;
	double BuildMs = 0.0;
	bool Build(USkeletalMeshComponent* InBody);
	void BeginBuild(USkeletalMeshComponent* InBody);
	void StepBuild(int32 Count);
};

/**
 * Called every tick by the OVERWATCH pawn: while ROLL's kill-cam has a body in glass, that body shows the HD (the bullet-cam drives the API itself)
 * anatomy and the cam's own primitive anatomy is hidden; the round's position lights what it reaches. When no cam runs, every
 * shown anatomy is hidden again. ow.HdAnatomy 0 turns it off (the cams' primitives stay).
 */
THERANGE_API void OverwatchAnatomyTickCam(UWorld* World);

/** The anatomy's lit tissue master (subsurface; "Color", "SubColor", "Rough", "Pores", "Sheen", "Spec", "Glow", "HiColor"). Null outside the editor binary. */
THERANGE_API class UMaterialInterface* OverwatchTissueMaster();
