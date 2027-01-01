#include "OverwatchBallistics.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "TheRange.h"

namespace
{
	TAutoConsoleVariable<float> CvAir(TEXT("ow.AirDensity"), 1.05f, TEXT("Air density kg/m^3 (1.225 sea level; ~1.05 at 1800 m, a high valley)."));
	TAutoConsoleVariable<float> CvMach(TEXT("ow.SpeedOfSound"), 336.f, TEXT("Speed of sound m/s at the range (340 sea level 15 C; drops with altitude and cold)."));
	TAutoConsoleVariable<float> CvWind(TEXT("ow.Wind"), -1.f, TEXT("Wind speed m/s override (4.5 = 10 mph); -1 = the session wind the game state rolls and gusts."));
	TAutoConsoleVariable<float> CvWindDir(TEXT("ow.WindDir"), 90.f, TEXT("With ow.Wind >= 0: direction the air moves, world yaw degrees (90 = toward +Y: full value left-to-right for a shot along +X)."));
	float GWindSpeed = 0.f, GWindDir = 90.f, GWindGust = 1.f;
	float GZoneMul[3] = { 1.f, 1.f, 1.f }, GZoneDir[3] = { 0.f, 0.f, 0.f };   // the session's per-zone roll (game state)
	TAutoConsoleVariable<float> CvWindNear(TEXT("ow.WindNear"), 1.f, TEXT("Wind multiplier on top of the session's roll, 0-600 m along the shot."));
	TAutoConsoleVariable<float> CvWindMid(TEXT("ow.WindMid"), 1.f, TEXT("Wind multiplier on top of the session's roll, 600-1200 m along the shot."));
	TAutoConsoleVariable<float> CvWindFar(TEXT("ow.WindFar"), 1.f, TEXT("Wind multiplier on top of the session's roll, beyond 1200 m along the shot."));
	TAutoConsoleVariable<float> CvMv(TEXT("ow.MV"), 0.f, TEXT("Override muzzle velocity m/s (0 = the cartridge's)."));
	TAutoConsoleVariable<float> CvBc(TEXT("ow.BC"), 0.f, TEXT("Override G7 BC (0 = the cartridge's)."));
	TAutoConsoleVariable<float> CvStep(TEXT("ow.Step"), 0.002f, TEXT("Integrator step, seconds."));

	// G7 reference drag: Mach -> Cd. McCoy's table, the standard long-range boat-tail reference. [VERIFY] against a second source before M2 locks.
	struct FG7 { float M, Cd; };
	const FG7 G7[] = {
		{0.00f, 0.1198f}, {0.05f, 0.1197f}, {0.10f, 0.1196f}, {0.15f, 0.1194f}, {0.20f, 0.1193f}, {0.25f, 0.1194f}, {0.30f, 0.1194f}, {0.35f, 0.1194f},
		{0.40f, 0.1193f}, {0.45f, 0.1193f}, {0.50f, 0.1194f}, {0.55f, 0.1193f}, {0.60f, 0.1194f}, {0.65f, 0.1197f}, {0.70f, 0.1202f}, {0.725f, 0.1207f},
		{0.75f, 0.1215f}, {0.775f, 0.1226f}, {0.80f, 0.1242f}, {0.825f, 0.1266f}, {0.85f, 0.1306f}, {0.875f, 0.1368f}, {0.90f, 0.1464f}, {0.925f, 0.1660f},
		{0.95f, 0.2054f}, {0.975f, 0.2993f}, {1.00f, 0.3803f}, {1.025f, 0.4015f}, {1.05f, 0.4043f}, {1.075f, 0.4034f}, {1.10f, 0.4014f}, {1.125f, 0.3987f},
		{1.15f, 0.3955f}, {1.20f, 0.3884f}, {1.25f, 0.3810f}, {1.30f, 0.3732f}, {1.35f, 0.3657f}, {1.40f, 0.3580f}, {1.50f, 0.3440f}, {1.55f, 0.3376f},
		{1.60f, 0.3315f}, {1.65f, 0.3260f}, {1.70f, 0.3209f}, {1.75f, 0.3160f}, {1.80f, 0.3117f}, {1.85f, 0.3078f}, {1.90f, 0.3042f}, {1.95f, 0.3010f},
		{2.00f, 0.2980f}, {2.05f, 0.2951f}, {2.10f, 0.2922f}, {2.15f, 0.2892f}, {2.20f, 0.2864f}, {2.25f, 0.2835f}, {2.30f, 0.2807f}, {2.35f, 0.2779f},
		{2.40f, 0.2752f}, {2.45f, 0.2725f}, {2.50f, 0.2697f}, {2.55f, 0.2670f}, {2.60f, 0.2643f}, {2.65f, 0.2615f},
		{2.70f, 0.2588f}, {2.75f, 0.2561f}, {2.80f, 0.2533f}, {2.85f, 0.2506f}, {2.90f, 0.2479f}, {2.95f, 0.2451f}, {3.00f, 0.2424f},
	};

