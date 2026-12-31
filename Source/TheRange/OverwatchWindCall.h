#pragma once

// The spotter's wind call and its grade. Plain C++ on purpose (no engine headers): tools/wind_call_test builds it with g++.
// Sign: mils on the rifle's windage dial, right positive (dial right, hit right), the same as the turret.

#include <cmath>
#include <cstdio>

namespace OverwatchWindCall
{
	enum class ETier { DeadOn, Good, Close, Off, WrongWay };

	struct FGrade
	{
		double CallMils = 0.0;
		double NeededMils = 0.0;
		double ErrorMils = 0.0;    // call minus needed: positive = held too far right
		ETier Tier = ETier::Off;
	};

	/** One click of the call, and its limit either way. */
	inline double Step() { return 0.1; }
	inline double Limit() { return 10.0; }

	/** Move the call by clicks, snapped to the tenth and clamped. */
	inline double Nudge(double Mils, int Clicks)
	{
		double V = std::round((Mils + Clicks * Step()) * 10.0) / 10.0;
		if (V > Limit()) { V = Limit(); }
		if (V < -Limit()) { V = -Limit(); }
		return V == 0.0 ? 0.0 : V;   // no negative zero on the glass
	}

	/**
	 * The windage the flown round says was needed: how far the impact sits off the bore's vertical plane (wind plus spin
	 * drift), as mils at the impact's distance, turned round. Origin, impact in any one length unit; Dir is the bore, XY only.
	 * Unreal axes: +Y is right of +X. Returns 0 when the round went nowhere.
	 */
	inline double NeededHoldMils(double Ox, double Oy, double DirX, double DirY, double Ix, double Iy)
	{
		const double Len = std::sqrt(DirX * DirX + DirY * DirY);
		if (Len < 1e-9) { return 0.0; }
		const double Fx = DirX / Len, Fy = DirY / Len;
		const double Rx = Ix - Ox, Ry = Iy - Oy;
		const double Along = Rx * Fx + Ry * Fy;
		if (Along < 1e-6) { return 0.0; }
		const double Right = -Rx * Fy + Ry * Fx;
		return -1000.0 * Right / Along;
	}

	inline FGrade Grade(double CallMils, double NeededMils)
	{
		FGrade G;
		G.CallMils = CallMils; G.NeededMils = NeededMils; G.ErrorMils = CallMils - NeededMils;
		const double E = std::fabs(G.ErrorMils);
		// Wrong way: the call and the need point opposite ways and both are more than a click or two of noise.
		const bool bOpposed = CallMils * NeededMils < 0.0 && std::fabs(CallMils) >= 0.3 && std::fabs(NeededMils) >= 0.3;
		if (E <= 0.15) { G.Tier = ETier::DeadOn; }
		else if (E <= 0.35) { G.Tier = ETier::Good; }
		else if (bOpposed) { G.Tier = ETier::WrongWay; }
		else if (E <= 0.75) { G.Tier = ETier::Close; }
		else { G.Tier = ETier::Off; }
		return G;
	}

	inline const char* TierName(ETier T)
	{
		switch (T)
		{
		case ETier::DeadOn: return "DEAD ON";
		case ETier::Good: return "GOOD";
		case ETier::Close: return "CLOSE";
		case ETier::WrongWay: return "WRONG WAY";
		default: return "OFF";
		}
	}

	/** "L 1.2", "R 0.4", "0.0": a hold the way it is spoken. */
	inline void HoldText(double Mils, char* Out, int Size)
	{
		const double R = std::round(Mils * 10.0) / 10.0;
		if (R == 0.0) { std::snprintf(Out, Size, "0.0"); }
		else { std::snprintf(Out, Size, "%s %.1f", R < 0.0 ? "L" : "R", std::fabs(R)); }
	}

	/** The line both seats read after the round lands. */
	inline void GradeText(const FGrade& G, char* Out, int Size)
	{
		char C[16], N[16];
		HoldText(G.CallMils, C, sizeof(C));
		HoldText(G.NeededMils, N, sizeof(N));
		std::snprintf(Out, Size, "WIND CALL %s   NEEDED %s   %s (%.1f off)", C, N, TierName(G.Tier), std::fabs(G.ErrorMils));
	}
}
