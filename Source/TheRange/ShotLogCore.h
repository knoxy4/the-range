#pragma once

// The shot logbook's arithmetic: plain C++ (std only, header-only) so g++ tests it without the engine
// (tools/shot_logbook/shotlog_test.cpp). The Unreal side that feeds and draws it is OverwatchShotLog.cpp.
// After-action only: nothing here is shown while a shot is live, the correction stays the spotter's job.

#include <cmath>
#include <cstddef>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace ShotLog
{
	/** One flown round as the book keeps it. Angles in mils (milliradians), + = up / right. */
	struct FShot
	{
		int Index = 0;              // 1-based, in firing order
		double TimeS = 0.0;         // game seconds at launch
		double DialElev = 0.0;      // turret, mils above the zero
		double DialWind = 0.0;      // turret, mils right
		bool bHasTarget = false;    // there was a target near enough to measure against
		int TargetId = -1;          // stable per target for the session, -1 = none
		double HoldUp = 0.0;        // reticle off the target's centre at the shot
		double HoldRight = 0.0;
		double LasedM = 0.0;        // last rangefinder reading, 0 = none
		double RangeM = 0.0;        // horizontal range to impact
		double WindMs = 0.0;        // session wind at launch, gust applied
		double WindDirDeg = 0.0;    // direction the air moves, world yaw
		double TofS = 0.0;
		double ImpactMs = 0.0;
		bool bHit = false;
		double OffUp = 0.0;         // impact off the target's centre as seen from the rifle
		double OffRight = 0.0;
		std::string Label;
	};

	struct FAngles { double YawRad = 0.0; double PitchRad = 0.0; };

	/** Direction (any length, X forward, Y right, Z up) to yaw/pitch. */
	inline FAngles AnglesOf(double Dx, double Dy, double Dz)
	{
		FAngles A;
		A.YawRad = std::atan2(Dy, Dx);
		A.PitchRad = std::atan2(Dz, std::sqrt(Dx * Dx + Dy * Dy));
		return A;
	}

	inline double WrapRad(double R)
	{
		const double Pi = 3.14159265358979323846;
		while (R > Pi) { R -= 2.0 * Pi; }
		while (R < -Pi) { R += 2.0 * Pi; }
		return R;
	}

	/** How far Line points off Target, in mils: OutUp / OutRight, as the shooter sees it. */
	inline void OffsetMils(const FAngles& Line, const FAngles& Target, double& OutUp, double& OutRight)
	{
		OutUp = (Line.PitchRad - Target.PitchRad) * 1000.0;
		OutRight = WrapRad(Line.YawRad - Target.YawRad) * std::cos(Target.PitchRad) * 1000.0;
	}

	/** The reticle's line: the bore's launch line with the dial (zero + elevation, windage) taken back off. */
	inline FAngles ReticleLine(const FAngles& Bore, double ZeroPlusElevMils, double WindMils)
	{
		FAngles A;
		A.PitchRad = Bore.PitchRad - ZeroPlusElevMils * 0.001;
		A.YawRad = Bore.YawRad - WindMils * 0.001;
		return A;
	}

	struct FBand
	{
		double FromM = 0.0, ToM = 0.0;   // ToM <= 0: open-ended
		int Shots = 0, Hits = 0;
		int Measured = 0;                // shots with a target to measure against
		double BiasUp = 0.0, BiasRight = 0.0;
	};

	struct FSummary
	{
		int Shots = 0, Hits = 0;
		int Engagements = 0;        // runs of consecutive shots at one target
		int FirstRoundHits = 0;     // engagements whose first round hit
		int Measured = 0;
		double BiasUp = 0.0, BiasRight = 0.0;     // mean impact off centre, mils
		double MeanRadius = 0.0;                  // mean distance from the group's own centre, mils
		double ExtremeSpread = 0.0;               // widest pair in the group, mils
		std::vector<FBand> Bands;
	};

	inline double Rate(int Hits, int Shots) { return Shots > 0 ? 100.0 * double(Hits) / double(Shots) : 0.0; }

	/** Session figures. Bands are BandM wide from 0, the last one open-ended from BandM * (NumBands - 1). */
	inline FSummary Summarize(const std::vector<FShot>& Shots, double BandM = 300.0, int NumBands = 6)
	{
		FSummary S;
		if (BandM <= 0.0) { BandM = 300.0; }
		if (NumBands < 1) { NumBands = 1; }
		S.Bands.resize(std::size_t(NumBands));
		for (int B = 0; B < NumBands; ++B)
		{
			S.Bands[std::size_t(B)].FromM = BandM * B;
			S.Bands[std::size_t(B)].ToM = B == NumBands - 1 ? 0.0 : BandM * (B + 1);
		}
		int PrevTarget = -1;
		for (const FShot& Sh : Shots)
		{
			S.Shots++;
			if (Sh.bHit) { S.Hits++; }
			int B = int(std::floor((Sh.RangeM < 0.0 ? 0.0 : Sh.RangeM) / BandM));
			if (B >= NumBands) { B = NumBands - 1; }
			FBand& Band = S.Bands[std::size_t(B)];
			Band.Shots++;
			if (Sh.bHit) { Band.Hits++; }
			if (Sh.bHasTarget)
			{
				S.Measured++; S.BiasUp += Sh.OffUp; S.BiasRight += Sh.OffRight;
				Band.Measured++; Band.BiasUp += Sh.OffUp; Band.BiasRight += Sh.OffRight;
				if (Sh.TargetId != PrevTarget)
				{
					S.Engagements++;
					if (Sh.bHit) { S.FirstRoundHits++; }
				}
				PrevTarget = Sh.TargetId;
			}
			else { PrevTarget = -1; }
		}
		if (S.Measured > 0) { S.BiasUp /= S.Measured; S.BiasRight /= S.Measured; }
		for (FBand& Band : S.Bands) { if (Band.Measured > 0) { Band.BiasUp /= Band.Measured; Band.BiasRight /= Band.Measured; } }
		for (std::size_t I = 0; I < Shots.size(); ++I)
		{
			if (!Shots[I].bHasTarget) { continue; }
			const double Du = Shots[I].OffUp - S.BiasUp, Dr = Shots[I].OffRight - S.BiasRight;
			S.MeanRadius += std::sqrt(Du * Du + Dr * Dr);
			for (std::size_t J = I + 1; J < Shots.size(); ++J)
			{
				if (!Shots[J].bHasTarget) { continue; }
				const double Eu = Shots[I].OffUp - Shots[J].OffUp, Er = Shots[I].OffRight - Shots[J].OffRight;
				const double D = std::sqrt(Eu * Eu + Er * Er);
				if (D > S.ExtremeSpread) { S.ExtremeSpread = D; }
			}
		}
		if (S.Measured > 0) { S.MeanRadius /= S.Measured; }
		return S;
	}

	inline std::string Num(double V, int Decimals)
	{
		std::ostringstream O;
		O << std::fixed << std::setprecision(Decimals) << V;
		return O.str();
	}

	inline std::string Signed(double V, int Decimals)
	{
		return (V >= 0.0 ? "+" : "") + Num(V, Decimals);
	}

	/** A CSV field: quoted when it carries a comma, a quote or a line break. */
	inline std::string CsvField(const std::string& In)
	{
		if (In.find_first_of(",\"\r\n") == std::string::npos) { return In; }
		std::string Out = "\"";
		for (char C : In) { if (C == '"') { Out += "\"\""; } else { Out += C; } }
		return Out + "\"";
	}

	inline std::string CsvHeader()
	{
		return "shot,time_s,dial_elev_mil,dial_wind_mil,hold_up_mil,hold_right_mil,lased_m,range_m,wind_ms,wind_dir_deg,tof_s,impact_ms,result,target_id,off_up_mil,off_right_mil,label";
	}

	inline std::string CsvRow(const FShot& S)
	{
		std::ostringstream O;
		O << S.Index << ',' << Num(S.TimeS, 2) << ',' << Num(S.DialElev, 1) << ',' << Num(S.DialWind, 1) << ',';
		if (S.bHasTarget) { O << Num(S.HoldUp, 2) << ',' << Num(S.HoldRight, 2); } else { O << ','; }
		O << ',' << (S.LasedM > 0.0 ? Num(S.LasedM, 0) : std::string()) << ',' << Num(S.RangeM, 1) << ',' << Num(S.WindMs, 2) << ',' << Num(S.WindDirDeg, 0)
			<< ',' << Num(S.TofS, 3) << ',' << Num(S.ImpactMs, 0) << ',' << (S.bHit ? "hit" : "miss") << ',';
		if (S.bHasTarget) { O << S.TargetId << ',' << Num(S.OffUp, 2) << ',' << Num(S.OffRight, 2); } else { O << ",,"; }
		O << ',' << CsvField(S.Label);
		return O.str();
	}

	inline std::string Csv(const std::vector<FShot>& Shots)
	{
		std::string Out = CsvHeader() + "\n";
		for (const FShot& S : Shots) { Out += CsvRow(S) + "\n"; }
		return Out;
	}

	/** The after-action page, one string per line. */
	inline std::vector<std::string> Report(const std::vector<FShot>& Shots, const FSummary& S)
	{
		std::vector<std::string> L;
		L.push_back("AFTER ACTION");
		if (S.Shots == 0) { L.push_back("No rounds fired yet. Every round sent goes in the book."); return L; }
		{
			std::ostringstream O;
			O << "Rounds " << S.Shots << "   hits " << S.Hits << "   " << Num(Rate(S.Hits, S.Shots), 0) << "%";
			L.push_back(O.str());
		}
		{
			std::ostringstream O;
			O << "First-round hits " << S.FirstRoundHits << " of " << S.Engagements << " engagements";
			if (S.Engagements > 0) { O << "   " << Num(Rate(S.FirstRoundHits, S.Engagements), 0) << "%"; }
			L.push_back(O.str());
		}
		L.push_back("");
		L.push_back("RANGE BAND       RDS  HITS   RATE   BIAS UP / RIGHT (mil)");
		for (const FBand& B : S.Bands)
		{
			if (B.Shots == 0) { continue; }
			std::ostringstream O;
			std::string Name = Num(B.FromM, 0) + (B.ToM > 0.0 ? "-" + Num(B.ToM, 0) + " m" : "+ m");
			O << std::left << std::setw(16) << Name << std::right << std::setw(4) << B.Shots << std::setw(6) << B.Hits << std::setw(6) << Num(Rate(B.Hits, B.Shots), 0) << "%";
			if (B.Measured > 0) { O << "   " << Signed(B.BiasUp, 2) << " / " << Signed(B.BiasRight, 2); }
			L.push_back(O.str());
		}
		L.push_back("");
		if (S.Measured > 0)
		{
			L.push_back("Bias (mean impact off centre, " + std::to_string(S.Measured) + " measured): up " + Signed(S.BiasUp, 2) + "  right " + Signed(S.BiasRight, 2) + " mil");
			if (S.Measured > 1) { L.push_back("Group: extreme spread " + Num(S.ExtremeSpread, 2) + " mil, mean radius " + Num(S.MeanRadius, 2) + " mil"); }
		}
		else { L.push_back("No round landed near enough to a target to measure."); }
		L.push_back("");
		L.push_back("  #   DIAL E/W     HOLD U/R     LASE  RANGE  WIND   TOF   V-IMP  RESULT  OFF U/R");
		const std::size_t First = Shots.size() > 12 ? Shots.size() - 12 : 0;
		for (std::size_t I = First; I < Shots.size(); ++I)
		{
			const FShot& Sh = Shots[I];
			std::ostringstream O;
			O << std::setw(3) << Sh.Index << "  " << std::setw(5) << Signed(Sh.DialElev, 1) << "/" << std::left << std::setw(5) << Signed(Sh.DialWind, 1) << std::right << "  ";
			if (Sh.bHasTarget) { O << std::setw(5) << Signed(Sh.HoldUp, 1) << "/" << std::left << std::setw(5) << Signed(Sh.HoldRight, 1) << std::right; } else { O << "     -     "; }
			O << "  " << std::setw(5) << (Sh.LasedM > 0.0 ? Num(Sh.LasedM, 0) : std::string("-")) << "  " << std::setw(5) << Num(Sh.RangeM, 0) << "  " << std::setw(4) << Num(Sh.WindMs, 1)
				<< "  " << std::setw(4) << Num(Sh.TofS, 2) << "  " << std::setw(5) << Num(Sh.ImpactMs, 0) << "  " << (Sh.bHit ? "HIT   " : "MISS  ");
			if (Sh.bHasTarget) { O << "  " << Signed(Sh.OffUp, 1) << "/" << Signed(Sh.OffRight, 1); }
			L.push_back(O.str());
		}
		return L;
	}
}
