// g++ -std=c++17 -Wall -Wextra -Wshadow -Werror -I Source/TheRange tools/shot_logbook/shotlog_test.cpp -o /tmp/shotlog_test && /tmp/shotlog_test
#include "ShotLogCore.h"
#include <cstdio>

static int Fails = 0;
#define EXPECT(Cond) do { if (!(Cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #Cond); ++Fails; } } while (0)
static bool Near(double A, double B, double Tol = 1e-6) { return std::fabs(A - B) <= Tol; }

static ShotLog::FShot Shot(int Index, double RangeM, bool bHit, int Target, double Up, double Right)
{
	ShotLog::FShot S;
	S.Index = Index; S.RangeM = RangeM; S.bHit = bHit; S.bHasTarget = Target >= 0; S.TargetId = Target; S.OffUp = Up; S.OffRight = Right;
	return S;
}

int main()
{
	using namespace ShotLog;
	// angles: 1 m right at 1000 m is 1 mil right; 1 m up is 1 mil up
	{
		const FAngles T = AnglesOf(1000.0, 0.0, 0.0);
		double Up = 0.0, Right = 0.0;
		OffsetMils(AnglesOf(1000.0, 1.0, 0.0), T, Up, Right);
		EXPECT(Near(Right, 1.0, 1e-3) && Near(Up, 0.0, 1e-9));
		OffsetMils(AnglesOf(1000.0, 0.0, -2.0), T, Up, Right);
		EXPECT(Near(Up, -2.0, 1e-3) && Near(Right, 0.0, 1e-9));
	}
	// downhill shot: cross-range mils are measured on the slant, not the yaw circle
	{
		const FAngles T = AnglesOf(1000.0, 0.0, -1000.0);
		double Up = 0.0, Right = 0.0;
		OffsetMils(AnglesOf(1000.0, 1.0, -1000.0), T, Up, Right);
		EXPECT(Near(Right, 1000.0 / std::sqrt(2.0e6), 1e-3));
	}
	// yaw wrap across +-180 degrees
	{
		double Up = 0.0, Right = 0.0;
		OffsetMils(AnglesOf(-1000.0, -1.0, 0.0), AnglesOf(-1000.0, 1.0, 0.0), Up, Right);
		EXPECT(Near(Right, 2.0, 1e-3));
	}
	// the reticle line is the bore line less the dial: a dead-on hold reads zero
	{
		const FAngles T = AnglesOf(1000.0, 0.0, 0.0);
		FAngles Bore = T; Bore.PitchRad += 0.0105; Bore.YawRad += 0.0007;
		double Up = 0.0, Right = 0.0;
		OffsetMils(ReticleLine(Bore, 10.5, 0.7), T, Up, Right);
		EXPECT(Near(Up, 0.0, 1e-9) && Near(Right, 0.0, 1e-9));
		OffsetMils(ReticleLine(Bore, 10.0, 0.0), T, Up, Right);   // half a mil held over, 0.7 held right
		EXPECT(Near(Up, 0.5, 1e-6) && Near(Right, 0.7, 1e-6));
	}
	// summary: bands, first-round hits, bias, group
	{
		std::vector<FShot> V;
		V.push_back(Shot(1, 450.0, false, 3, -1.0, 0.0));    // engagement A: miss
		V.push_back(Shot(2, 450.0, true, 3, 0.0, 0.0));      //               then hit
		V.push_back(Shot(3, 1000.0, true, 7, 0.2, 0.4));     // engagement B: first-round hit
		V.push_back(Shot(4, 1790.0, false, -1, 0.0, 0.0));   // dirt, nothing near
		V.push_back(Shot(5, 2500.0, true, 7, 0.4, 0.0));     // engagement C (the dirt shot broke the run), beyond the last band
		const FSummary S = Summarize(V);
		EXPECT(S.Shots == 5 && S.Hits == 3);
		EXPECT(S.Engagements == 3 && S.FirstRoundHits == 2);
		EXPECT(S.Bands.size() == 6);
		EXPECT(S.Bands[1].Shots == 2 && S.Bands[1].Hits == 1);
		EXPECT(S.Bands[3].Shots == 1 && S.Bands[3].Hits == 1);
		EXPECT(S.Bands[5].Shots == 2 && S.Bands[5].Hits == 1 && S.Bands[5].Measured == 1);
		EXPECT(S.Measured == 4);
		EXPECT(Near(S.BiasUp, -0.1) && Near(S.BiasRight, 0.1));
		EXPECT(Near(S.Bands[1].BiasUp, -0.5));
		EXPECT(Near(S.ExtremeSpread, 1.4));                   // (-1.0, 0) to (0.4, 0)
		EXPECT(S.MeanRadius > 0.0 && S.MeanRadius < S.ExtremeSpread);
		const std::vector<std::string> R = Report(V, S);
		EXPECT(R.size() > 10);
		for (const std::string& Line : R) { std::printf("%s\n", Line.c_str()); }
	}
	// empty session and same-target runs
	{
		std::vector<FShot> V;
		const FSummary S = Summarize(V);
		EXPECT(S.Shots == 0 && S.Engagements == 0 && Near(Rate(0, 0), 0.0));
		EXPECT(Report(V, S).size() == 2);
		V.push_back(Shot(1, 100.0, true, 1, 0.0, 0.0));
		V.push_back(Shot(2, 100.0, true, 1, 0.0, 0.0));
		const FSummary T = Summarize(V);
		EXPECT(T.Engagements == 1 && T.FirstRoundHits == 1 && Near(T.ExtremeSpread, 0.0));
	}
	// CSV: column count matches the header, text with commas and quotes is quoted
	{
		FShot S = Shot(1, 1234.5, true, 2, 0.25, -0.5);
		S.Label = "LUNG, \"R\" 5TH RIB"; S.DialElev = 10.4; S.DialWind = -0.3; S.LasedM = 1250.0; S.TofS = 1.987; S.ImpactMs = 431.0; S.WindMs = 3.2; S.WindDirDeg = 90.0;
		const std::string Row = CsvRow(S);
		EXPECT(Row.find("\"LUNG, \"\"R\"\" 5TH RIB\"") != std::string::npos);
		auto Commas = [](const std::string& Str) { int N = 0; bool bQ = false; for (char C : Str) { if (C == '"') { bQ = !bQ; } else if (C == ',' && !bQ) { ++N; } } return N; };
		EXPECT(Commas(Row) == Commas(CsvHeader()));
		EXPECT(Commas(CsvRow(Shot(2, 300.0, false, -1, 0.0, 0.0))) == Commas(CsvHeader()));
		EXPECT(Row.rfind("1,0.00,10.4,-0.3,", 0) == 0);
		std::printf("%s\n%s\n", CsvHeader().c_str(), Row.c_str());
	}
	std::printf(Fails == 0 ? "shotlog: all tests passed\n" : "shotlog: %d FAILED\n", Fails);
	return Fails == 0 ? 0 : 1;
}
