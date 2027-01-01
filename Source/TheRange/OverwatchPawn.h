#pragma once

#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Pawn.h"
#include "OverwatchGame.h"
#include "OverwatchLoadout.h"
#include "OverwatchPawn.generated.h"

class UCameraComponent;
class URollSfx;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/** One flown round, as the server tells both clients about it. */
USTRUCT()
struct FOverwatchShotReport
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize Origin = FVector_NetQuantize(ForceInit);
	UPROPERTY() FVector_NetQuantize Impact = FVector_NetQuantize(ForceInit);
	UPROPERTY() FVector_NetQuantizeNormal Normal = FVector_NetQuantizeNormal(ForceInit);
	UPROPERTY() float TimeOfFlight = 0.f;
	UPROPERTY() float RangeM = 0.f;
	UPROPERTY() float ImpactSpeed = 0.f;
	UPROPERTY() int32 Plate = -1;        // which plate it hit, or -1 (dirt / nothing)
	UPROPERTY() float OffY = 0.f;        // plate hit: cm right of centre
	UPROPERTY() float OffZ = 0.f;        // plate hit: cm above centre
	UPROPERTY() uint8 HitKind = 0;       // EOverwatchHitKind: what the round amounted to
	UPROPERTY() FString Label;           // the pop: GONG, 2-LITER, HEADSHOT...
	UPROPERTY() int32 Score = 0;         // points for the pop
	UPROPERTY() bool bTarget = false;    // it was one of the zoo, so the target plays its own impact
	UPROPERTY() TArray<FVector_NetQuantize> Path;
	// the bullet-cam (OverwatchBulletCam.h): a killing round on a body, played on every machine
	UPROPERTY() bool bCam = false;
	UPROPERTY() TObjectPtr<AActor> CamOpp = nullptr;
	UPROPERTY() FVector_NetQuantizeNormal Dir = FVector_NetQuantizeNormal(ForceInit);
	UPROPERTY() float WoundCm = 30.f;
	UPROPERTY() bool bExited = true;
	UPROPERTY() TArray<int32> HitPieces;
	UPROPERTY() FString LogPage;        // the logbook's after-action page as of this round (OverwatchShotLog), so a client can read it
	// a body hit, for the client's own copy of that body (bodies build locally on every machine, by RangeId)
	UPROPERTY() int32 OppId = -1;
	UPROPERTY() FName OppBone;
	UPROPERTY() int32 OppCaliber = 3;
	UPROPERTY() float OppDamage = -1.f;
	// bodies that heard the shot and move (RangeIds), and the seed that moves them the same way on every machine
	UPROPERTY() TArray<int32> Spooked;
	UPROPERTY() int32 SpookSeed = 0;
};

/**
 * A body in the hide: first person, fixed seat, a camera on a limited yaw/pitch, a box body and head the other player can see.
 * Input is polled from the player controller (the repo's style: no input assets). Look state replicates so the partner's
 * glass and barrel point where they are looking.
 */
