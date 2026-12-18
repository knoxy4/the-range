#pragma once

// Plain C++ (no engine types) so it builds and tests with g++ on its own: tools/overwatch_erosion/test_erosion.cpp.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

/**
 * Deterministic terrain erosion for the valley walls, run once on every machine from the same heights so host and client
 * carve the same gullies. Two passes over a regular grid of heights (cm):
 *  - thermal: anything steeper than the talus angle slumps toward its lower neighbours, so a wall that the 3-4 m mesh would
 *    draw as a stretched vertical sheet settles into a steep face with a scree apron at its foot;
 *  - hydraulic: rain droplets run downhill, pick up grit where they speed up and drop it where they slow, cutting gullies
 *    down the faces and fanning the grit out at the bottom.
 * The caller masks the result (OverwatchGame.cpp: walls only - the floor, the lane, the plates and the compounds stay as
 * authored) and samples it bilinearly under the full-resolution mesh.
 */
namespace OverwatchErosion
{
	struct FParams
	{
		double CellCm = 800.0;
		double TalusDeg = 55.0;       // thermal: steeper than this slumps
		double ThermalRate = 0.25;    // fraction of the excess moved per pass
		int Thermal = 30;             // thermal passes
		double DropsPerCell = 0.5;    // hydraulic droplets, per grid cell
		int DropSteps = 80;           // max steps per droplet
		double Inertia = 0.08;
		double Capacity = 4.0;
		double MinSlope = 0.01;
		double Erode = 0.35;
		double Deposit = 0.25;
		double Evaporate = 0.02;
		double Gravity = 9.81;
		int Radius = 2;               // erosion brush, cells
		double MaxCut = 0.04;         // most one droplet step may cut, cells of height (a cliff is ~7 cells per step: unclamped it digs a shaft)
		uint32_t Seed = 1337;
	};

	/** Bilinear height at grid coordinates (cells, may be fractional), clamped to the grid. */
	inline double Sample(const std::vector<float>& H, int Nx, int Ny, double Gx, double Gy)
	{
		Gx = std::min(std::max(Gx, 0.0), double(Nx - 1));
		Gy = std::min(std::max(Gy, 0.0), double(Ny - 1));
		const int X0 = std::min(int(Gx), Nx - 2 < 0 ? 0 : Nx - 2), Y0 = std::min(int(Gy), Ny - 2 < 0 ? 0 : Ny - 2);
		const int X1 = std::min(X0 + 1, Nx - 1), Y1 = std::min(Y0 + 1, Ny - 1);
		const double U = Gx - X0, V = Gy - Y0;
		const double A = H[size_t(Y0) * Nx + X0], B = H[size_t(Y0) * Nx + X1], C = H[size_t(Y1) * Nx + X0], D = H[size_t(Y1) * Nx + X1];
		return (A * (1 - U) + B * U) * (1 - V) + (C * (1 - U) + D * U) * V;
	}

	/** Thermal slumping, Jacobi style (reads the last pass, writes the next) so the order of the cells cannot matter. */
	inline void Thermal(std::vector<float>& H, int Nx, int Ny, const FParams& P)
	{
		static const int Dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
		static const int Dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		const double Tan = std::tan(P.TalusDeg * 3.14159265358979323846 / 180.0);
		std::vector<float> Delta(H.size());
		for (int Pass = 0; Pass < P.Thermal; ++Pass)
		{
			std::fill(Delta.begin(), Delta.end(), 0.f);
			for (int Y = 1; Y < Ny - 1; ++Y)
			{
				for (int X = 1; X < Nx - 1; ++X)
				{
					const size_t I = size_t(Y) * Nx + X;
					double Excess[8], Total = 0.0, MaxEx = 0.0;
					for (int K = 0; K < 8; ++K)
					{
						const double Dist = (K < 4 ? 1.0 : 1.41421356237) * P.CellCm;
						const double Drop = double(H[I]) - double(H[size_t(Y + Dy[K]) * Nx + X + Dx[K]]);
						const double Ex = Drop - Tan * Dist;
						Excess[K] = Ex > 0.0 ? Ex : 0.0;
						Total += Excess[K];
						MaxEx = std::max(MaxEx, Excess[K]);
					}
					if (Total <= 0.0) { continue; }
					const double Move = P.ThermalRate * MaxEx * 0.5;
					Delta[I] -= float(Move);
					for (int K = 0; K < 8; ++K) { if (Excess[K] > 0.0) { Delta[size_t(Y + Dy[K]) * Nx + X + Dx[K]] += float(Move * Excess[K] / Total); } }
				}
			}
			for (size_t I = 0; I < H.size(); ++I) { H[I] += Delta[I]; }
		}
	}

