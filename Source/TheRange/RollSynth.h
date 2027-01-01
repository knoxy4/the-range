#pragma once

// Built-in weapon sounds, synthesized: what RollSfx plays when Content/Roll/Sfx has no clip for a name. Plain C++ (no engine
// types) so the voices can be built and checked outside the editor. Mono float in -1..1 at RollSynth::Rate.
//
// Every caller pitches these: "ak" is the rifle report (played at 0.66, the far thump at 0.3, a jug at 0.2), "shot_" the
// kill-cam's slowed shot (0.22-0.28), "click" the turrets, bolt and hit tick (0.45-3.2), "ring" the steel (2.4-3.4). The raw
// voices are tuned so they land right after that pitching, not at 1.0.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace RollSynth
{
	constexpr int Rate = 44100;
	constexpr double Pi = 3.14159265358979323846;

	struct FNoise
	{
		uint32_t S;
		explicit FNoise(uint32_t Seed) : S(Seed * 2654435761u + 0x9E3779B9u) {}
		double Next() { S ^= S << 13; S ^= S >> 17; S ^= S << 5; return double(S) / 2147483647.5 - 1.0; }   // -1..1
		double Range(double A, double B) { return A + (B - A) * (Next() * 0.5 + 0.5); }
	};

	/** One-pole low-pass, cutoff in Hz. */
	struct FLowPass
	{
		double A = 1.0, Y = 0.0;
		explicit FLowPass(double Hz) { A = 1.0 - std::exp(-2.0 * Pi * Hz / Rate); }
		double Step(double X) { Y += A * (X - Y); return Y; }
	};

	inline void Normalize(std::vector<float>& Out, double Peak)
	{
		double Max = 1e-9;
		for (float V : Out) { Max = std::fmax(Max, std::fabs(V)); }
		for (float& V : Out) { V = float(V * Peak / Max); }
	}

	/** Fade the last few ms so a clip never ends on a step. */
	inline void Tail(std::vector<float>& Out, double Ms = 8.0)
	{
		const int N = int(Out.size()), F = std::min(N, int(Ms * Rate / 1000.0));
		for (int I = 0; I < F; ++I) { Out[N - 1 - I] *= float(double(I) / double(F)); }
	}

	/**
	 * A rifle report from the shooter's seat: the muzzle crack (a hard N-wave and a burst of bright noise), the body of the
	 * blast (a sinking low thump), and the valley giving it back (a long dark tail with two late slaps off the walls).
	 */
	inline std::vector<float> Shot(uint32_t Seed, double Seconds = 1.6)
	{
		FNoise R(Seed);
		const int N = int(Seconds * Rate);
		std::vector<float> Out(N, 0.f);
		const double Echo1 = R.Range(0.32, 0.42), Echo2 = Echo1 + R.Range(0.28, 0.4);
		const double Thump0 = R.Range(105.0, 125.0), Thump1 = R.Range(48.0, 58.0);
		FLowPass CrackLp(R.Range(7000.0, 9000.0)), BodyLp(900.0), TailLp(R.Range(500.0, 700.0)), EchoLp(380.0);
		double Phase = 0.0;
		for (int I = 0; I < N; ++I)
		{
			const double T = double(I) / Rate;
			double V = 0.0;
			// N-wave: up for ~0.6 ms, down for ~0.6 ms.
			if (T < 0.0006) { V += 1.0; } else if (T < 0.0012) { V -= 0.85; }
			const double Wn = R.Next();
			V += CrackLp.Step(Wn) * 1.6 * std::exp(-T / 0.006);
			// Body: a thump sinking from ~115 to ~52 Hz, and rumbling noise under it.
			const double F = Thump1 + (Thump0 - Thump1) * std::exp(-T / 0.05);
			Phase += 2.0 * Pi * F / Rate;
			V += std::sin(Phase) * 0.9 * std::exp(-T / 0.11) * (1.0 - std::exp(-T / 0.0015));
			V += BodyLp.Step(Wn) * 2.2 * std::exp(-T / 0.07);
			// The valley: a dark tail, then two slaps off the walls.
			const double TailV = TailLp.Step(Wn);
			V += TailV * 0.9 * std::exp(-T / 0.45) * (1.0 - std::exp(-T / 0.02));
			auto Slap = [&](double At, double Gain) { const double D = T - At; return D > 0.0 ? Gain * std::exp(-D / 0.09) * (1.0 - std::exp(-D / 0.004)) : 0.0; };
			V += EchoLp.Step(Wn) * 2.0 * (Slap(Echo1, 0.5) + Slap(Echo2, 0.28));
			Out[I] = float(std::tanh(V * 1.4));   // drive it: a report is louder than anything that carries it
		}
		Normalize(Out, 0.95);
		Tail(Out, 40.0);
		return Out;
	}

	/**
	 * A small steel-on-steel click: a short tick and a few damped resonances (turret detent, bolt lug, the hit tick). Two
	 * contacts a few ms apart, as a detent seats.
	 */
	inline std::vector<float> Click(uint32_t Seed)
	{
		FNoise R(Seed);
		const int N = int(0.09 * Rate);
		std::vector<float> Out(N, 0.f);
		const double Modes[4] = { R.Range(1700.0, 2100.0), R.Range(2900.0, 3400.0), R.Range(4400.0, 5200.0), R.Range(6500.0, 7600.0) };
		const double Decay[4] = { R.Range(0.010, 0.016), R.Range(0.007, 0.011), R.Range(0.005, 0.008), R.Range(0.003, 0.005) };
		const double Gain[4] = { 1.0, 0.7, 0.5, 0.35 };
		const double Second = R.Range(0.006, 0.012), SecondGain = R.Range(0.35, 0.6);
		for (int I = 0; I < N; ++I)
		{
			const double T = double(I) / Rate;
			double V = 0.0;
			for (int Hit = 0; Hit < 2; ++Hit)
			{
				const double D = T - (Hit == 0 ? 0.0 : Second);
				if (D < 0.0) { continue; }
				const double G = Hit == 0 ? 1.0 : SecondGain;
				V += G * R.Next() * std::exp(-D / 0.0008);   // the contact
				for (int M = 0; M < 4; ++M) { V += G * Gain[M] * std::sin(2.0 * Pi * Modes[M] * D) * std::exp(-D / Decay[M]); }
			}
			Out[I] = float(V);
		}
		Normalize(Out, 0.9);
		Tail(Out, 5.0);
		return Out;
	}

	/**
	 * A struck steel plate: a bright strike and a handful of inharmonic modes that beat slightly as they ring down. Tuned
	 * low (fundamental ~330 Hz): the game plays it at 2.4x (a plate at range) and 3.4x (the headshot ping).
	 */
	inline std::vector<float> Ring(uint32_t Seed)
	{
		FNoise R(Seed);
		const double Seconds = 2.2;
		const int N = int(Seconds * Rate);
		std::vector<float> Out(N, 0.f);
		const double Base = R.Range(300.0, 360.0);
		const double Ratio[6] = { 1.0, 1.59, 2.14, 2.30, 2.65, 3.61 };
		const double Decay[6] = { 1.1, 0.9, 0.7, 0.65, 0.5, 0.35 };
		const double Amp[6] = { 1.0, 0.8, 0.55, 0.5, 0.35, 0.25 };
		double Detune[6];
		for (double& D : Detune) { D = R.Range(0.002, 0.006); }
		FLowPass StrikeLp(5000.0);
		for (int I = 0; I < N; ++I)
		{
			const double T = double(I) / Rate;
			double V = StrikeLp.Step(R.Next()) * 2.5 * std::exp(-T / 0.004);
			for (int M = 0; M < 6; ++M)
			{
				const double F = Base * Ratio[M];
				const double S = std::sin(2.0 * Pi * F * T) + 0.6 * std::sin(2.0 * Pi * F * (1.0 + Detune[M]) * T);
				V += Amp[M] * S * std::exp(-T / Decay[M]) * (1.0 - std::exp(-T / 0.0005));
			}
			Out[I] = float(V);
		}
		Normalize(Out, 0.9);
		Tail(Out, 30.0);
		return Out;
	}

	/** 16-bit little-endian PCM, the format RollSfx queues. */
	inline std::vector<uint8_t> ToPcm16(const std::vector<float>& In)
	{
		std::vector<uint8_t> Out(In.size() * 2);
		for (size_t I = 0; I < In.size(); ++I)
		{
			const double C = std::fmax(-1.0, std::fmin(1.0, double(In[I])));
			const int16_t S = int16_t(std::lround(C * 32767.0));
			Out[I * 2] = uint8_t(uint16_t(S) & 0xFF);
			Out[I * 2 + 1] = uint8_t((uint16_t(S) >> 8) & 0xFF);
		}
		return Out;
	}
}
