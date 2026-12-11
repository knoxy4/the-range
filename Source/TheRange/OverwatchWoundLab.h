#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Widgets/SLeafWidget.h"
#include "OverwatchLoadout.h"

/**
 * The Wound Lab (Knox, 2026-11-21): a cutaway of a test block with the round's path drawn through it, live as the round,
 * the range and the block change. The sim is ROLL's wound ledger carried over to a block (RollEvaluateWound: the round
 * arrives with energy, every cm of tissue and every piece it meets spends some, it stops when there is none left), with the
 * arrival energy from OverwatchBallistics' flight to the chosen range. Media costs and bullet behaviour are game tuning, not
 * test data: presentation for a game, the same register as the kill-cam.
 */
namespace OverwatchWoundLab
{
	enum class ETarget : uint8 { GelBone, Plate, MudBrick, Engine, Count };
	const TCHAR* TargetLabel(ETarget T);

	struct FSeg { FString Name; float X0 = 0.f, X1 = 0.f; bool bHard = false; bool bBone = false; float Y = 0.f, H = 0.f; FLinearColor Color; float Spent = 0.f; };
	struct FHit { float X = 0.f; FString Line; };
	struct FFrag { FVector2f A, B; bool bSpall = false; };

	struct FResult
	{
		OverwatchLoadout::EBullet Bullet = OverwatchLoadout::EBullet::Ball;
		ETarget Target = ETarget::GelBone;
		float RangeM = 0.f;
		float ImpactMs = 0.f;          // arrival speed
		float ImpactJ = 0.f;           // arrival energy, J (game: the ledger's currency, as ROLL's)
		float TotalCm = 0.f;           // the block's depth
		float StopCm = 0.f;            // where the round stopped, or TotalCm when it exited
		bool bExited = false;
		float ExitJ = 0.f;
		bool bFlash = false; float FlashCm = 0.f;
		bool bBrokeUp = false; float BreakCm = 0.f;
		float MaxCavityCm = 0.f;
		TArray<FSeg> Segs;             // the block's layers and the bones inside the gel
		TArray<FVector2f> Cavity;      // (cm along, radius cm) samples
		TArray<FFrag> Frags;
		TArray<FHit> Hits;
		FString Verdict;
	};

	/** Arrival speed (m/s) of the cartridge after RangeM of flat flight, from the real integrator. */
	float SpeedAt(const OverwatchBallistics::FCartridge& C, float RangeM);

	FResult Run(const OverwatchBallistics::FCartridge& C, OverwatchLoadout::EBullet B, ETarget T, float RangeM);
}

/** The cutaway, painted: the block in x-ray, the round's channel growing along it over the first second after a change. */
class SOverwatchWoundLab : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SOverwatchWoundLab) {}
		SLATE_ARGUMENT(TFunction<const OverwatchWoundLab::FResult&()>, Result)
		SLATE_ARGUMENT(TFunction<double()>, StartedAt)
	SLATE_END_ARGS()
	void Construct(const FArguments& A);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1200.f, 560.f); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geo, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
private:
	TFunction<const OverwatchWoundLab::FResult&()> Result;
	TFunction<double()> StartedAt;
	TSharedPtr<struct FSlateBrush> Solid, Round;
	FSlateFontInfo Font, Small;
};
