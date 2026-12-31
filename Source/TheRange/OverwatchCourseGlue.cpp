// Course of fire, engine side: the game state runs OverwatchCourse::FCourse on the server and mirrors it into replicated
// fields; the HUD draws those fields on both seats. The rules live in OverwatchCourse.h (plain C++, tests/course_test.cpp).

#include "OverwatchCourse.h"
#include "OverwatchGame.h"
#include "OverwatchPawn.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TheRange.h"

void AOverwatchGameState::CourseSync()
{
	CoursePhase = uint8(Course.Phase);
	CourseStage = Course.StageIndex;
	CourseRoundsLeft = Course.RoundsLeft;
	CourseHits = Course.Hits;
	CourseScore = Course.Score;
	CourseTotalHits = Course.TotalHits;
	CourseEndsAt = float(Course.PhaseEndsAt);
	CourseStages.SetNum(OverwatchCourse::NumStages);
	for (int32 I = 0; I < OverwatchCourse::NumStages; ++I) { CourseStages[I] = OverwatchCourse::Pack(Course.StagePoints[I], Course.StageHits[I]); }
	ForceNetUpdate();
}

void AOverwatchGameState::CourseToggle()
{
	if (!HasAuthority()) { return; }
	Course.Toggle(GetServerWorldTimeSeconds());
	CourseSync();
	UE_LOG(LogTheRange, Display, TEXT("OW course: %s."), Course.IsRunning() ? TEXT("started") : TEXT("cleared, free fire"));
}

void AOverwatchGameState::CourseTick()
{
	if (!HasAuthority() || !Course.IsRunning()) { return; }
	if (Course.Tick(GetServerWorldTimeSeconds())) { CourseSync(); }
}

void AOverwatchGameState::CourseShot(uint8 Kind, int32 PlateRangeM)
{
	if (!HasAuthority() || !Course.IsRunning()) { return; }
	OverwatchCourse::FShot S;
	S.Kind = OverwatchCourse::EShot(Kind);
	S.PlateRangeM = PlateRangeM;
	const int32 Points = Course.Shot(GetServerWorldTimeSeconds(), S);
	CourseSync();
	UE_LOG(LogTheRange, Display, TEXT("OW course: stage %d, +%d, total %d, phase %d."), Course.StageIndex + 1, Points, Course.Score, int32(Course.Phase));
	if (Course.Phase == OverwatchCourse::EPhase::Done)
	{
		UE_LOG(LogTheRange, Display, TEXT("OW course: COMPLETE %d points, %d/%d hits, %s."), Course.Score, Course.TotalHits, OverwatchCourse::MaxHits, *FString(OverwatchCourse::Grade(Course.TotalHits)));
	}
}

void AOverwatchPawn::ServerCourse_Implementation()
{
	if (AOverwatchGameState* GS = GetWorld() ? GetWorld()->GetGameState<AOverwatchGameState>() : nullptr) { GS->CourseToggle(); }
}

void OverwatchCourseDraw(AHUD& Hud, const AOverwatchGameState& GS, float W, float H, bool bGlassed)
{
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!Font) { return; }
	using namespace OverwatchCourse;
	const EPhase Phase = EPhase(GS.CoursePhase);
	const FLinearColor Ink(0.95f, 0.9f, 0.75f, 1.f);
	const FLinearColor Dim(0.8f, 0.8f, 0.75f, 0.85f);
	auto Line = [&Hud, Font](const FString& Text, float X, float Y, float Scale, const FLinearColor& Color) -> float
	{
		float TW = 0.f, TH = 0.f; Hud.GetTextSize(Text, TW, TH, Font, Scale);
		Hud.DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), X - 8.f, Y - 3.f, TW + 16.f, TH + 6.f);
		Hud.DrawText(Text, Color, X, Y, Font, Scale);
		return TH + 8.f;
	};

	if (Phase == EPhase::Idle)
	{
		if (!bGlassed) { Line(TEXT("C  course of fire"), 24.f, H - 70.f, 0.9f, Dim); }
		return;
	}

	const int32 StageIndex = FMath::Clamp(GS.CourseStage, 0, NumStages - 1);
	float X = 24.f, Y = 84.f;
	if (Phase == EPhase::Brief || Phase == EPhase::Live)
	{
		char Buf[160];
		StatusLine(Phase, StageIndex, GS.CourseRoundsLeft, GS.CourseHits, double(GS.CourseEndsAt) - double(GS.GetServerWorldTimeSeconds()), Buf, sizeof(Buf));
		// Behind the glass: the clock and the rounds only, small, in the corner. No score on the glass.
		// The last ten seconds of a live stage read amber.
		const float Left = GS.CourseEndsAt - GS.GetServerWorldTimeSeconds();
		const FLinearColor Clock = (Phase == EPhase::Live && Left < 10.f) ? FLinearColor(1.f, 0.6f, 0.15f, 1.f) : Ink;
		Y += Line(UTF8_TO_TCHAR(Buf), X, Y, bGlassed ? 0.9f : 1.2f, Clock);
		if (!bGlassed || Phase == EPhase::Brief)
		{
			const FStage& Now = OverwatchCourse::Stage(StageIndex);
			Y += Line(UTF8_TO_TCHAR(Now.Brief), X, Y, 1.f, Dim);
			if (Phase == EPhase::Brief)
			{
				const int32 Par = int32(Now.ParSeconds);
				Y += Line(FString::Printf(TEXT("%d rounds   par %d:%02d   rounds fired now do not count"), Now.Rounds, Par / 60, Par % 60), X, Y, 0.9f, Dim);
			}
		}
		if (!bGlassed)
		{
			Y += Line(FString::Printf(TEXT("COURSE  %d pts   stage %d of %d   C aborts"), GS.CourseScore, StageIndex + 1, NumStages), X, Y, 0.9f, Dim);
		}
		return;
	}

	// Done: the result card, on both seats, until someone presses C.
	X = W * 0.5f - 230.f; Y = H * 0.18f;
	Hud.DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), X - 24.f, Y - 16.f, 508.f, 250.f);   // one panel behind the whole card
	Y += Line(TEXT("COURSE OF FIRE  -  RESULT"), X, Y, 1.4f, Ink);
	for (int32 I = 0; I < NumStages && I < GS.CourseStages.Num(); ++I)
	{
		const FStage& St = OverwatchCourse::Stage(I);
		Y += Line(FString::Printf(TEXT("%d  %-12s  %d/%d hits   %4d pts   %s"), I + 1, *FString(St.Name), PackedHits(GS.CourseStages[I]), St.HitsToClear, PackedPoints(GS.CourseStages[I]),
			PackedHits(GS.CourseStages[I]) >= St.HitsToClear ? TEXT("CLEAR") : TEXT("-")), X, Y, 1.1f, Dim);
	}
	Y += 6.f;
	Y += Line(FString::Printf(TEXT("TOTAL  %d pts   %d/%d hits   %s"), GS.CourseScore, GS.CourseTotalHits, MaxHits, *FString(OverwatchCourse::Grade(GS.CourseTotalHits))), X, Y, 1.3f, Ink);
	Line(TEXT("C  clear the card (free fire)"), X, Y, 0.9f, Dim);
}