	float CdG7(float Mach)
	{
		const int32 N = UE_ARRAY_COUNT(G7);
		if (Mach <= G7[0].M) { return G7[0].Cd; }
		if (Mach >= G7[N - 1].M) { return G7[N - 1].Cd; }
		int32 Lo = 0, Hi = N - 1;
		while (Hi - Lo > 1) { const int32 Mid = (Lo + Hi) / 2; if (G7[Mid].M <= Mach) { Lo = Mid; } else { Hi = Mid; } }
		const float A = (Mach - G7[Lo].M) / (G7[Hi].M - G7[Lo].M);
		return FMath::Lerp(G7[Lo].Cd, G7[Hi].Cd, A);
	}

	constexpr float LbPerSqInToKgPerSqM = 703.0696f;
	constexpr float GravityMs2 = 9.80665f;

	float EffectiveMv(const OverwatchBallistics::FCartridge& C) { const float O = CvMv.GetValueOnAnyThread(); return O > 0.f ? O : C.MuzzleVelocity; }
	float EffectiveBc(const OverwatchBallistics::FCartridge& C) { const float O = CvBc.GetValueOnAnyThread(); return O > 0.f ? O : C.BcG7; }

	/** Litz's spin-drift fit: inches of drift after T seconds for stability SG; right for a right-hand twist. */
	float SpinDriftIn(float SG, float T) { return 1.25f * (SG + 1.2f) * FMath::Pow(FMath::Max(T, 0.f), 1.83f); }

	/**
	 * The integrator. Positions cm, velocities m/s. Stop() sees each new position and ends the flight when true (after the trace,
	 * so a hit always wins). bWind: sample the wind field; off for the card and the zero.
	 */
	void Integrate(UWorld* World, const OverwatchBallistics::FCartridge& C, const FVector& OriginCm, const FVector& Dir, bool bWind,
		const TArray<AActor*>& Ignore, float MaxTime, int32 PathEvery, TFunctionRef<bool(const FVector&)> Stop, OverwatchBallistics::FResult& Out)
	{
		const float Rho = CvAir.GetValueOnAnyThread();
		const float Vs = FMath::Max(CvMach.GetValueOnAnyThread(), 1.f);
		const float Dt = FMath::Clamp(CvStep.GetValueOnAnyThread(), 0.0005f, 0.01f);
		const float BcSi = FMath::Max(EffectiveBc(C), 0.05f) * LbPerSqInToKgPerSqM;
		const float K = Rho * PI / (8.f * BcSi);  // a = K * Cd * v^2

		const FVector D = Dir.GetSafeNormal();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, D).GetSafeNormal().IsNearlyZero() ? FVector::RightVector : FVector::CrossProduct(FVector::UpVector, D).GetSafeNormal();
		const FVector TargetDirXY = FVector(D.X, D.Y, 0.f).GetSafeNormal();

		FVector P = OriginCm;
		FVector V = D * EffectiveMv(C);
		float T = 0.f;
		float DriftPrevCm = 0.f;
		int32 Step = 0;

		FCollisionQueryParams Params(SCENE_QUERY_STAT(OverwatchRound), true);
		Params.AddIgnoredActors(Ignore);
		Params.bReturnPhysicalMaterial = true;

		Out = OverwatchBallistics::FResult();
		Out.Path.Reset();
		Out.Path.Add(P);

