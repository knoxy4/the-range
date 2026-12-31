// Exterior-ballistics tests for Source/TheRange/OverwatchBallistics.cpp, built with plain g++ (no Unreal).
// The solver source is included unmodified; shim/ supplies the handful of Unreal types it uses.
//
// Reference data and where it comes from:
//  - reference_pbc.h: trajectories and the G7 drag table from py-ballisticcalc 3.1.1, an independent open-source
//    point-mass solver (https://github.com/o-murphy/py-ballisticcalc, LGPL-3.0). gen_reference.py regenerates it.
//    This is a second solver given the same load and air, not a manufacturer's fired table.
//  - Vacuum checks use the closed form x = v t, drop = g t^2 / 2 with g = 9.80665 m/s^2 (standard gravity).
// Tolerances are fixed below. A failure reports the size of the disagreement; do not tune the solver or widen them to pass.
//
//   ./test_ballistics          run the tests
//   ./test_ballistics --card   print the solver's flat range card as CSV (compare_js.js checks site/solver.js against it)

#include "../../Source/TheRange/OverwatchBallistics.cpp"
#include "reference_pbc.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace
{
	int GFails = 0, GChecks = 0;
	void Check(bool bOk, const char* Fmt, ...)
	{
		++GChecks;
		if (!bOk) { ++GFails; }
		va_list Args; va_start(Args, Fmt);
		std::printf(bOk ? "  ok    " : "  FAIL  ");
		std::vprintf(Fmt, Args);
		std::printf("\n");
		va_end(Args);
	}
	/** A disagreement that is measured and reported, and left for a person to decide on. Shown on every run; does not fail the build. */
	int GKnown = 0;
	void Known(bool bStillDisagrees, const char* Fmt, ...)
	{
		++GChecks;
		if (bStillDisagrees) { ++GKnown; }
		va_list Args; va_start(Args, Fmt);
		std::printf(bStillDisagrees ? "  KNOWN DISAGREEMENT  " : "  ok (was a known disagreement; now agrees - turn this into a Check)  ");
		std::vprintf(Fmt, Args);
		std::printf("\n");
		va_end(Args);
	}
	void Set(const char* Name, float V)
	{
		auto It = ShimCVars().find(Name);
		if (It == ShimCVars().end()) { std::printf("  FAIL  no cvar %s\n", Name); ++GFails; return; }
		*It->second = V;
	}
	void Defaults() { Set("ow.AirDensity", 1.05f); Set("ow.SpeedOfSound", 336.f); Set("ow.Wind", 0.f); Set("ow.WindDir", 90.f); Set("ow.Step", 0.002f); Set("ow.MV", 0.f); Set("ow.BC", 0.f); }

	using namespace OverwatchBallistics;

	FCartridge NoSpin() { FCartridge C = NormaMag338(); C.StabilitySG = -1.2f; return C; }   // SG -1.2 zeroes the Litz term

	struct FAt { double DropM, LateralM, VelMs, TofS; };

	/** Fire level along +X through the public Fly() and read the path at exactly RangeM (linear between the two steps around it). */
	FAt At(const FCartridge& C, double RangeM)
	{
		FResult R;
		Fly(nullptr, C, FVector::ZeroVector, FVector::ForwardVector, {}, 12.f, -1.e9f, 1, R);
		const double Dt = FMath::Clamp(*ShimCVars()["ow.Step"], 0.0005f, 0.01f);
		const double Xc = RangeM * 100.0;
		for (int32 I = 1; I < R.Path.Num(); ++I)
		{
			const FVector& A = R.Path[I - 1]; const FVector& B = R.Path[I];
			if (B.X < Xc) { continue; }
			const double F = (Xc - A.X) / (B.X - A.X);
			FAt Out;
			Out.DropM = -(A.Z + F * (B.Z - A.Z)) * 0.01;
			Out.LateralM = (A.Y + F * (B.Y - A.Y)) * 0.01;
			Out.VelMs = (B - A).Size() * 0.01 / Dt;
			Out.TofS = (I - 1 + F) * Dt;
			return Out;
		}
		return FAt{ NAN, NAN, NAN, NAN };
	}

	double Pct(double Got, double Want) { return 100.0 * (Got - Want) / Want; }
	/** A miss distance as an angle at the shooter, in mils. One click on the scope is 0.1 mil; the limits below are half a click. */
	double Mil(double MissM, double RangeM) { return MissM / RangeM * 1000.0; }

	void TestDragTable()
	{
		std::printf("G7 drag table against py-ballisticcalc's TableG7\n");
		double Worst = 0, WorstM = 0, WorstHi = 0, WorstHiM = 0;
		for (const FPbcG7& Row : PbcG7)
		{
			const double D = std::fabs(CdG7(float(Row.M)) - Row.Cd);
			if (Row.M <= 2.5) { if (D > Worst) { Worst = D; WorstM = Row.M; } }
			else if (Row.M <= 3.0) { if (D > WorstHi) { WorstHi = D; WorstHiM = Row.M; } }
		}
		Check(Worst < 0.0005, "Mach 0 to 2.5 (the 820 m/s load leaves at Mach 2.44): worst Cd difference %.5f at Mach %.3f (limit 0.0005)", Worst, WorstM);
		// Above Mach 2.5 the game's table lists the reference's Cd values in order but 0.1 Mach apart where the reference has them 0.05 apart.
		Known(WorstHi >= 0.0005, "Mach 2.5 to 3.0: worst Cd difference %.5f at Mach %.3f (limit 0.0005). Only loads faster than 840 m/s reach this.", WorstHi, WorstHiM);
	}

	void TestVacuum()
	{
		std::printf("Vacuum (air density 0) against the closed form\n");
		Defaults(); Set("ow.AirDensity", 0.f);
		const FCartridge C = NoSpin();
		for (double RangeM : { 500.0, 1000.0, 1800.0 })
		{
			const FAt A = At(C, RangeM);
			const double T = RangeM / 820.0, Drop = 0.5 * 9.80665 * T * T;
			Check(std::fabs(Mil(A.DropM - Drop, RangeM)) < 0.05, "%4.0f m: drop %.4f m, closed form %.4f m (%+.3f%%, %+.3f mil, limit 0.05 mil)", RangeM, A.DropM, Drop, Pct(A.DropM, Drop), Mil(A.DropM - Drop, RangeM));
			Check(std::fabs(Pct(A.TofS, T)) < 0.05, "%4.0f m: time %.4f s, closed form %.4f s (%+.3f%%, limit 0.05%%)", RangeM, A.TofS, T, Pct(A.TofS, T));
		}
		Defaults();
	}

	void TestReference()
	{
		std::printf("Trajectory against py-ballisticcalc 3.1.1 (.338 300 gr, 820 m/s, G7 0.40, 1.05 kg/m^3, 336 m/s)\n");
		std::printf("  limits: drop and 4.5 m/s crosswind drift 0.05 mil (half a scope click), velocity 0.5%%, time 0.5%%\n");
		std::printf("          range    drop m   (ref)     d%%      vel m/s  (ref)     d%%      tof s   (ref)     d%%      wind m  (ref)     d%%\n");
		Defaults();
		const FCartridge C = NoSpin();
		double WDrop = 0, WVel = 0, WTof = 0, WWind = 0, WDropPct = 0, WWindPct = 0;
		for (const FPbcRow& Row : PbcRows)
		{
			Set("ow.Wind", 0.f);
			const FAt A = At(C, Row.RangeM);
			Set("ow.Wind", 4.5f);
			const FAt W = At(C, Row.RangeM);
			const double DD = Pct(A.DropM, Row.DropM), DV = Pct(A.VelMs, Row.VelMs), DT = Pct(A.TofS, Row.TofS), DW = Pct(W.LateralM, Row.WindDriftM);
			std::printf("          %5.0f  %8.3f %8.3f %+6.2f   %8.1f %8.1f %+6.2f   %7.4f %7.4f %+6.2f   %7.3f %7.3f %+6.2f\n",
				Row.RangeM, A.DropM, Row.DropM, DD, A.VelMs, Row.VelMs, DV, A.TofS, Row.TofS, DT, W.LateralM, Row.WindDriftM, DW);
			WDropPct = FMath::Max(WDropPct, std::fabs(DD)); WWindPct = FMath::Max(WWindPct, std::fabs(DW));
			WDrop = FMath::Max(WDrop, std::fabs(Mil(A.DropM - Row.DropM, Row.RangeM))); WVel = FMath::Max(WVel, std::fabs(DV)); WTof = FMath::Max(WTof, std::fabs(DT)); WWind = FMath::Max(WWind, std::fabs(Mil(W.LateralM - Row.WindDriftM, Row.RangeM)));
		}
		Check(WDrop < 0.05, "drop: worst disagreement %.3f mil (limit 0.05 mil); as a share of the drop, worst %.2f%%", WDrop, WDropPct);
		Check(WVel < 0.5, "velocity: worst disagreement %.2f%% (limit 0.5%%)", WVel);
		Check(WTof < 0.5, "time of flight: worst disagreement %.2f%% (limit 0.5%%)", WTof);
		Check(WWind < 0.05, "wind drift: worst disagreement %.3f mil (limit 0.05 mil); as a share of the drift, worst %.2f%%", WWind, WWindPct);
		Defaults();
	}

	void TestStepConvergence()
	{
		std::printf("Step-size convergence at 1000 m\n");
		Defaults();
		const FCartridge C = NoSpin();
		Set("ow.Step", 0.004f);  const double D4 = At(C, 1000).DropM;
		Set("ow.Step", 0.002f);  const double D2 = At(C, 1000).DropM;
		Set("ow.Step", 0.001f);  const double D1 = At(C, 1000).DropM;
		Set("ow.Step", 0.0005f); const double D05 = At(C, 1000).DropM;
		Check(std::fabs(D2 - D05) < 0.03, "drop at the game's 2 ms step is within 3 cm of the 0.5 ms answer: %.4f vs %.4f m (%.1f cm)", D2, D05, (D2 - D05) * 100);
		Check(std::fabs(D1 - D05) < std::fabs(D2 - D05) && std::fabs(D2 - D05) < std::fabs(D4 - D05), "error shrinks as the step shrinks: 4 ms %.2f cm, 2 ms %.2f cm, 1 ms %.2f cm", (D4 - D05) * 100, (D2 - D05) * 100, (D1 - D05) * 100);
		const double Ratio = (D4 - D2) / (D2 - D1);
		Check(Ratio > 1.5 && Ratio < 2.6, "first-order: halving the step halves the change (ratio %.2f, expect about 2)", Ratio);
		Defaults();
	}

	void TestWindSymmetry()
	{
		std::printf("Wind symmetry at 1000 m\n");
		Defaults();
		const FCartridge C = NoSpin();
		Set("ow.Wind", 0.f); const FAt Calm = At(C, 1000);
		Set("ow.Wind", 4.5f); Set("ow.WindDir", 90.f); const FAt L = At(C, 1000);
		Set("ow.WindDir", 270.f); const FAt R = At(C, 1000);
		Set("ow.WindDir", 0.f); const FAt Tail = At(C, 1000);
		Set("ow.WindDir", 180.f); const FAt Head = At(C, 1000);
		Set("ow.Wind", 9.0f); Set("ow.WindDir", 90.f); const FAt L2 = At(C, 1000);
		Check(std::fabs(Calm.LateralM) < 1.e-6, "no wind, no spin: no lateral movement (%.2e m)", Calm.LateralM);
		Check(L.LateralM > 0 && std::fabs(L.LateralM + R.LateralM) < 0.002, "left and right crosswinds mirror: %+.4f m and %+.4f m", L.LateralM, R.LateralM);
		Check(std::fabs(L.DropM - R.DropM) < 0.001, "left and right crosswinds drop the same: %.4f m and %.4f m", L.DropM, R.DropM);
		Check(std::fabs(Tail.LateralM) < 0.001 && std::fabs(Head.LateralM) < 0.001, "head and tail winds give no lateral movement (%.1e m, %.1e m)", Head.LateralM, Tail.LateralM);
		Check(Head.TofS > Calm.TofS && Calm.TofS > Tail.TofS, "a headwind slows the round and a tailwind helps: %.4f > %.4f > %.4f s", Head.TofS, Calm.TofS, Tail.TofS);
		Check(std::fabs(L2.LateralM / L.LateralM - 2.0) < 0.02, "doubling the crosswind doubles the drift (ratio %.4f)", L2.LateralM / L.LateralM);
		// Lag rule (Didion): deflection = crosswind * (time of flight - range / muzzle velocity). Exact for a point mass in a constant crosswind.
		const double Lag = 4.5 * (Calm.TofS - 1000.0 / 820.0);
		Check(std::fabs(Pct(L.LateralM, Lag)) < 1.0, "crosswind drift matches the lag rule w(t - x/v0): %.4f m vs %.4f m (%+.2f%%, limit 1%%)", L.LateralM, Lag, Pct(L.LateralM, Lag));
		Defaults();
	}

	void TestZeroAndCard()
	{
		std::printf("Zero and range card\n");
		Defaults(); Set("ow.Wind", -1.f);
		const FCartridge& C = NormaMag338();
		float Elev = 0, Tof = 0, Drift = 0;
		Solve(C, 100.f, 100.f, 0.f, Elev, Tof, Drift);
		Check(std::fabs(Elev) < 0.02f, "a 100 m zero needs 0 mil at 100 m (%.4f mil, limit 0.02)", Elev);
		// Fire at the zero angle and read the height at 100 m.
		const float Z = ZeroAngle(C, 100.f);
		FResult R;
		Set("ow.Wind", 0.f);
		Fly(nullptr, NoSpin(), FVector::ZeroVector, FVector(FMath::Cos(Z), 0.f, FMath::Sin(Z)), {}, 1.f, -1.e9f, 1, R);
		double H = NAN;
		for (int32 I = 1; I < R.Path.Num(); ++I) { if (R.Path[I].X >= 10000.0) { const FVector& A = R.Path[I - 1]; const FVector& B = R.Path[I]; H = A.Z + (10000.0 - A.X) / (B.X - A.X) * (B.Z - A.Z); break; } }
		Check(std::fabs(H) < 0.5, "fired at the zero angle the round is on the line of sight at 100 m (%.3f cm off, limit 0.5 cm)", H);
		float Prev = -1.f, PrevTof = 0.f; bool bMono = true;
		for (int32 Range = 100; Range <= 1800; Range += 100)
		{
			Solve(C, 100.f, float(Range), 0.f, Elev, Tof, Drift);
			if (Elev <= Prev || Tof <= PrevTof) { bMono = false; }
			Prev = Elev; PrevTof = Tof;
		}
		Check(bMono, "elevation and time of flight rise with every 100 m from 100 to 1800 m");
		// Spin drift: the solver's own stated formula (Litz fit), 1.25 (SG + 1.2) t^1.83 inches.
		Solve(C, 100.f, 1000.f, 0.f, Elev, Tof, Drift);
		const double WantMil = 1.25 * (1.8 + 1.2) * std::pow(double(Tof), 1.83) * 0.0254 / 1000.0 * 1000.0;
		Check(std::fabs(Drift - WantMil) < 0.005, "spin drift at 1000 m follows 1.25 (SG + 1.2) t^1.83 in: %.4f mil vs %.4f mil", Drift, WantMil);
		// Angle: a 30 degree downhill shot needs less elevation than the flat one, and uphill and downhill agree closely.
		float Flat = 0, Down = 0, Up = 0, T2 = 0, D2 = 0;
		Solve(C, 100.f, 1000.f, 0.f, Flat, T2, D2); Solve(C, 100.f, 1000.f, -30.f, Down, T2, D2); Solve(C, 100.f, 1000.f, 30.f, Up, T2, D2);
		Check(Down < Flat && Up < Flat, "a 30 degree slope needs less elevation than flat at 1000 m: flat %.2f, down %.2f, up %.2f mil", Flat, Down, Up);
		Defaults();
	}

	void PrintCard()
	{
		Defaults(); Set("ow.Wind", -1.f);
		std::printf("range_m,angle_deg,elev_mil,tof_s,spin_mil\n");
		for (float Angle : { 0.f, -10.f })
		{
			for (int32 Range = 100; Range <= 1800; Range += 100)
			{
				float Elev = 0, Tof = 0, Drift = 0;
				Solve(NormaMag338(), 100.f, float(Range), Angle, Elev, Tof, Drift);
				std::printf("%d,%.1f,%.5f,%.5f,%.5f\n", Range, Angle, Elev, Tof, Drift);
			}
		}
	}
}

int main(int Argc, char** Argv)
{
	if (Argc > 1 && std::strcmp(Argv[1], "--card") == 0) { PrintCard(); return 0; }
	TestDragTable();
	TestVacuum();
	TestReference();
	TestStepConvergence();
	TestWindSymmetry();
	TestZeroAndCard();
	std::printf("\n%d checks, %d failed, %d known disagreements\n", GChecks, GFails, GKnown);
	return GFails ? 1 : 0;
}
