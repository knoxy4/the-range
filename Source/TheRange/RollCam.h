#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RollCam.generated.h"

class ARollCar;
class ARollOpp;
class UCameraComponent;
class UCanvas;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** One piece of an opp's insides: a unit shape (sphere / box / cylinder, 100 cm basic shapes) under a world transform. */
struct FRollAnatPiece
{
	enum EShape : uint8 { Sphere, Box, Cyl };
	enum EType : uint8 { Bone, Organ, Vital };
	EShape Shape = Sphere;
	EType Type = Bone;
	FTransform Xf;            // world, at the moment the anatomy was laid out
	FName OnBone;             // the bone it rides
	FString Label;            // "L 4th rib", "Heart"
	FString Verb;             // what a round does to it: "fractured", "perforated"
	FLinearColor Color = FLinearColor::White;
	float Cost = 0.f;         // energy (J) a round spends going through it
	float Damage = 0.f;       // what it costs the opp
};

/** The round's path through a body, in order. */
struct FRollWound
{
	TArray<int32> Pieces;     // indices into the anatomy, by entry distance
	TArray<float> At;         // cm along the path from the entry point
	TArray<FString> Lines;    // ledger text, one per event
	FVector Entry = FVector::ZeroVector;
	FVector Dir = FVector::ForwardVector;
	float Length = 30.f;      // entry to exit (or stop)
	bool bExited = true;
	bool bVital = false;      // hit something that ends it
	float Damage = 0.f;
	float Energy = 0.f;       // at the muzzle
	FString EntryRegion, ExitRegion;
};

void RollBuildAnatomy(USkeletalMeshComponent* Mesh, TArray<FRollAnatPiece>& Out);
void RollEvaluateWound(USkeletalMeshComponent* Mesh, const TArray<FRollAnatPiece>& Anat, const FVector& Entry, const FVector& Dir, int32 Caliber, FRollWound& Out);

/** One round as the weapon fired it: where it left, where it went, what it did. Kept so a burst can be replayed. */
struct FRollShot
{
	TWeakObjectPtr<ARollOpp> Opp;
	FVector Muzzle = FVector::ZeroVector;     // world, at fire time
	FVector Origin = FVector::ZeroVector;     // the eye, at fire time
	FVector Dir = FVector::ForwardVector;
	FHitResult Hit;
	FRollWound Wound;
	FName Bone;                               // the bone it entered on
	FVector EntryLocal = FVector::ZeroVector; // entry point in that bone's space, at fire time
	int32 Caliber = 1;
	int32 AnatNum = 0;
	float T = 0.f;                            // real seconds at fire
	bool bKills = false;                      // with the burst's earlier rounds counted
};

/**
 * The kill-cam: when a round is going to do something worth seeing, the world drops to a crawl, the camera picks the round
 * up at the muzzle and rides it to the body, the body goes to glass, and you watch the round go through what it goes through,
 * with the ledger writing it down. A burst from the Draco is held back (its hits deferred) until the cam knows whether it
 * wants it, then replayed round by round: hold off the body while each arrives, entry and exit beats for every one. Then the
 * body drops and the car is yours again.
 */
UCLASS()
class THERANGE_API ARollKillCam : public AActor
{
	GENERATED_BODY()

public:
	ARollKillCam();
	virtual void Tick(float DeltaSeconds) override;

	static ARollKillCam* Get(UWorld* World, bool bCreate);
	static bool IsRunning(UWorld* World);

	/** Decides, from the wound, whether this round gets the camera. */
	bool Wants(const FRollWound& Wound, bool bKills, float Distance) const;
	/**
	 * Weapon::Fire hands every round that hit an opp here. The cam either takes it (the hit is applied when the round lands on
	 * camera, or after the burst window if nobody wants it) or applies it right away. bBurstGun: the Draco.
	 */
	void OfferShot(AActor* Car, ARollOpp* Opp, const FHitResult& Hit, const FVector& Origin, const FVector& Muzzle, const FVector& Dir, int32 Caliber, const TCHAR* GunName, const FRollWound& Wound, int32 AnatNum, bool bBurstGun);

	void DrawLedger(UCanvas* Canvas) const;
	void NoteKill() { ++KillsSinceCam; }

private:
	enum class EPhase : uint8 { Idle, Flight, Wound, Drop, Return };
	enum class ERound : uint8 { Wait, Fly, Body, Done };
	struct FRound
	{
		FRollShot Shot;
		FRollWound Wound;          // re-run on the live pose when the first round lands
		FVector Start = FVector::ZeroVector;
		FVector P = FVector::ZeroVector;
		float LaunchAt = 0.f;      // cam seconds
		float FlightTime = 1.f;
		float BulletT = 0.f;       // cm along the wound
		float BodyT = 0.f;
		float Deposited = 0.f;
		float Tumble = 0.f;
		int32 NextEvent = 0;
		bool bTumbling = false;
		ERound State = ERound::Wait;
	};

	EPhase Phase = EPhase::Idle;
	float PhaseT = 0.f;       // real seconds into the phase
	float CamT = 0.f;         // real seconds since Begin
	float Dilation = 1.f;

