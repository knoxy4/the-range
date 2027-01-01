#include "OverwatchShotLog.h"

#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OverwatchBallistics.h"
#include "OverwatchGame.h"
#include "OverwatchPawn.h"
#include "OverwatchTargets.h"
#include "RollOpp.h"
#include "ShotLogCore.h"
#include "TheRange.h"

namespace
{
	TAutoConsoleVariable<int32> CvLogbook(TEXT("ow.Logbook"), 0, TEXT("1 = keep the after-action page up (B holds it up). The book itself is always kept and saved to Saved/Overwatch."));
	TAutoConsoleVariable<float> CvLogbookNear(TEXT("ow.LogbookNear"), 6.f, TEXT("Metres from a target inside which a miss is measured against it in the logbook."));

	struct FBook
	{
		TWeakObjectPtr<UWorld> World;
		std::vector<ShotLog::FShot> Shots;
		FString Stem;                 // Saved/Overwatch/logbook_<stamp>, no extension
		TArray<FString> Page;         // the after-action page, rebuilt after each round
	};
	FBook GBook;

	FString ToF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

	void Rebuild()
	{
		const ShotLog::FSummary Sum = ShotLog::Summarize(GBook.Shots);
		const std::vector<std::string> Lines = ShotLog::Report(GBook.Shots, Sum);
		GBook.Page.Reset();
		FString Text;
		for (const std::string& L : Lines) { GBook.Page.Add(ToF(L)); Text += GBook.Page.Last() + LINE_TERMINATOR; }
		if (GBook.Stem.IsEmpty()) { return; }
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(GBook.Stem), true);
		const bool bCsv = FFileHelper::SaveStringToFile(ToF(ShotLog::Csv(GBook.Shots)), *(GBook.Stem + TEXT(".csv")));
		const bool bTxt = FFileHelper::SaveStringToFile(Text, *(GBook.Stem + TEXT("_after_action.txt")));
		if (!bCsv || !bTxt) { UE_LOG(LogTheRange, Warning, TEXT("OW logbook: could not write %s"), *GBook.Stem); }
	}
}

void OverwatchShotLog::Record(UWorld* World, FOverwatchShotReport& Rep, const FVector& OriginCm, const FVector& BoreDir, float ZeroMils, float ElevMils, float WindMils, float LasedM)
{
	if (!World) { return; }
	if (GBook.World.Get() != World)
	{
		// a new session: a new book
		GBook.World = World;
		GBook.Shots.clear();
		GBook.Stem = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Overwatch"), FString::Printf(TEXT("logbook_%s"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"))));
		UE_LOG(LogTheRange, Display, TEXT("OW logbook: %s.csv"), *GBook.Stem);
	}

	ShotLog::FShot S;
	S.Index = int(GBook.Shots.size()) + 1;
	S.TimeS = double(World->GetTimeSeconds());
	S.DialElev = double(ElevMils);
	S.DialWind = double(WindMils);
	S.LasedM = double(LasedM);
	S.RangeM = double(Rep.RangeM);
	S.TofS = double(Rep.TimeOfFlight);
	S.ImpactMs = double(Rep.ImpactSpeed);
	S.bHit = Rep.Plate >= 0 || Rep.bTarget;
	S.Label = TCHAR_TO_UTF8(*Rep.Label);
	{
		float Speed = 0.f, DirDeg = 0.f;
		OverwatchBallistics::ZoneWind(0.f, Speed, DirDeg);   // the wind at the hide as the round leaves
		S.WindMs = double(Speed);
		S.WindDirDeg = double(DirDeg);
	}

	// What it was shot at: the plate it rang, else the nearest body or target to where it landed.
	const FVector Impact(Rep.Impact);
	FVector Centre = FVector::ZeroVector;
	if (Rep.Plate >= 0)
	{
		for (TActorIterator<AOverwatchRange> It(World); It; ++It)
		{
			if (It->Plates().IsValidIndex(Rep.Plate)) { Centre = It->Plates()[Rep.Plate].Center; S.bHasTarget = true; S.TargetId = Rep.Plate; }
			break;
		}
	}
	else
	{
		float Best = (S.bHit ? 10.f : FMath::Max(CvLogbookNear.GetValueOnGameThread(), 0.f)) * 100.f;
		for (TActorIterator<ARollOpp> It(World); It; ++It)
		{
			const FVector C = It->GetActorLocation() + FVector(0.f, 0.f, 100.f);
			const float D = FVector::Dist(C, Impact);
			if (D < Best) { Best = D; Centre = C; S.bHasTarget = true; S.TargetId = It->RangeId >= 0 ? 1000 + It->RangeId : 100000 + int32(It->GetUniqueID() % 100000u); }
		}
		for (TActorIterator<AOverwatchTarget> It(World); It; ++It)
		{
			const FVector C = It->GetActorLocation() + FVector(0.f, 0.f, 110.f);
			const float D = FVector::Dist(C, Impact);
			if (D < Best) { Best = D; Centre = C; S.bHasTarget = true; S.TargetId = 200000 + int32(It->GetUniqueID() % 100000u); }
		}
	}
	if (S.bHasTarget)
	{
		const FVector ToT = Centre - OriginCm, ToI = Impact - OriginCm;
		const ShotLog::FAngles Target = ShotLog::AnglesOf(ToT.X, ToT.Y, ToT.Z);
		const ShotLog::FAngles Bore = ShotLog::AnglesOf(BoreDir.X, BoreDir.Y, BoreDir.Z);
		ShotLog::OffsetMils(ShotLog::AnglesOf(ToI.X, ToI.Y, ToI.Z), Target, S.OffUp, S.OffRight);
		ShotLog::OffsetMils(ShotLog::ReticleLine(Bore, double(ZeroMils) + double(ElevMils), double(WindMils)), Target, S.HoldUp, S.HoldRight);
	}
	GBook.Shots.push_back(S);
	Rebuild();
	Rep.LogPage = FString::Join(GBook.Page, TEXT("\n"));
}

