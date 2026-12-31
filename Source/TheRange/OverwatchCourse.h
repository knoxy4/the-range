#pragma once

// Course of fire: a short string of timed stages on the targets the range already has. Plain C++ (no engine headers) so
// tests/course_test.cpp can build it with g++. The server owns one FCourse; OverwatchCourseGlue.cpp mirrors it into the
// game state's replicated fields and draws it for both seats. Free shooting is the default: nothing here runs until Start.

#include <cstdio>
#include <cstddef>

namespace OverwatchCourse
{
	enum class EPhase : unsigned char { Idle, Brief, Live, Done };
	/** What a round amounted to, as far as the course cares. */
	enum class EShot : unsigned char { Miss, Plate, Mover };
	struct FShot { EShot Kind = EShot::Miss; int PlateRangeM = 0; };

	enum class EGoal : unsigned char
	{
		OnePlate,        // the first plate only (cold bore)
		PlatesInOrder,   // every plate, near to far; a plate out of turn spends the round and scores nothing
		Mover,           // a plate on a rail
		AnyPlate,        // any fixed plate, farther pays more
	};

	struct FStage
	{
		const char* Name;
		const char* Brief;
		EGoal Goal;
		int Rounds;        // round limit
		int HitsToClear;   // hits that end the stage early
		float ParSeconds;  // the stage closes at par; time left under it pays
	};

	constexpr int NumStages = 4;
	constexpr int NumPlates = 4;
	constexpr int PlateRanges[NumPlates] = { 1000, 1200, 1500, 1800 };   // AOverwatchRange::Build's plate line
	constexpr float BriefSeconds = 8.f;
	constexpr int ColdBorePoints = 300;
	constexpr int MoverPoints = 150;
	constexpr int PointsPerSecondLeft = 2;
	constexpr int PointsPerRoundLeft = 25;
	constexpr int MaxHits = 1 + NumPlates + 2 + 3;

	inline const FStage& Stage(int Index)
	{
		static const FStage Table[NumStages] = {
			{ "COLD BORE",   "One round. 1000 m plate. No sighters.",          EGoal::OnePlate,      1, 1,  60.f },
			{ "NEAR TO FAR", "1000, 1200, 1500, 1800 m plates, in that order.", EGoal::PlatesInOrder, 6, 4, 150.f },
			{ "MOVER",       "Two hits on a moving plate.",                    EGoal::Mover,         5, 2, 120.f },
			{ "LAST THREE",  "Three rounds, any plate. Farther pays more.",    EGoal::AnyPlate,      3, 3,  75.f },
		};
		return Table[Index < 0 ? 0 : Index >= NumStages ? NumStages - 1 : Index];
	}

	/** Per-stage result packed into one int for replication: points * 8 + hits (hits never pass 4). */
	inline int Pack(int Points, int Hits) { return Points * 8 + (Hits & 7); }
	inline int PackedPoints(int Packed) { return Packed / 8; }
	inline int PackedHits(int Packed) { return Packed & 7; }

	inline const char* Grade(int TotalHits)
	{
		return TotalHits >= MaxHits ? "DISTINGUISHED" : TotalHits >= 8 ? "EXPERT" : TotalHits >= 6 ? "SHARPSHOOTER" : TotalHits >= 4 ? "MARKSMAN" : "UNQUALIFIED";
	}

	struct FCourse
	{
		EPhase Phase = EPhase::Idle;
		int StageIndex = 0;
		int RoundsLeft = 0;
		int Hits = 0;            // this stage
		int Score = 0;           // the course so far
		int TotalHits = 0;
		double PhaseEndsAt = 0.0;   // brief: when the stage goes live; live: par
		int StagePoints[NumStages] = { 0, 0, 0, 0 };
		int StageHits[NumStages] = { 0, 0, 0, 0 };