		while (T < MaxTime)
		{
			FVector W = FVector::ZeroVector;
			if (bWind) { W = OverwatchBallistics::WindAt(P, OriginCm, TargetDirXY); }
			const FVector Vrel = V - W;
			const float Speed = Vrel.Size();
			const float Mach = Speed / Vs;
			const FVector Accel = -Vrel.GetSafeNormal() * (K * CdG7(Mach) * Speed * Speed) + FVector(0.f, 0.f, -GravityMs2);

			V += Accel * Dt;
			FVector P1 = P + V * (Dt * 100.f);

			// Spin drift: a lateral walk that grows with time, applied as displacement so it does not feed back into drag.
			const float DriftCm = SpinDriftIn(C.StabilitySG, T + Dt) * 2.54f;
			P1 += Right * (DriftCm - DriftPrevCm);
			DriftPrevCm = DriftCm;

			T += Dt;
			++Step;

			if (World)
			{
				FHitResult Hit;
				if (World->LineTraceSingleByChannel(Hit, P, P1, ECC_Visibility, Params) && Hit.bBlockingHit)
				{
					Out.bHit = true;
					Out.Hit = Hit;
					Out.ImpactCm = Hit.ImpactPoint;
					Out.ImpactDir = V.GetSafeNormal();
					Out.ImpactSpeed = V.Size();
					Out.TimeOfFlight = T;
					Out.RangeM = FVector::Dist2D(OriginCm, Hit.ImpactPoint) * 0.01f;
					Out.SpinDriftCm = DriftCm;
					Out.Path.Add(Hit.ImpactPoint);
					return;
				}
			}

			P = P1;
			if (PathEvery > 0 && (Step % PathEvery) == 0) { Out.Path.Add(P); }
			if (Stop(P)) { break; }
		}

		Out.bHit = false;
		Out.ImpactCm = P;
		Out.ImpactDir = V.GetSafeNormal();
		Out.ImpactSpeed = V.Size();
		Out.TimeOfFlight = T;
		Out.RangeM = FVector::Dist2D(OriginCm, P) * 0.01f;
		Out.SpinDriftCm = DriftPrevCm;
		if (Out.Path.Last() != P) { Out.Path.Add(P); }
	}
}

namespace OverwatchBallistics
{
	const FCartridge& NormaMag338()
	{
		static const FCartridge C = { TEXT(".338 Norma Mag 300 gr"), 300.f, 820.f, 0.40f, 1.8f, 3 };   // 3 = the .338 code in ROLL's wound model
		return C;
	}

	float SpeedOfSound() { return FMath::Max(CvMach.GetValueOnAnyThread(), 1.f); }

	void SetWind(float SpeedMs, float DirDeg, float Gust) { GWindSpeed = SpeedMs; GWindDir = DirDeg; GWindGust = Gust; }
	void GetWind(float& OutSpeedMs, float& OutDirDeg, float& OutGust) { OutSpeedMs = GWindSpeed; OutDirDeg = GWindDir; OutGust = GWindGust; }

	void SetZones(const FVector& Mul, const FVector& DirOffsetDeg)
	{
		for (int32 I = 0; I < 3; ++I) { GZoneMul[I] = Mul[I]; GZoneDir[I] = DirOffsetDeg[I]; }
	}

	int32 ZoneOf(float AlongM) { return AlongM < 600.f ? 0 : (AlongM < 1200.f ? 1 : 2); }

	void ZoneWind(float AlongM, float& OutSpeedMs, float& OutDirDeg)
	{
		const float Override = CvWind.GetValueOnAnyThread();
		const int32 Z = ZoneOf(AlongM);
		const float Cv = Z == 0 ? CvWindNear.GetValueOnAnyThread() : (Z == 1 ? CvWindMid.GetValueOnAnyThread() : CvWindFar.GetValueOnAnyThread());
		// ow.Wind >= 0 is a fixed test wind: one speed and direction everywhere, the session's zones ignored (AutoTest uses 0).
		if (Override >= 0.f) { OutSpeedMs = Override * Cv; OutDirDeg = CvWindDir.GetValueOnAnyThread(); return; }
		OutSpeedMs = GWindSpeed * GWindGust * GZoneMul[Z] * Cv;
		OutDirDeg = GWindDir + GZoneDir[Z];
	}