UCLASS()
class THERANGE_API AOverwatchPawn : public APawn
{
	GENERATED_BODY()

public:
	AOverwatchPawn();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	EOverwatchRole GetSeat() const { return SeatRole; }
	bool IsGlassed() const { return bGlass; }
	/** How far the eye is off the glass's axis, in mils (sway + recoil): the HUD slides the tube's shadow by it. */
	virtual FVector2D EyeOffsetMils() const { return Sway; }
	float Magnification() const { return Mag; }
	/** Horizontal field of view in degrees at the current magnification (a 1x view is ow.BaseFov wide). */
	float CurrentFov() const;
	/** Pixels per mil at the current magnification for a viewport W pixels wide. */
	float PixelsPerMil(float ViewportW) const;
	/** One line of device text for the HUD (dials, rangefinder); empty when nothing to show. */
	virtual FString DeviceText() const { return FString(); }
	/** Second line, the spotter's call under ow.Debug. */
	FString LastCallText() const;
	/** Either seat skips the running cam (X / gamepad Menu); the host ends it on every machine, so the two worlds stay in step. */
	UFUNCTION(Server, Reliable) void ServerSkipCam();
	UFUNCTION(NetMulticast, Reliable) void MulticastSkipCam();
	/** ow.LookDevCam is set: the camera sits off the eye (behind and over the rifle) for showcase frames. */
	static bool LookDevCamOn();

protected:
	/** Per-seat setup once the camera exists. */
	virtual void SetupSeat() {}
	/** Per-seat input, after the look has been applied this tick. */
	virtual void TickSeat(float Dt, APlayerController* PC) {}
	/** Magnification range for this seat's glass. */
	virtual void MagRange(float& OutMin, float& OutMax) const { OutMin = 1.f; OutMax = 1.f; }
	/** The kill-cam ran while scoped: stay off the glass until RMB is let go. */
	bool bCamUnscoped = false;
	/** While the kill-cam runs: swap ROLL's x-ray glass on the body for OVERWATCH's (the KotH glass rendered solid black in the valley's daylight). */
	void TickKillCamXray();
	/** ROLL's opps wear its toon paint, which renders black in the valley's daylight: repaint each one in plain lit paint of the same colours, once. */
	void TickRepaintOpps();
	TSet<TWeakObjectPtr<AActor>> Repainted;
	float NextRepaint = 0.f;
	float NextPrewarm = 0.f;   // anatomy prewarm for the body under the glass (perf audit PERF-2: 173 ms hitch at the cam's start)
	/** Loadout: the breathing sway's scale for this seat (the rifle's support, optic and barrel). */
	virtual float SwayScale() const { return 1.f; }

	UStaticMeshComponent* MakeBox(const TCHAR* Name, USceneComponent* Parent, const FVector& Center, const FVector& Size, const FLinearColor& Color);
	/** A cylinder along X from X0 to X1 (offset by At), Dia across. */
	UStaticMeshComponent* MakeTube(const TCHAR* Name, USceneComponent* Parent, float X0, float X1, float Dia, const FLinearColor& Color, const FVector& At = FVector::ZeroVector);
	FVector EyeLocation() const;
	FRotator LookRotation() const { return FRotator(Pitch, Yaw, 0.f); }

	UFUNCTION(Server, Unreliable) void ServerLook(float InYaw, float InPitch, bool bInGlass, float InMag);
	/** C: start, abort or clear the course of fire (OverwatchCourseGlue.cpp). Either seat. */
	UFUNCTION(Server, Reliable) void ServerCourse();

	UPROPERTY() TObjectPtr<USceneComponent> Seat;
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<USceneComponent> Head;        // turns with the look; the partner's glass or barrel hangs here
	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Paints;

	EOverwatchRole SeatRole = EOverwatchRole::None;
	float Yaw = 0.f, Pitch = 0.f;         // local look, degrees, relative to the seat's facing
	float YawLimit = 25.f, PitchDown = -35.f, PitchUp = 12.f;
	bool bGlass = false;                   // behind the glass (ADS / scope up)
	float Mag = 1.f;
	float GlassT = 0.f;                    // 0 naked eye .. 1 fully behind the glass
	float SwayT = 0.f;
	FVector2D Sway = FVector2D::ZeroVector; // mils
	float BreathHold = 0.f;
	float BreathRecover = 0.f;   // after a held breath: the sway comes back bigger and the next hold waits
	float FocusCm = 0.f;                   // where the glass is focused (lags the centre of the view)
	/** Scope optics on the local camera: rim fringe, vignette, focus depth of field (ow.ScopeCA, ow.ScopeFstop). */
	void TickOptics(float Dt);

	UPROPERTY(Replicated) float RepYaw = 0.f;
	UPROPERTY(Replicated) float RepPitch = 0.f;
	UPROPERTY(Replicated) bool bRepGlass = false;
	UPROPERTY(Replicated) float RepMag = 1.f;
	float NextLookSend = 0.f;
};

/**
 * The rifle: a bolt gun in .338 Norma behind a 5-25x mil scope. RMB holds the scope up, the wheel changes magnification,
 * arrows dial elevation (up/down) and windage (left/right) in 0.1 mil clicks (Shift = 1 mil), R cycles the bolt, Space holds the
 * breath, LMB fires. The round is flown on the server by OverwatchBallistics and both clients get the report.
 */
