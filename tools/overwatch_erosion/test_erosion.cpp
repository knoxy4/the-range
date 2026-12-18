// g++ -O2 -std=c++17 -I Source/TheRange tools/overwatch_erosion/test_erosion.cpp -o /tmp/test_erosion && /tmp/test_erosion
// Checks OverwatchErosion (slopes measured off the 2-cell border the passes leave alone) on a synthetic stepped escarpment like the valley walls: deterministic, finite, slopes come down,
// the material is conserved within a few percent, and the floor well in front of the wall stays (nearly) where it was.
#include "OverwatchErosion.h"
#include <cstdio>
#include <cmath>

static double MaxSlopeDeg(const std::vector<float>& H, int Nx, int Ny, double Cell)
{
	double M = 0.0;
	for (int Y = 2; Y < Ny - 2; ++Y) for (int X = 2; X + 1 < Nx - 2; ++X) M = std::max(M, std::fabs(double(H[Y * Nx + X + 1]) - H[Y * Nx + X]) / Cell);
	for (int Y = 2; Y + 1 < Ny - 2; ++Y) for (int X = 2; X < Nx - 2; ++X) M = std::max(M, std::fabs(double(H[(Y + 1) * Nx + X]) - H[Y * Nx + X]) / Cell);
	return std::atan(M) * 180.0 / 3.14159265358979;
}

int main()
{
	const int Nx = 160, Ny = 120;
	OverwatchErosion::FParams P;
	std::vector<float> H(Nx * Ny);
	for (int Y = 0; Y < Ny; ++Y)
		for (int X = 0; X < Nx; ++X)
		{
			// floor for Y < 50, then two cliff bands of 60 m and 40 m over ~2 cells each, with some along-wall wobble
			const double W = 3.0 * std::sin(X * 0.21) + 2.0 * std::sin(X * 0.57 + 1.3);
			const double D = Y - 50 - W;
			double Z = 0.0;
			if (D > 0) Z += 6000.0 * std::min(D / 2.0, 1.0);
			if (D > 25) Z += 4000.0 * std::min((D - 25) / 2.0, 1.0);
			Z += 150.0 * std::sin(X * 0.9) * std::cos(Y * 0.7);
			H[Y * Nx + X] = float(Z);
		}
	const double Before = MaxSlopeDeg(H, Nx, Ny, P.CellCm);
	double SumIn = 0; for (float V : H) SumIn += V;
	auto A = OverwatchErosion::Erode(H, Nx, Ny, P);
	auto B = OverwatchErosion::Erode(H, Nx, Ny, P);
	int Fail = 0;
	bool Same = A == B;
	bool Finite = true; for (float V : A) if (!std::isfinite(V)) Finite = false;
	double SumOut = 0; for (float V : A) SumOut += V;
	const double After = MaxSlopeDeg(A, Nx, Ny, P.CellCm);
	double FloorMove = 0; for (int Y = 2; Y < 20; ++Y) for (int X = 2; X < Nx - 2; ++X) FloorMove = std::max(FloorMove, std::fabs(double(A[Y * Nx + X]) - H[Y * Nx + X]));
	double MaxCut = 0; for (size_t I = 0; I < A.size(); ++I) MaxCut = std::max(MaxCut, double(H[I]) - A[I]);
	const double MassErr = std::fabs(SumOut - SumIn) / std::max(SumIn, 1.0);
	std::printf("deterministic %s, finite %s\n", Same ? "yes" : "NO", Finite ? "yes" : "NO");
	std::printf("max slope %.1f -> %.1f deg (talus %.0f)\n", Before, After, P.TalusDeg);
	std::printf("mass change %.2f%%, floor (>=30 cells out; the fan nearer the wall is meant) moved at most %.0f cm, deepest cut %.0f cm\n", MassErr * 100, FloorMove, MaxCut);
	if (!Same) ++Fail;
	if (!Finite) ++Fail;
	if (!(After < Before - 10.0)) { std::printf("FAIL: slopes did not come down\n"); ++Fail; }
	if (MassErr > 0.05) { std::printf("FAIL: mass not conserved\n"); ++Fail; }
	if (FloorMove > 300.0) { std::printf("FAIL: the floor moved\n"); ++Fail; }
	std::printf(Fail ? "FAILED (%d)\n" : "OK\n", Fail);
	return Fail;
}