	FVector WindAt(const FVector& WorldCm, const FVector& OriginCm, const FVector& TargetDirXY)
	{
		// Three zones by how far along the shot the round is: 0-600 m near, 600-1200 mid, beyond far. Each has its own
		// strength and a few degrees of its own direction, rolled per session, so the hide's wind is not the target's.
		const float AlongM = FVector::DotProduct(WorldCm - OriginCm, TargetDirXY) * 0.01f;
		float Speed = 0.f, DirDeg = 0.f;
		ZoneWind(AlongM, Speed, DirDeg);
		if (FMath::IsNearlyZero(Speed)) { return FVector::ZeroVector; }
		const float Yaw = FMath::DegreesToRadians(DirDeg);
		return FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f) * Speed;
	}

	void Fly(UWorld* World, const FCartridge& C, const FVector& OriginCm, const FVector& Dir, const TArray<AActor*>& Ignore, float MaxTime, float FloorZcm, int32 PathEvery, FResult& Out)
	{
		Integrate(World, C, OriginCm, Dir, true, Ignore, MaxTime, PathEvery, [FloorZcm](const FVector& P) { return P.Z < FloorZcm; }, Out);
	}

	float ZeroAngle(const FCartridge& C, float ZeroRangeM)
	{
		FResult R;
		const float RangeCm = ZeroRangeM * 100.f;
		Integrate(nullptr, C, FVector::ZeroVector, FVector::ForwardVector, false, {}, 10.f, 0, [RangeCm](const FVector& P) { return P.X >= RangeCm; }, R);
		const float DropCm = -R.ImpactCm.Z;
		return FMath::Atan2(DropCm, RangeCm);
	}

	void Solve(const FCartridge& C, float ZeroRangeM, float RangeM, float AngleDeg, float& OutElevMils, float& OutTof, float& OutDriftMils)
	{
		const float Zero = ZeroAngle(C, ZeroRangeM);
		const float A = FMath::DegreesToRadians(AngleDeg);
		const FVector Los(FMath::Cos(A), 0.f, FMath::Sin(A));
		const FVector Up(-FMath::Sin(A), 0.f, FMath::Cos(A));  // perpendicular to the line of sight, in its vertical plane
		const float RangeCm = RangeM * 100.f;

		auto Miss = [&](float Theta, FResult& R) -> float
		{
			const FVector Dir = Los * FMath::Cos(Theta) + Up * FMath::Sin(Theta);
			Integrate(nullptr, C, FVector::ZeroVector, Dir, false, {}, 10.f, 0, [&](const FVector& P) { return FVector::DotProduct(P, Los) >= RangeCm; }, R);
			return FVector::DotProduct(R.ImpactCm, Up);  // + above the line of sight
		};

		float Lo = 0.f, Hi = FMath::DegreesToRadians(6.f);
		FResult R;
		for (int32 I = 0; I < 40; ++I)
		{
			const float Mid = 0.5f * (Lo + Hi);
			if (Miss(Mid, R) < 0.f) { Lo = Mid; } else { Hi = Mid; }
		}
		const float Theta = 0.5f * (Lo + Hi);
		Miss(Theta, R);
		OutElevMils = (Theta - Zero) * 1000.f;
		OutTof = R.TimeOfFlight;
		OutDriftMils = RangeM > 1.f ? (R.SpinDriftCm / RangeCm) * 1000.f : 0.f;
	}

	void LogRangeCard(const FCartridge& C, float ZeroRangeM, float HideHeightM)
	{
		UE_LOG(LogTheRange, Display, TEXT("OW card: %s  MV %.0f m/s  G7 %.3f  air %.3f  sound %.0f  zero %.0f m  hide %.0f m up"),
			C.Name, EffectiveMv(C), EffectiveBc(C), CvAir.GetValueOnAnyThread(), CvMach.GetValueOnAnyThread(), ZeroRangeM, HideHeightM);
		UE_LOG(LogTheRange, Display, TEXT("OW card:  range   angle   elev(mil)   tof(s)   drift(mil)   speed(m/s)"));
		for (int32 RangeM = 100; RangeM <= 1800; RangeM += 100)
		{
			const float Angle = -FMath::RadiansToDegrees(FMath::Atan2(HideHeightM, float(RangeM)));
			float Elev = 0.f, Tof = 0.f, Drift = 0.f;
			Solve(C, ZeroRangeM, float(RangeM), Angle, Elev, Tof, Drift);
			FResult R;
			const float A = FMath::DegreesToRadians(Angle);
			const float RangeCm = RangeM * 100.f;
			Integrate(nullptr, C, FVector::ZeroVector, FVector(FMath::Cos(A), 0.f, FMath::Sin(A)), false, {}, 10.f, 0, [&](const FVector& P) { return P.X * FMath::Cos(A) + P.Z * FMath::Sin(A) >= RangeCm; }, R);
			UE_LOG(LogTheRange, Display, TEXT("OW card:  %5d   %5.1f   %8.2f   %6.2f   %8.2f   %8.0f"), RangeM, Angle, Elev, Tof, Drift, R.ImpactSpeed);
		}
	}
}
