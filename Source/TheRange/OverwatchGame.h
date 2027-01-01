#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/HUD.h"
#include "OverwatchCourse.h"
#include "OverwatchHudState.h"
#include "OverwatchGame.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UPrimitiveComponent;
class UStaticMeshComponent;

/** Which seat in the hide. */
UENUM()
enum class EOverwatchRole : uint8 { None, Sniper, Spotter };

/** Where the compound stands: 1480 m out, 210 m right of the plate lines (world cm). The track ends at its gate. */
constexpr float OverwatchCompoundX = 148000.f;
constexpr float OverwatchCompoundY = 21000.f;

/**
 * The wadi: a dry riverbed meandering down the left of the valley floor (world cm), the one place water runs when it runs -
 * a damp sandy bed, irrigated strips and greener scrub tight along its banks, dry everywhere else. One definition shared by
 * the ground's carve, its paint, the scrub and the terrain material's HLSL (which formats these constants in).
 */
namespace OverwatchWadi
{
	constexpr double Mid = -25000.0, A1 = 5000.0, L1 = 38000.0, A2 = 2200.0, L2 = 13000.0, P2 = 1.3;
	constexpr double FadeX0 = 25000.0, FadeX1 = 40000.0;   // it comes in below the hide's drop, not under it
	inline double CentreY(double X) { return Mid + A1 * FMath::Sin(X / L1) + A2 * FMath::Sin(X / L2 + P2); }
	/** Distance across the channel from its centreline (cm), slope-corrected. */
	inline double Dist(double X, double Y)
	{
		const double D = A1 / L1 * FMath::Cos(X / L1) + A2 / L2 * FMath::Cos(X / L2 + P2);
		return FMath::Abs(Y - CentreY(X)) / FMath::Sqrt(1.0 + D * D);
	}
	inline double On(double X) { const double T = FMath::Clamp((X - FadeX0) / (FadeX1 - FadeX0), 0.0, 1.0); return T * T * (3.0 - 2.0 * T); }
}

/**
 * OVERWATCH range (M1): a code-built valley from RollGround::Heightfield - the hide on a ridge at ow.HideZ, a rough floor, side
 * slopes, a far wall - with steel plates at 1000 / 1200 / 1500 / 1800 m for the validation table. No assets; the Fab heightmap
 * replaces the floor once an editor session imports it.
 */
UCLASS()
class THERANGE_API AOverwatchRange : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchRange();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;   // the windsock and the flags follow the wind
	/** Builds the valley once, on every machine (deterministic: same seed, same mesh). */
	void Build();

	/** Eye position for a seat: the hide is at the origin, the sniper on the left, the spotter 1.2 m to the right. */
	FVector SeatLocation(EOverwatchRole InSeat) const;
	float HideZ() const { return HideTopZ; }
	/** Height of the built ground at (X, Y), world cm. */
	double GroundZ(double X, double Y) const;
	/** The ground before building sites are levelled. */
	double GroundZRaw(double X, double Y) const;
	/** The ground's layer weights at a point (world cm): R rock, G dry grass, B track. The terrain paint and the impact dust read it. */
	FLinearColor SurfaceMix(double X, double Y) const;

	/** Plates by index: centre, size (Y, Z extent, cm), range label. */
	struct FPlate { FVector Center; float Width = 60.f; float Height = 100.f; int32 RangeM = 0; };
	const TArray<FPlate>& Plates() const { return PlateList; }
	/** The plate a hit component is, or -1. */
	int32 PlateIndex(const UPrimitiveComponent* Comp) const;

private:
	UStaticMeshComponent* Box(const TCHAR* Name, const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* Paint, bool bCollide, const FRotator& Rot = FRotator::ZeroRotator);
	/** A surface on ROLL's block master (texture + normal, world-space tiling); flat colour on the engine material when the master is missing. */
	UMaterialInstanceDynamic* Chip(const FColor& Color, const TCHAR* Tex, float Scale, float Strength, float Rough);

	UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> Master;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Paints;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PlateParts;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> WindVanes;   // pivots that swing with the wind: the sock, the flags
	TArray<float> VanePhase;

	// Scenery (OverwatchScenery.cpp): the light and the air, scrub and boulders, the track, the compound and its vehicles,
	// ruins at the near bay, birds over the compound, a cook fire's smoke and the dust the wind lifts.
	void Dress();
	void TickScenery(float DeltaSeconds);
	/** Swaps a plant mesh's materials for the wind-sway material on its own textures (ow.FoliageSway). */
	void ApplySway(class UMeshComponent* C, bool bRigid = false);
	/** The dirt track, 0 = the near bay, 1 = the compound gate (world cm). The ground darkens along it; the SUV sits on it. */
	static FVector2D TrackPoint(float T);
	double TrackDistance(double X, double Y) const;
	/** Distance to the nearest footpath (the small compounds' trails down to the wadi and the track), world cm. */
	double PathDistance(double X, double Y) const;
	/** The small mud-brick compounds out on the floor and foothills (OverwatchScenery.cpp): centres, world cm. */
	static TArray<FVector2D> SmallCompounds();
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MiragePaint;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> AerialPaint;
	/** Scrub paints: their wind params follow the session wind every tick (foliage sway). */
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> SwayPaints;
	UPROPERTY() TArray<TObjectPtr<UActorComponent>> Extras;
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> BirdPivots;
	TArray<float> BirdPhase, BirdRadius, BirdRate;
	FVector ChimneyTop = FVector::ZeroVector;
	float SmokeTimer = 0.f, DustTimer = 0.f;
	bool bMemReported = false;
	float DressedAt = 0.f;   // world seconds when Dress finished (look-dev shot sequences time from it)
	UPROPERTY() TObjectPtr<class ACameraActor> LookCam;
	TArray<FPlate> PlateList;
	float HideTopZ = 0.f;
	/** Erosion of the walls (OverwatchErosion.h), as a height offset on a coarse grid over the valley mesh, walls only. */
	void BuildErosion();
	double ErosionAt(double X, double Y) const;
	TArray<float> ErodeDelta;
	int32 ErodeNx = 0, ErodeNy = 0;
	bool bErodeBuilding = false;
	int32 Seed = 1337;
};

