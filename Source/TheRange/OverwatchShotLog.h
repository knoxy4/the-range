#pragma once

#include "CoreMinimal.h"

class AHUD;
class UWorld;
struct FOverwatchShotReport;

/**
 * The shot logbook: every round the server flies goes in the book (dial, hold, lase, wind, flight, result, miss in mils), the
 * book is written to Saved/Overwatch as CSV after each round, and hold B (or ow.Logbook 1) for the after-action page.
 * After the fact only: the page is a debrief, not a correction. The arithmetic is ShotLogCore.h (plain C++, g++-tested).
 */
namespace OverwatchShotLog
{
	/** Server: book one flown round. BoreDir is the launch line (dial included). Fills Rep.LogPage for the clients. */
	void Record(UWorld* World, FOverwatchShotReport& Rep, const FVector& OriginCm, const FVector& BoreDir, float ZeroMils, float ElevMils, float WindMils, float LasedM);
	/** Client: the page the server sent with the round. */
	void ClientPage(UWorld* World, const FString& Page);
	/** HUD: the after-action page while B is held or ow.Logbook is 1. */
	void DrawPage(AHUD* Hud, float W, float H);
}