UCLASS()
class THERANGE_API AOverwatchSniperPawn : public AOverwatchPawn
{
	GENERATED_BODY()

public:
	AOverwatchSniperPawn();
	virtual FString DeviceText() const override;
	virtual FVector2D EyeOffsetMils() const override { return FVector2D(Sway.X + RecoilYaw, Sway.Y + RecoilPitch); }

	/** Hit feedback the HUD draws for both seats: a pop at the target and the marker at the reticle. */
	struct FPop { FString Text; int32 Score = 0; FVector At = FVector::ZeroVector; float Born = 0.f; uint8 Kind = 0; };
	TArray<FPop> Pops;
	float MarkerUntil = 0.f;
	uint8 MarkerKind = 0;
	TArray<FString> Feed;        // kill-feed lines, newest last
	TArray<float> FeedBorn;
	/** Solo spotter (core-loop audit LOOP-1): with no player on the rifle, the server's own shooter takes the mark the spotter
	 *  lased. It solves the range and angle and nothing else: the spotter reads the wind and lases the hold off the mark. */
	static void AiRifleTake(UWorld* World, const FVector& Mark);
	float ElevationMils() const { return ElevMils; }
	float WindageMils() const { return WindMils; }
	bool Chambered() const { return bChambered; }
	int32 Rounds() const { return RoundsInMag; }
	/** The dope card taped to the stock, one row per range: elevation for this hide's angle and time of flight. Empty = blank book. */
	struct FDopeRow { int32 RangeM = 0; float Mils = 0.f; float TofS = 0.f; };
	const TArray<FDopeRow>& DopeRows() const { return Dope; }
	float ZeroRangeM() const;
	float HideHeightM() const { return GetActorLocation().Z * 0.01f; }
	/** The last round as it landed, for the post-shot card on both seats (every machine plays the landing). */
	struct FShotCard { float LandedAt = -1.f; float RangeM = 0.f; float TofS = 0.f; float ImpactMs = 0.f; FString Label; int32 Score = 0; uint8 Kind = 0; };
	FShotCard LastCard;

protected:
	virtual void SetupSeat() override;
	virtual void TickSeat(float Dt, APlayerController* PC) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void MagRange(float& OutMin, float& OutMax) const override { OutMin = Kit.ScopeLo; OutMax = Kit.ScopeHi; }
	virtual float SwayScale() const override { return Kit.SwayMul; }

private:
	/** Where the bore points: the line of sight raised by the dialled elevation and swung by the dialled windage, less the zero. */
	FVector BoreDirection() const;
	void Fire();
	UFUNCTION(Server, Reliable) void ServerFire(FVector_NetQuantize100 Origin, FVector_NetQuantizeNormal Dir);
	/** Loadout (OverwatchLoadout.h): the build this rifle flies. The owning client sends its record; the server rolls it up. */
	UFUNCTION(Server, Reliable) void ServerLoadout(const FString& Record);
	void ApplyKit(const OverwatchLoadout::FStats& In);
	OverwatchLoadout::FStats Kit;
	/** The build the server flies, out to the partner's machine so their copy of this rifle looks and sounds like it (CTL-5). */
	UPROPERTY(ReplicatedUsing = OnRep_KitRecord) FString KitRecord;
	UFUNCTION() void OnRep_KitRecord();
	/** The rifle's look: the loadout screen's M700 and the parts picked there (Knox), rebuilt when the build changes. */
	bool BuildRifleLook();
	OverwatchLoadout::FLoadout LookLoadout;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> RifleLook;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> LookOptic;
	UPROPERTY() TObjectPtr<USceneComponent> LookScopeRoot;      // the code-built scope, where the optic's model is not in the project
	UPROPERTY() TObjectPtr<UStaticMeshComponent> LookBipod;      // the bipod in the hide; its feet stand on the rest below
	UPROPERTY() TObjectPtr<UStaticMeshComponent> BipodRest;      // sandbag under the bipod's feet, sized to the pad each tick
	/** Keep the bipod's feet on something: the rest's top follows the feet as the rifle tilts with the aim. */
	void TickBipodRest();
	FVector MuzzleLocal = FVector(103.f, 6.f, -8.f);   // rig space: where the blast and the kill-cam's muzzle are
	uint32 KitRev = 0;
	UFUNCTION(NetMulticast, Reliable) void MulticastShot(const FOverwatchShotReport& Report);
	UFUNCTION(Server, Reliable) void ServerDope(float Elev, float Wind, float Lased);   // the dial and lase behind the next ServerFire, for the logbook
	void PlayShot(const FOverwatchShotReport& Report);
	void OnRoundLanded(FOverwatchShotReport Report);