	/** Droplet hydraulic erosion. The droplets come from a fixed LCG, so the same heights and seed carve the same result. */
	inline void Hydraulic(std::vector<float>& H, int Nx, int Ny, const FParams& P)
	{
		if (Nx < 4 || Ny < 4) { return; }
		uint32_t Rng = P.Seed * 2654435761u + 1u;
		auto Next = [&Rng]() { Rng = Rng * 1664525u + 1013904223u; return double(Rng >> 8) / double(1u << 24); };
		// Height units are cm; the droplet maths is in cells. Scale heights to cells for the slope terms.
		const double Inv = 1.0 / P.CellCm;
		auto Grad = [&](double Gx, double Gy, double& OutH, double& OutGx, double& OutGy)
		{
			const int X0 = int(Gx), Y0 = int(Gy);
			const double U = Gx - X0, V = Gy - Y0;
			const double A = H[size_t(Y0) * Nx + X0] * Inv, B = H[size_t(Y0) * Nx + X0 + 1] * Inv;
			const double C = H[size_t(Y0 + 1) * Nx + X0] * Inv, D = H[size_t(Y0 + 1) * Nx + X0 + 1] * Inv;
			OutGx = (B - A) * (1 - V) + (D - C) * V;
			OutGy = (C - A) * (1 - U) + (D - B) * U;
			OutH = (A * (1 - U) + B * U) * (1 - V) + (C * (1 - U) + D * U) * V;
		};
		// The brush: cells within Radius, weighted toward the centre.
		std::vector<int> Bx, By; std::vector<double> Bw; double BwSum = 0.0;
		for (int Y = -P.Radius; Y <= P.Radius; ++Y)
		{
			for (int X = -P.Radius; X <= P.Radius; ++X)
			{
				const double R = std::sqrt(double(X * X + Y * Y));
				if (R > P.Radius) { continue; }
				Bx.push_back(X); By.push_back(Y); Bw.push_back(1.0 - R / (P.Radius + 1.0)); BwSum += Bw.back();
			}
		}
		for (double& W : Bw) { W /= BwSum; }

		const int Drops = int(P.DropsPerCell * double(Nx) * double(Ny));
		for (int Drop = 0; Drop < Drops; ++Drop)
		{
			double Px = 1.0 + Next() * (Nx - 3), Py = 1.0 + Next() * (Ny - 3);
			double Vx = 0.0, Vy = 0.0, Speed = 1.0, Water = 1.0, Sed = 0.0;
			double LastX = Px, LastY = Py;
			for (int Step = 0; Step < P.DropSteps; ++Step)
			{
				LastX = Px; LastY = Py;
				const int Cx = int(Px), Cy = int(Py);
				const double Ox = Px - Cx, Oy = Py - Cy;
				double Hc, Gx, Gy; Grad(Px, Py, Hc, Gx, Gy);
				Vx = Vx * P.Inertia - Gx * (1 - P.Inertia);
				Vy = Vy * P.Inertia - Gy * (1 - P.Inertia);
				const double Len = std::sqrt(Vx * Vx + Vy * Vy);
				if (Len < 1e-9) { break; }
				Vx /= Len; Vy /= Len;
				Px += Vx; Py += Vy;
				if (Px < 1.0 || Py < 1.0 || Px >= Nx - 2 || Py >= Ny - 2) { break; }
				double Hn, Gnx, Gny; Grad(Px, Py, Hn, Gnx, Gny);
				const double Dh = Hn - Hc;   // in cells
				const double Cap = std::max(-Dh, P.MinSlope) * Speed * Water * P.Capacity;
				if (Sed > Cap || Dh > 0.0)
				{
					// drop grit: fill the pit uphill, or shed what the water can no longer carry
					const double Amt = Dh > 0.0 ? std::min(Dh, Sed) : (Sed - Cap) * P.Deposit;
					Sed -= Amt;
					const double Cm = Amt * P.CellCm;
					H[size_t(Cy) * Nx + Cx] += float(Cm * (1 - Ox) * (1 - Oy));
					H[size_t(Cy) * Nx + Cx + 1] += float(Cm * Ox * (1 - Oy));
					H[size_t(Cy + 1) * Nx + Cx] += float(Cm * (1 - Ox) * Oy);
					H[size_t(Cy + 1) * Nx + Cx + 1] += float(Cm * Ox * Oy);
				}
				else
				{
					const double Amt = std::min(std::min((Cap - Sed) * P.Erode, -Dh), P.MaxCut);
					for (size_t K = 0; K < Bw.size(); ++K)
					{
						const int X = Cx + Bx[K], Y = Cy + By[K];
						if (X < 0 || Y < 0 || X >= Nx || Y >= Ny) { continue; }
						float& Cell = H[size_t(Y) * Nx + X];
						const double Take = Amt * Bw[K] * P.CellCm;
						Cell -= float(Take);
						Sed += Take * Inv;
					}
				}
				Speed = std::min(std::sqrt(std::max(Speed * Speed - Dh * P.Gravity, 0.0)), 6.0);   // downhill speeds it up; capped so one long face cannot dig a canyon
				Water *= (1.0 - P.Evaporate);
			}
			// what the droplet still carries settles where it gave out (or where it left the map): grit is moved, never lost
			if (Sed > 0.0)
			{
				const int Cx = std::min(std::max(int(LastX), 0), Nx - 2), Cy = std::min(std::max(int(LastY), 0), Ny - 2);
				const double Cm = Sed * P.CellCm * 0.25;
				H[size_t(Cy) * Nx + Cx] += float(Cm); H[size_t(Cy) * Nx + Cx + 1] += float(Cm);
				H[size_t(Cy + 1) * Nx + Cx] += float(Cm); H[size_t(Cy + 1) * Nx + Cx + 1] += float(Cm);
			}
		}
	}

	/** Thermal then hydraulic, then one short thermal pass to settle the cuts. Returns the eroded heights. */
	inline std::vector<float> Erode(const std::vector<float>& In, int Nx, int Ny, const FParams& P)
	{
		std::vector<float> H = In;
		Thermal(H, Nx, Ny, P);
		Hydraulic(H, Nx, Ny, P);
		FParams Settle = P; Settle.Thermal = std::max(P.Thermal / 6, 1);
		Thermal(H, Nx, Ny, Settle);
		return H;
	}
}
