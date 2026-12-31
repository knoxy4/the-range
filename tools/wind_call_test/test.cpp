// g++ -std=c++17 -I Source/TheRange tools/wind_call_test/test.cpp -o /tmp/wind_call_test && /tmp/wind_call_test
#include "OverwatchWindCall.h"
#include <cstring>
#include <cstdlib>

using namespace OverwatchWindCall;
static int Fails = 0, Checks = 0;
#define CHECK(X) do { ++Checks; if (!(X)) { ++Fails; std::printf("FAIL line %d: %s\n", __LINE__, #X); } } while (0)
static bool Near(double A, double B, double Tol = 1e-6) { return std::fabs(A - B) <= Tol; }

int main()
{
	// needed hold: round lands 1 m right at 1000 m down +X -> hold 1 mil left
	CHECK(Near(NeededHoldMils(0, 0, 1, 0, 100000, 100), -1.0));
	CHECK(Near(NeededHoldMils(0, 0, 1, 0, 100000, -250), 2.5));
	// bore down +Y: right is -X
	CHECK(Near(NeededHoldMils(0, 0, 0, 1, -100, 100000), -1.0));
	// offset origin, unnormalised dir, diagonal
	CHECK(Near(NeededHoldMils(500, -300, 3, 3, 500 + 70710.678 - 70.710678, -300 + 70710.678 + 70.710678), -1.0, 1e-3));
	// degenerate
	CHECK(NeededHoldMils(0, 0, 0, 0, 5, 5) == 0.0);
	CHECK(NeededHoldMils(0, 0, 1, 0, -5, 5) == 0.0);

	// tiers
	CHECK(Grade(1.0, 1.1).Tier == ETier::DeadOn);
	CHECK(Grade(1.0, 1.3).Tier == ETier::Good);
	CHECK(Grade(1.0, 1.6).Tier == ETier::Close);
	CHECK(Grade(1.0, 2.0).Tier == ETier::Off);
	CHECK(Grade(-0.8, 0.9).Tier == ETier::WrongWay);
	CHECK(Grade(-0.1, 0.1).Tier == ETier::Good);        // both noise: not "wrong way"
	CHECK(Grade(0.0, 0.0).Tier == ETier::DeadOn);
	CHECK(Near(Grade(1.5, -0.5).ErrorMils, 2.0));
	// symmetric left/right
	for (double N = -3.0; N <= 3.0; N += 0.37) { for (double C = -3.0; C <= 3.0; C += 0.41) { CHECK(Grade(C, N).Tier == Grade(-C, -N).Tier); } }
	// a better call never grades worse (same side)
	CHECK(int(Grade(1.0, 1.2).Tier) <= int(Grade(1.0, 1.5).Tier));

	// nudge
	CHECK(Near(Nudge(0.0, 1), 0.1));
	CHECK(Near(Nudge(0.1, -1), 0.0));
	CHECK(!std::signbit(Nudge(0.1, -1)));
	CHECK(Near(Nudge(9.95, 10), 10.0));
	CHECK(Near(Nudge(-9.9, -10), -10.0));
	double V = 0.0; for (int I = 0; I < 37; ++I) { V = Nudge(V, -1); } CHECK(Near(V, -3.7));

	// text
	char B[128];
	HoldText(-1.24, B, sizeof(B)); CHECK(!std::strcmp(B, "L 1.2"));
	HoldText(0.4, B, sizeof(B)); CHECK(!std::strcmp(B, "R 0.4"));
	HoldText(-0.04, B, sizeof(B)); CHECK(!std::strcmp(B, "0.0"));
	GradeText(Grade(-1.2, -0.9), B, sizeof(B)); CHECK(!std::strcmp(B, "WIND CALL L 1.2   NEEDED L 0.9   GOOD (0.3 off)"));

	std::printf("%d checks, %d failed\n", Checks, Fails);
	return Fails ? 1 : 0;
}