	float ElevMils = 0.f, WindMils = 0.f;
	float ZeroMils = 0.f;                   // the 100 m zero, in mils above a flat bore
	bool bChambered = true;
	int32 RoundsInMag = 10;
	float BoltBusyUntil = 0.f, BoltStarted = -10.f;
	// Recoil: a damped spring on the sight picture (mils), underdamped so it overshoots back through the target, plus roll (deg),
	// and the rig's own shove (cm back, cm up, deg pitch) on a stiffer spring.
	float RecoilPitch = 0.f, RecoilYaw = 0.f, RecoilRoll = 0.f;
	float RecoilPitchV = 0.f, RecoilYawV = 0.f, RecoilRollV = 0.f;
	float RigBack = 0.f, RigUp = 0.f, RigPitch = 0.f, RigBackV = 0.f, RigUpV = 0.f, RigPitchV = 0.f;
	UPROPERTY() TObjectPtr<USceneComponent> Rig;     // the rifle hangs here, under the head, so it can kick on its own
	UPROPERTY() TObjectPtr<URollSfx> Sfx;
	TArray<FDopeRow> Dope;                  // the card's rows (DopeRows); drawn by the HUD as a laminated card
	float LasedM = 0.f, LasedAngle = 0.f, LaseShownUntil = 0.f;   // the scope's rangefinder: last reading
public:
	float TurretShownUntil = 0.f;           // the HUD shows the turret caps large for a moment after a click
private:
	bool bPrevFire = false;
	int32 AutoTestNext = 0;                 // ow.AutoTest: next plate to solve and shoot (server only)
	float AutoTestAt = 0.f;
	bool bAiRifle = false;                  // the solo spotter's shooter (server only, no controller)
	float AiShotAt = 0.f;
	FVector AiMark = FVector::ZeroVector;
	int32 AiShots = 0;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Barrel;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> BoltHandle;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Flash;
	float FlashUntil = 0.f;
	TArray<FTimerHandle> Landings;
	FTimerHandle WindGradeTimer;            // server: posts the wind call's grade once the round is down and the cams are done
};

/**
 * The spotter: a 20-60x spotting scope and a laser rangefinder. RMB holds the scope up, the wheel changes magnification,
 * LMB lases what the reticle is on and shows the line-of-sight distance for a few seconds. No rifle.
 */
UCLASS()
class THERANGE_API AOverwatchSpotterPawn : public AOverwatchPawn
{
	GENERATED_BODY()

public:
	AOverwatchSpotterPawn();
	virtual FString DeviceText() const override;

protected:
	virtual void SetupSeat() override;
	virtual void TickSeat(float Dt, APlayerController* PC) override;
	virtual void MagRange(float& OutMin, float& OutMax) const override { OutMin = OverwatchLoadout::CurrentStats().GlassLo; OutMax = OverwatchLoadout::CurrentStats().GlassHi; }

private:
	UFUNCTION(Server, Reliable) void ServerCall(const FString& Call, FVector_NetQuantize Mark);
	/** The wind call (OverwatchWindCall.h): LEFT/RIGHT set a hold in mils, right positive, and it goes to the rifle's glass. */
	UFUNCTION(Server, Reliable) void ServerWindCall(float Mils);
	void PostCall();
	FString RangeCall;                      // server: the last lase, so a wind call can ride on the same line
public:
	float WindCallMils = 0.f;               // owner and server
	bool bWindCalled = false;
private:
	float LasedM = 0.f, LasedAngleDeg = 0.f, LaseShownUntil = 0.f;
	bool bPrevLase = false;
};