	UPROPERTY() TObjectPtr<UCameraComponent> Cam;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Bullets;   // one slug per round (cylinder + nose + shock cone)
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Noses;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Cones;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CavCards;   // gore4: one soft camera-facing card per round (no sphere)
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> CavPaints;
	UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
	bool bCavOn = false;
	FName CavBone;                   // the cavity rides this bone (the first round's): it follows the body into the ragdoll
	FVector CavLocalDir = FVector::ForwardVector;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> VitalFlash;   // the bright beat when a round severs the cord or the aorta
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> VitalPaint;
	UPROPERTY() TObjectPtr<UMaterialInterface> FleshMat;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Holes;
	float VitalAt = -10.f;
	TArray<TWeakObjectPtr<ARollOpp>> HiddenOpps;   // other bodies near the target, hidden while the cam runs
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;     // the anatomy on the body
	TArray<FVector> PartRest;                                        // their scale once attached
	UPROPERTY() TObjectPtr<UMaterialInterface> XrayMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> CavityMat;
	float CavPulse = 0.f;            // 1 when a round lands, decays
	bool bHoldClean = false;         // skeleton hidden and skin back
	bool bHoldLogged = false;
	float HoldYaw = 35.f, HoldHDist = 120.f;   // hold: degrees off the live entry axis (toward the wound side) and the horizontal distance
	float HoldWant = 120.f, HoldClearL = 0.f, HoldClearR = 0.f, HoldNeed = 120.f;
	float HoldD = 120.f;                       // gore6: the achieved hold distance (eye to the body's middle), 90-160 cm
	float OrbitDeg = 0.f;                      // gore6: degrees orbited since the hold began (real time, 15 deg/s)
	float OrbitPauseUntil = -1.f;              // gore6: the orbit stands still until this cam time (0.3 s on each new round's arrival)
	bool bHoldPre = false, bSnapOrbit = false;
	bool bPoolCam = false;
	FVector OrbitAxis = FVector(-1.f, 0.f, 0.f);   // gore6: horizontal unit, body -> the entry side
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ShockPaint;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> CylMesh;
	UPROPERTY() TObjectPtr<UStaticMesh> ConeMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;

	TWeakObjectPtr<AActor> Car;
	TWeakObjectPtr<ARollOpp> Opp;
	TArray<FRollAnatPiece> Anat;
	TArray<FRound> Rounds;
	TArray<FRollShot> Extra;  // rounds past the sixth: applied, not shown
	TArray<FRollShot> Held;   // a burst gun's rounds waiting on the window
	TWeakObjectPtr<AActor> HeldCar;
	FString HeldGun;
	bool bArmed = false;
	bool bLaidOut = false;
	bool bAllDone = false;
	float AllDoneAt = 0.f;
	FVector Right = FVector::RightVector;
	FVector Up = FVector::UpVector;
	FVector Dir = FVector::ForwardVector;   // round 0
	int32 Caliber = 1;
	FString Header;
	// camera state
	FVector OrbitBase = FVector::ZeroVector;
	FVector BlendFrom = FVector::ZeroVector;
	float OrbitT0 = 0.f;
	FVector LastEye = FVector::ZeroVector;
	FVector DropFrom = FVector::ZeroVector;
	int32 ShotStage = 0;
	bool bSnapMist = false, bSnapExit = false;
	float ExitSnapAt = -1.f;
	float MistSnapAt = -1.f;
	int32 ShotsTaken = 0;
	float DbgAt = -10.f;
	float LastCamAt = -100.f;
	int32 KillsSinceCam = 0;
	TArray<FString> Ledger;
	float LedgerAlpha = 0.f;
	FRandomStream Rand;

	void Begin(AActor* Car, TArray<FRollShot>& Shots, const TCHAR* GunName);
	void StartHeld();
	void ReleaseHeld();
	void TickHeld();
	void ApplyShot(const FRollShot& S);
	FVector EntryOf(const FRound& R) const;
	FString Prefix(int32 Round) const;
	void SetPhase(EPhase P);
	void LayOut();            // anatomy components on the body, wounds re-run on the live pose
	void TearDown();
	void EnsureVisuals(int32 Count);
	void PlaceRound(int32 I, const FVector& P, const FQuat& Q, bool bShock);
	void ArriveRound(int32 I, ARollOpp* O);
	void StepRound(int32 I, float Dt, ARollOpp* O);
	void FinishRound(int32 I, ARollOpp* O, const FVector& Entry);
	void BoneBreak(const FVector& At, const FLinearColor& Color, const FVector& RoundDir);
	void OrganBurst(int32 Piece, const FVector& At, const FVector& RoundDir);
	void VitalBeat(const FVector& At, const FVector& RoundDir);
	void AddLedger(const FString& Line);
	void Snap(const TCHAR* Tag);
	void PlaceCamera(const FVector& Eye, const FVector& LookAt, float Fov);
	void ComputeHold(const FVector& Focus);   // gore6: HoldD (roll.CamHoldDist, 90-160, cut by clearance), the side of the entry axis the eye starts on
	FVector HoldAxis() const;                  // the live entry axis, horizontal, body -> entry side
	void BodyPivot(FVector& Pivot, float& HeadTopZ, float& HipsZ) const;   // head-to-hips middle of the live body
	void HoldPose(FVector& Eye, FVector& Look, float YawDeg) const;       // whole upper body in frame, wound in the upper third
	float BodyCoverage(bool& bHeadIn, bool& bHipsIn) const;               // fraction of the frame the upper body's projected bounds fill
	void LogCoverage(const TCHAR* Tag) const;
	void TickPoolCam();                         // test: roll.PoolCam 1 = low camera on a downed body's pool
};

/** HUD hook: draws the ledger while a kill-cam runs. */
void RollDrawKillCamLedger(UCanvas* Canvas, UWorld* World);
