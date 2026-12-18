#pragma once

#include "CoreMinimal.h"

class UWorld;

/**
 * OVERWATCH exterior ballistics: point-mass G7 drag model, stepped in SI, world traces per step. Separate from ROLL's
 * hitscan weapon on purpose: ROLL's rounds cross 5-40 m and arrive where you point; these cross 1000-1800 m and arrive
 * where the drop, the wind, the spin and the angle put them. Terminal work (wounds, penetration, kill-cam) stays ROLL's.
 */
namespace OverwatchBallistics
{
	/** One load. Mass in grains, muzzle velocity m/s, G7 ballistic coefficient lb/in^2, twist-stability factor for spin drift. */
	struct FCartridge
	{
		const TCHAR* Name = TEXT("");
		float MassGrains = 300.f;
		float MuzzleVelocity = 820.f;
		float BcG7 = 0.40f;
		float StabilitySG = 1.8f;
		int32 RollCaliber = 2;   // ROLL wound-model caliber code to hand to RollEvaluateWound (1 = 9mm, 2 = 7.62; .338 needs its own - open with the roll lane)
	};

	/** .338 Norma Magnum, ~300 gr. [VERIFY] numbers against a published table before locking (handoff §4). */
	const FCartridge& NormaMag338();

	/** Wind at a world point, m/s, world axes: the session wind (set by the game state, gusting) in three zones along the shot. ow.Wind >= 0 overrides. */
	FVector WindAt(const FVector& WorldCm, const FVector& OriginCm, const FVector& TargetDirXY);
	/** The session wind: mean speed m/s, direction the air moves (world yaw deg), and the gust factor right now. */
	void SetWind(float SpeedMs, float DirDeg, float Gust);
	void GetWind(float& OutSpeedMs, float& OutDirDeg, float& OutGust);
	/** The session's per-zone roll (near 0-600 m, mid 600-1200, far beyond): speed multipliers and direction offsets, degrees. */
	void SetZones(const FVector& Mul, const FVector& DirOffsetDeg);
	/** The gusted wind in the zone this far downrange of the hide, m/s and the direction the air moves (world yaw). */
	void ZoneWind(float AlongM, float& OutSpeedMs, float& OutDirDeg);

	struct FStep
	{
		FVector PosCm;
		FVector VelMs;
		float T = 0.f;
	};

	struct FResult
	{
		bool bHit = false;
		FHitResult Hit;
		FVector ImpactCm = FVector::ZeroVector;
		FVector ImpactDir = FVector::ForwardVector;
		float ImpactSpeed = 0.f;      // m/s
		float TimeOfFlight = 0.f;     // s
		float RangeM = 0.f;           // horizontal distance to impact
		float SpinDriftCm = 0.f;      // applied lateral drift at impact
		TArray<FVector> Path;         // every Nth step, for the trace and the cam
	};

	/**
	 * Fly one round. Origin/Dir in world cm. With a World, each step is a line trace (Visibility) and the first blocking hit ends
	 * the flight; with none, the round flies until it drops below FloorZcm or MaxTime. PathEvery: keep every Nth step.
	 */
	void Fly(UWorld* World, const FCartridge& C, const FVector& OriginCm, const FVector& Dir, const TArray<AActor*>& Ignore, float MaxTime, float FloorZcm, int32 PathEvery, FResult& Out);

	/** Launch elevation (radians above the line of sight) that zeroes the round at ZeroRangeM on flat ground. */
	float ZeroAngle(const FCartridge& C, float ZeroRangeM);

	/**
	 * Mils of elevation above the ZeroRangeM zero to hit at RangeM along a line of sight inclined AngleDeg (positive = uphill),
	 * plus time of flight and spin drift in mils. No world, no wind. Used for the range card and the validation table.
	 */
	void Solve(const FCartridge& C, float ZeroRangeM, float RangeM, float AngleDeg, float& OutElevMils, float& OutTof, float& OutDriftMils);

	/** ow.SpeedOfSound, m/s (never below 1). */
	float SpeedOfSound();

	/** Logs the range card 100..1800 m at the given hide angle: a crib for the spotter's card. */
	void LogRangeCard(const FCartridge& C, float ZeroRangeM, float HideHeightM);
}