void OverwatchShotLog::ClientPage(UWorld* World, const FString& Page)
{
	if (!World || World->GetNetMode() != NM_Client || Page.IsEmpty()) { return; }
	GBook.World = World;
	GBook.Page.Reset();
	Page.ParseIntoArray(GBook.Page, TEXT("\n"), false);
}

void OverwatchShotLog::DrawPage(AHUD* Hud, float W, float H)
{
	if (!Hud || !GEngine) { return; }
	UWorld* World = Hud->GetWorld();
	APlayerController* PC = Hud->GetOwningPlayerController();
	UFont* Font = GEngine->GetSmallFont();
	if (!World || !Font) { return; }
	const bool bShow = CvLogbook.GetValueOnGameThread() != 0 || (PC && PC->IsInputKeyDown(EKeys::B));
	if (!bShow)
	{
		Hud->DrawText(TEXT("B  logbook"), FLinearColor(0.85f, 0.85f, 0.8f, 0.5f), 20.f, H - 31.f, Font, 1.f);
		return;
	}
	TArray<FString> Local;
	const TArray<FString>* Lines = &GBook.Page;
	if (GBook.World.Get() != World || GBook.Page.Num() == 0)
	{
		Local.Add(TEXT("AFTER ACTION"));
		Local.Add(World->GetNetMode() == NM_Client ? TEXT("The host keeps the book. The page arrives with the next round.") : TEXT("No rounds fired yet. Every round sent goes in the book."));
		Lines = &Local;
	}
	// The small font is proportional: each character goes in its own fixed cell so the table's columns line up.
	const float Scale = FMath::Clamp(H / 900.f, 1.f, 2.f);
	float CellW = 8.f, LineH = 14.f;
	Hud->GetTextSize(TEXT("M"), CellW, LineH, Font, Scale);
	CellW = FMath::Max(CellW, 4.f); LineH = FMath::Max(LineH, 8.f) + 3.f;
	int32 MaxLen = 0;
	for (const FString& L : *Lines) { MaxLen = FMath::Max(MaxLen, L.Len()); }
	const float BoxW = CellW * MaxLen + 40.f, BoxH = LineH * Lines->Num() + 30.f;
	const float X = (W - BoxW) * 0.5f, Y = FMath::Max((H - BoxH) * 0.5f, 10.f);
	const FLinearColor Amber(0.95f, 0.75f, 0.3f, 1.f);   // the HUD's own accent and inks
	Hud->DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.8f), X, Y, BoxW, BoxH);
	Hud->DrawRect(Amber, X, Y, BoxW, 3.f);
	for (int32 I = 0; I < Lines->Num(); ++I)
	{
		const FString& Line = (*Lines)[I];
		FLinearColor Ink(0.9f, 0.9f, 0.85f, 1.f);
		if (I == 0 || Line.StartsWith(TEXT("RANGE BAND")) || Line.StartsWith(TEXT("  #"))) { Ink = Amber; }
		else if (Line.Contains(TEXT("  HIT "))) { Ink = FLinearColor(0.75f, 0.95f, 0.75f, 1.f); }
		else if (Line.Contains(TEXT("  MISS"))) { Ink = FLinearColor(0.95f, 0.6f, 0.5f, 1.f); }
		for (int32 K = 0; K < Line.Len(); ++K)
		{
			if (Line[K] == TEXT(' ')) { continue; }
			Hud->DrawText(Line.Mid(K, 1), Ink, X + 20.f + CellW * K, Y + 15.f + LineH * I, Font, Scale);
		}
	}
}