		void Start(double Now)
		{
			*this = FCourse();
			BeginBrief(0, Now);
		}
		void Abort() { *this = FCourse(); }
		/** One key: start from idle, clear a finished card, abort a running course. */
		void Toggle(double Now) { if (Phase == EPhase::Idle) { Start(Now); } else { Abort(); } }
		bool IsRunning() const { return Phase == EPhase::Brief || Phase == EPhase::Live; }

		/** Advances the clock. True when the phase changed. */
		bool Tick(double Now)
		{
			if (Phase == EPhase::Brief && Now >= PhaseEndsAt)
			{
				Phase = EPhase::Live;
				PhaseEndsAt = Now + Stage(StageIndex).ParSeconds;
				return true;
			}
			if (Phase == EPhase::Live && Now >= PhaseEndsAt) { EndStage(Now, false); return true; }
			return false;
		}

		/** A round was fired and resolved. Returns the points it earned (0 outside a live stage: briefs are free fire). */
		int Shot(double Now, const FShot& S)
		{
			Tick(Now);
			if (Phase != EPhase::Live) { return 0; }
			const FStage& St = Stage(StageIndex);
			int Points = 0;
			switch (St.Goal)
			{
			case EGoal::OnePlate:
				if (S.Kind == EShot::Plate && S.PlateRangeM == PlateRanges[0]) { Points = ColdBorePoints; }
				break;
			case EGoal::PlatesInOrder:
				if (S.Kind == EShot::Plate && Hits < NumPlates && S.PlateRangeM == PlateRanges[Hits]) { Points = S.PlateRangeM / 10; }
				break;
			case EGoal::Mover:
				if (S.Kind == EShot::Mover) { Points = MoverPoints; }
				break;
			case EGoal::AnyPlate:
				if (S.Kind == EShot::Plate) { Points = S.PlateRangeM / 10; }
				break;
			}
			--RoundsLeft;
			if (Points > 0)
			{
				++Hits; ++TotalHits;
				Score += Points;
				StagePoints[StageIndex] += Points;
				StageHits[StageIndex] = Hits;
			}
			if (Hits >= St.HitsToClear) { EndStage(Now, true); }
			else if (RoundsLeft <= 0) { EndStage(Now, false); }
			return Points;
		}

	private:
		void BeginBrief(int Index, double Now)
		{
			StageIndex = Index;
			Phase = EPhase::Brief;
			RoundsLeft = Stage(Index).Rounds;
			Hits = 0;
			PhaseEndsAt = Now + BriefSeconds;
		}
		void EndStage(double Now, bool bCleared)
		{
			if (bCleared)
			{
				const double Left = PhaseEndsAt - Now;
				const int Bonus = (Left > 0.0 ? int(Left) : 0) * PointsPerSecondLeft + RoundsLeft * PointsPerRoundLeft;
				Score += Bonus;
				StagePoints[StageIndex] += Bonus;
			}
			if (StageIndex + 1 < NumStages) { BeginBrief(StageIndex + 1, Now); }
			else { Phase = EPhase::Done; RoundsLeft = 0; PhaseEndsAt = Now; }
		}
	};

	/** The one-line status both seats read. TimeLeft is seconds to PhaseEndsAt on the reader's clock. */
	inline void StatusLine(EPhase Phase, int StageIndex, int RoundsLeft, int Hits, double TimeLeft, char* Out, size_t Size)
	{
		const FStage& St = Stage(StageIndex);
		const int T = TimeLeft > 0.0 ? int(TimeLeft + 0.999) : 0;
		switch (Phase)
		{
		case EPhase::Brief: snprintf(Out, Size, "STAGE %d  %s   live in %d", StageIndex + 1, St.Name, T); break;
		case EPhase::Live:  snprintf(Out, Size, "STAGE %d  %s   %d:%02d   RDS %d   HITS %d/%d", StageIndex + 1, St.Name, T / 60, T % 60, RoundsLeft, Hits, St.HitsToClear); break;
		case EPhase::Done:  snprintf(Out, Size, "COURSE COMPLETE"); break;
		default: if (Size > 0) { Out[0] = 0; } break;
		}
	}
}
