#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverwatchAnatomy.h"
#include "OverwatchWound.generated.h"

class ARollOpp;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * OVERWATCH's wound-profile model (overwatch lane, M3): what one rifle round does to the tissue along its track through the HD
 * anatomy, and what that means medically. Tissue and outcome only.
 *
 * The track is stepped every 0.5 cm through the layers it actually crosses (skin, fat, muscle, then whatever structure the HD
 * anatomy's trace puts at that depth). Per step: tissue density and elasticity; the round's yaw (none until its yaw-onset depth,
 * then turning broadside; a bone strike starts it early); the drag it meets and so the energy it leaves per cm; the permanent
 * cavity (crush, about the presented area) and the temporary cavity (stretch, growing with the energy left per cm). Elastic tissue
 * (skin, muscle, lung, bowel) takes the stretch; inelastic tissue (liver, spleen, kidney, brain) tears in it. A bone strike throws
 * secondary bone fragments ahead. The outcome is a clock by structure (CNS immediate, heart and great vessels seconds, solid organs
 * minutes, lung by pneumothorax), the bleeds combined, and a ledger that reads like a trauma note.
 *
 * Each coefficient carries its source beside it (ICRC War Surgery 2009, ICRU 44, Fackler, Patrick/FBI 1989, Guyton & Hall); the ones
 * nothing published fits are tagged [VERIFY]. Full list: _build/overwatch/hd/sources.md (and the commit that added it).
 */
namespace OverwatchWound
{
	enum class EConstruction : uint8 { Ball, Penetrator, Expanding, Frangible };

	struct FRound
	{
		float MassG = 19.4f;          // ~300 gr
		float DiameterMm = 8.6f;
		float LengthMm = 40.f;
		float SpeedMs = 600.f;        // at the skin
		EConstruction Construction = EConstruction::Ball;
	};

	struct FSample
	{
		float DepthCm = 0.f;
		EOwTissue Tissue = EOwTissue::Muscle;
		int32 Part = INDEX_NONE;      // the structure at this depth, or none (skin / fat / muscle)
		float YawDeg = 0.f;
		float SpeedMs = 0.f;
		float JPerCm = 0.f;           // energy left in the tissue over this cm
		float PermRcm = 0.f;          // permanent cavity radius
		float TempRcm = 0.f;          // temporary cavity radius
		float DamageRcm = 0.f;        // what is destroyed or torn: the permanent cavity, plus the stretch inelastic tissue cannot take
	};

	struct FFragment { FVector From = FVector::ZeroVector, Dir = FVector::ForwardVector; float RangeCm = 4.f, SizeCm = 0.5f; };

	struct FEvent
	{
		int32 Part = INDEX_NONE;
		FString Label, Injury;
		EOwTissue Tissue = EOwTissue::Muscle;
		float InCm = 0.f, OutCm = 0.f;
		float DamageRcm = 0.f;
		float ClockS = -1.f;          // seconds to incapacitation from this injury alone (<0: not a clock), 0 = immediate
		bool bFragments = false;      // struck by secondary bone fragments, not the round
	};

	struct FProfile
	{
		FVector Entry = FVector::ZeroVector, Dir = FVector::ForwardVector, Exit = FVector::ZeroVector;
		float BodyCm = 0.f;           // skin to skin along the track
		float TrackCm = 0.f;          // how far the round went (== BodyCm when it exits)
		bool bExit = false;
		float YawOnsetCm = -1.f;      // where it began to turn (<0: it did not)
		float PeakTempRcm = 0.f, PeakTempAtCm = 0.f;
		float EnergyInJ = 0.f, EnergyLeftJ = 0.f;
		float ClockS = -1.f;          // combined
		bool bImmediate = false;
		FString Cause;
		TArray<FSample> Samples;
		TArray<FEvent> Events;
		TArray<FFragment> Fragments;
		TArray<FString> Note;         // the trauma note, one line each
	};

	FRound RoundFor(float SpeedMs, int32 BulletKind);
	/** Runs the model along Entry + Dir. BodyCm: skin to skin (the hull exit). Anat may be null (soft tissue only). */
	bool Evaluate(UOverwatchAnatomyComponent* Anat, const FVector& Entry, const FVector& Dir, float BodyCm, const FRound& R, FProfile& Out);
	/** The last profile computed on this body (server), for the cams and the ledger. */
	const FProfile* Last(const AActor* Body);
	void Remember(const AActor* Body, const FProfile& P);
}

/**
 * The profile made visible on the body (M3 visuals): the wound channel along the track, sized by the damage radius and riding the
 * bones; the temporary cavity as a pulse of glass that swells and rebounds in real time; secondary bone fragments thrown from each
 * bone strike; blood at the exit. Waits until the hit lands (health drops), then the channel opens behind the round over ~2.4 s of
 * real time, as the bullet-cam's wound beat takes it through. ow.WoundFx.
 */
UCLASS()
class THERANGE_API AOverwatchWoundFx : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchWoundFx();
	virtual void Tick(float DeltaSeconds) override;
	static AOverwatchWoundFx* Spawn(ARollOpp* Opp, const OverwatchWound::FProfile& P);

private:
	struct FSeg { TObjectPtr<UStaticMeshComponent> Channel = nullptr; TObjectPtr<UStaticMeshComponent> Cavity = nullptr; float Depth = 0.f, R = 0.f, Rt = 0.f; };
	struct FFrag { TObjectPtr<UStaticMeshComponent> C = nullptr; FVector From, Dir; float Range = 0.f, AtCm = 0.f; };
	UPROPERTY() TObjectPtr<UStaticMesh> CylMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> CavPaints;
	TArray<FSeg> Segs;
	TArray<FFrag> Frags;
	TWeakObjectPtr<ARollOpp> Opp;
	OverwatchWound::FProfile Prof;
	float StartHealth = 0.f;
	double RevealAt = -1.0;
	bool bBlood = false;
	void Build();
	UStaticMeshComponent* Piece(UStaticMesh* Mesh, UMaterialInterface* Mat, const FVector& At);
};