/** A dust splash where a round lands: grows and darkens over a second, then goes. Spawned on every client from the replicated impact. */
UCLASS()
class THERANGE_API AOverwatchSplash : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchSplash();
	virtual void Tick(float DeltaSeconds) override;
	void Start(const FVector& At, const FVector& Normal, float SizeCm, const FLinearColor& Color, float LifeSeconds);

private:
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Paint;
	FVector Base = FVector::ZeroVector;
	FVector Up = FVector::UpVector;
	float Size = 100.f, Life = 1.f, Age = 0.f;
	FLinearColor Tint = FLinearColor::White;
};

/** Shared, replicated state of the pair's mission. */
UCLASS()
class THERANGE_API AOverwatchGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	AOverwatchGameState();
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** The session wind, rolled by the server: mean m/s and the direction the air moves (world yaw). Gusts are computed from time on every machine. */
	UPROPERTY(Replicated) float WindSpeed = 0.f;
	UPROPERTY(Replicated) float WindDir = 90.f;
	/** Per-zone roll, near / mid / far: speed multipliers and direction offsets in degrees. */
	UPROPERTY(Replicated) FVector WindZoneMul = FVector(1.f, 1.f, 1.f);
	UPROPERTY(Replicated) FVector WindZoneDir = FVector::ZeroVector;
	float Gust() const;
	/** The spotter's last call, for the sniper's glass. */
	UPROPERTY(Replicated) FString SpotterCall;
	UPROPERTY(Replicated) float SpotterCallAt = -100.f;

	UPROPERTY(Replicated) int32 RoundsFired = 0;
	UPROPERTY(Replicated) int32 PlateHits = 0;
	UPROPERTY(Replicated) float LastTof = 0.f;
	UPROPERTY(Replicated) float LastRangeM = 0.f;
	UPROPERTY(Replicated) int32 Score = 0;
	UPROPERTY(Replicated) FString LastCall;   // ow.Debug only: where the last round went, in the spotter's words

	// Course of fire (OverwatchCourse.h, OverwatchCourseGlue.cpp): the server runs Course; these mirror it to both seats.
	UPROPERTY(Replicated) uint8 CoursePhase = 0;
	UPROPERTY(Replicated) int32 CourseStage = 0;
	UPROPERTY(Replicated) int32 CourseRoundsLeft = 0;
	UPROPERTY(Replicated) int32 CourseHits = 0;
	UPROPERTY(Replicated) int32 CourseScore = 0;
	UPROPERTY(Replicated) int32 CourseTotalHits = 0;
	UPROPERTY(Replicated) float CourseEndsAt = 0.f;        // server world seconds: the brief's end, then par
	UPROPERTY(Replicated) TArray<int32> CourseStages;      // per stage, OverwatchCourse::Pack(points, hits)
	/** Server: start from free fire, abort a running course, clear a finished card. */
	void CourseToggle();
	/** Server: a round resolved. Kind is OverwatchCourse::EShot. */
	void CourseShot(uint8 Kind, int32 PlateRangeM);
	void CourseTick();

private:
	void CourseSync();
	OverwatchCourse::FCourse Course;
};

/**
 * OVERWATCH: two players in one hide. The first controller to join sits behind the rifle, the second behind the spotting scope;
 * ow.Role forces a seat for solo testing. Listen server: host with ?listen, join by IP. The ranges are real.
 */
UCLASS()
class THERANGE_API AOverwatchGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AOverwatchGameMode();
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual UClass* GetDefaultPawnClassForController_Implementation(AController* InController) override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer, const FTransform& SpawnTransform) override;

	AOverwatchRange* Range() const { return RangeActor; }
	EOverwatchRole RoleOf(const AController* C) const;

private:
	EOverwatchRole AssignRole(AController* C);

	UPROPERTY() TObjectPtr<AOverwatchRange> RangeActor;
	TMap<TWeakObjectPtr<AController>, EOverwatchRole> Seats;
};

/** The course of fire's stage card and result card (OverwatchCourseGlue.cpp). */
void OverwatchCourseDraw(AHUD& Hud, const AOverwatchGameState& GS, float W, float H, bool bGlassed);

/** The glass: scope tube, mil reticle, the sniper's dials, the spotter's rangefinder readout. Each player sees only their own. */
UCLASS()
class THERANGE_API AOverwatchHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void DrawReticle(float CenterX, float CenterY, float PixelsPerMil, float Radius, int32 Every, const FLinearColor& Color);
	void DrawTube(float CenterX, float CenterY, float Radius);
	/** The hit marker at the reticle, the pops at the targets, the feed and score in the corner - each only where Show allows. */
	void DrawFeedback(float CenterX, float CenterY, const OverwatchHud::FShow& Show);
	/** The dope card taped to the stock: a worn laminated card, range / mils / time of flight. */
	void DrawDopeCard(float W, float H);
	/** After the round lands: range, time of flight, impact speed, what it did, the points. Fades in and out (OverwatchHudState.h). */
	void DrawShotCard(float W, float H, float Alpha);
	/** While a cam runs: the one thing on screen. */
	void DrawSkipHint(float W, float H);
	/** The elevation and windage turret caps, read from above, scrolling past an index as they click. */
	void DrawTurrets(float W, float H);
};
