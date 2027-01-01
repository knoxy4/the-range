// g++ -std=c++17 -Wall -Wextra -o /tmp/course_test tests/course_test.cpp && /tmp/course_test
#include "../Source/TheRange/OverwatchCourse.h"
#include <cstring>

using namespace OverwatchCourse;
static int Fails = 0, Checks = 0;
#define CHECK(X) do { ++Checks; if (!(X)) { ++Fails; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #X); } } while (0)

static FShot Plate(int M) { FShot S; S.Kind = EShot::Plate; S.PlateRangeM = M; return S; }
static FShot Mover() { FShot S; S.Kind = EShot::Mover; return S; }
static FShot Miss() { return FShot(); }
/** Runs the brief out and returns the time the stage went live. */
static double GoLive(FCourse& C, double Now) { Now += BriefSeconds; C.Tick(Now); return Now; }

int main()
{
	// Free shooting is the default: an idle course ignores rounds.
	{ FCourse C; CHECK(C.Phase == EPhase::Idle); CHECK(C.Shot(1.0, Plate(1000)) == 0); CHECK(C.Phase == EPhase::Idle); CHECK(C.Score == 0); }

	// Rounds fired during a brief do not count and do not spend the stage's rounds.
	{ FCourse C; C.Start(0.0); CHECK(C.Phase == EPhase::Brief); CHECK(C.Shot(1.0, Plate(1000)) == 0); CHECK(C.RoundsLeft == 1); CHECK(C.Phase == EPhase::Brief); }

	// A clean run: every stage cleared with the minimum rounds.
	{
		FCourse C; C.Start(0.0);
		double T = GoLive(C, 0.0);
		CHECK(C.Phase == EPhase::Live && C.StageIndex == 0 && C.RoundsLeft == 1);
		CHECK(C.Shot(T + 10.0, Plate(1000)) == ColdBorePoints);
		CHECK(C.StagePoints[0] == ColdBorePoints + 50 * PointsPerSecondLeft);   // 50 s under par, no rounds left
		CHECK(C.Phase == EPhase::Brief && C.StageIndex == 1);
		T = GoLive(C, T + 10.0);
		for (int I = 0; I < NumPlates; ++I) { CHECK(C.Shot(T + 1.0 + I, Plate(PlateRanges[I])) == PlateRanges[I] / 10); }
		CHECK(C.StageIndex == 2 && C.StageHits[1] == 4);
		CHECK(C.StagePoints[1] == 100 + 120 + 150 + 180 + 146 * PointsPerSecondLeft + 2 * PointsPerRoundLeft);
		T = GoLive(C, T + 4.0);
		CHECK(C.Shot(T + 1.0, Mover()) == MoverPoints); CHECK(C.Shot(T + 2.0, Mover()) == MoverPoints);
		CHECK(C.StageIndex == 3);
		T = GoLive(C, T + 2.0);
		CHECK(C.Shot(T + 1.0, Plate(1800)) == 180); CHECK(C.Shot(T + 2.0, Plate(1800)) == 180); CHECK(C.Shot(T + 3.0, Plate(1500)) == 150);
		CHECK(C.Phase == EPhase::Done);
		CHECK(C.TotalHits == MaxHits);
		CHECK(strcmp(Grade(C.TotalHits), "DISTINGUISHED") == 0);
		CHECK(C.Score == C.StagePoints[0] + C.StagePoints[1] + C.StagePoints[2] + C.StagePoints[3]);
		CHECK(C.Shot(T + 9.0, Plate(1000)) == 0);   // done: back to free fire
		C.Toggle(T + 10.0); CHECK(C.Phase == EPhase::Idle);
	}

	// Cold bore missed: the stage ends on the round limit with nothing.
	{ FCourse C; C.Start(0.0); double T = GoLive(C, 0.0); CHECK(C.Shot(T + 1.0, Miss()) == 0); CHECK(C.StageIndex == 1 && C.StagePoints[0] == 0 && C.Score == 0); }
	// Cold bore on the wrong plate is a miss.
	{ FCourse C; C.Start(0.0); double T = GoLive(C, 0.0); CHECK(C.Shot(T + 1.0, Plate(1200)) == 0); CHECK(C.StageIndex == 1); }
	// A mover hit is not a plate.
	{ FCourse C; C.Start(0.0); double T = GoLive(C, 0.0); CHECK(C.Shot(T + 1.0, Mover()) == 0); }

	// Par runs out: the stage closes without a bonus and the next brief starts.
	{
		FCourse C; C.Start(0.0); double T = GoLive(C, 0.0);
		CHECK(!C.Tick(T + 59.0)); CHECK(C.Tick(T + 60.0));
		CHECK(C.Phase == EPhase::Brief && C.StageIndex == 1 && C.Score == 0);
		// A round that arrives after par is not scored into the closed stage.
		FCourse D; D.Start(0.0); T = GoLive(D, 0.0);
		CHECK(D.Shot(T + 61.0, Plate(1000)) == 0); CHECK(D.StageIndex == 1 && D.Score == 0 && D.RoundsLeft == Stage(1).Rounds);
	}

	// Near to far: a plate out of turn spends the round, scores nothing, and does not advance the order.
	{
		FCourse C; C.Start(0.0); double T = GoLive(C, 0.0); C.Shot(T, Miss()); T = GoLive(C, T);
		CHECK(C.StageIndex == 1 && C.Phase == EPhase::Live);
		CHECK(C.Shot(T + 1.0, Plate(1200)) == 0); CHECK(C.RoundsLeft == 5 && C.Hits == 0);
		CHECK(C.Shot(T + 2.0, Plate(1000)) == 100); CHECK(C.Shot(T + 3.0, Plate(1000)) == 0);
		CHECK(C.Shot(T + 4.0, Plate(1200)) == 120); CHECK(C.Shot(T + 5.0, Plate(1500)) == 150);
		CHECK(C.Phase == EPhase::Live && C.RoundsLeft == 1);
		CHECK(C.Shot(T + 6.0, Miss()) == 0);   // out of rounds, three of four: no clear bonus
		CHECK(C.StageIndex == 2 && C.StagePoints[1] == 370 && C.StageHits[1] == 3);
	}

	// Abort mid-course returns to free fire with a clean slate.
	{ FCourse C; C.Start(0.0); GoLive(C, 0.0); C.Toggle(20.0); CHECK(C.Phase == EPhase::Idle && C.Score == 0 && !C.IsRunning()); }

	// Grades and packing.
	CHECK(strcmp(Grade(0), "UNQUALIFIED") == 0); CHECK(strcmp(Grade(4), "MARKSMAN") == 0); CHECK(strcmp(Grade(6), "SHARPSHOOTER") == 0); CHECK(strcmp(Grade(9), "EXPERT") == 0);
	CHECK(PackedPoints(Pack(942, 4)) == 942 && PackedHits(Pack(942, 4)) == 4); CHECK(PackedPoints(Pack(0, 0)) == 0);

	// Status line.
	{
		char B[128];
		StatusLine(EPhase::Live, 1, 5, 2, 64.2, B, sizeof(B)); CHECK(strcmp(B, "STAGE 2  NEAR TO FAR   1:05   RDS 5   HITS 2/4") == 0);
		StatusLine(EPhase::Brief, 0, 1, 0, 2.5, B, sizeof(B)); CHECK(strcmp(B, "STAGE 1  COLD BORE   live in 3") == 0);
		StatusLine(EPhase::Idle, 0, 0, 0, 0.0, B, sizeof(B)); CHECK(B[0] == 0);
	}

	printf("%d checks, %d failed\n", Checks, Fails);
	return Fails ? 1 : 0;
}
