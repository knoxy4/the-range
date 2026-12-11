#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "OverwatchLoadout.h"
#include "OverwatchWoundLab.h"

class SUniformGridPanel;
class SWidgetSwitcher;
struct FOverwatchLoadoutStyle;

/**
 * The loadout screen (Knox's mockup, 2026-11-21): RIFLE RIG / AMMO / SPOTTER / BALLISTICS / INTEL tabs, the rifle with its
 * slot callouts, the spotter station row, the part grid for the selected slot, and the stat panel with hover previews.
 * Built in Slate on the CAGED Bench's kit (palette, fonts, tiles, the trait bar that flashes BETTER / WORSE).
 * Open with L (or the gamepad View button) in OVERWATCH, or `ow.Loadout`. Keyboard: Q/E tabs, arrows move, Enter select,
 * F equip, I inspect, Esc back. Gamepad: LB/RB, D-pad, A, X, Y, B.
 */
class THERANGE_API SOverwatchLoadout : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SOverwatchLoadout) {}
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	enum class ETab : uint8 { Rig, Lab, Spotter, Ballistics, Intel, Count };   // Lab: the Wound Lab, in the old AMMO tab's place

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Open the screen over the game viewport (UI input, cursor on), or close it. */
	static void Open();
	static void Close();
	static bool IsOpen();

	// state the painters read
	OverwatchLoadout::ESlot GetSlot() const { return Slot; }
	const OverwatchLoadout::FStats& Shown() const;      // the hovered part's preview, else the current build
	const OverwatchLoadout::FStats& Now() const { return OverwatchLoadout::CurrentStats(); }
	/** The build the rifle drawing shows: the current one with the hovered part tried on. */
	OverwatchLoadout::FLoadout ShownLoadout() const;
	bool IsFlashing() const;
	/** The slot under the pointer (callout or part tile): the studio camera dollies to it. */
	void HoverSlotIn(OverwatchLoadout::ESlot In, bool bOn);
	OverwatchLoadout::ESlot HoverSlot = OverwatchLoadout::ESlot::Count;
	const OverwatchLoadout::FStats& FlashFrom() const { return Before; }

private:
	TSharedPtr<FOverwatchLoadoutStyle> S;
	FSimpleDelegate OnCloseDelegate;
	ETab Tab = ETab::Rig;
	OverwatchLoadout::ESlot Slot = OverwatchLoadout::ESlot::Optic;
	bool bGridFocus = false;            // the pad/keys are in the part grid (else on the slots)
	int32 Cursor = 0;                   // grid index under the pad cursor
	bool bInspect = false;
	FString HoverId;                    // the part the stats preview
	FString PreviewKey;
	OverwatchLoadout::FStats Preview;
	OverwatchLoadout::FStats Before;    // the stats before the last equip, for the BETTER / WORSE flash
	double FlashUntil = 0.0;
	TSharedPtr<SUniformGridPanel> Grid;
	TSharedPtr<SWidgetSwitcher> LeftSwitch;
	FString BallisticsText;
	uint32 BallisticsRev = 0;
	// the Wound Lab
	OverwatchWoundLab::ETarget LabTarget = OverwatchWoundLab::ETarget::GelBone;
	float LabRange = 1000.f;
	OverwatchWoundLab::FResult LabResult;
	FString LabKey;
	double LabStarted = 0.0;
	void UpdateLab();
	void StepBullet(int32 Dir);
	TSharedRef<SWidget> LabPanel();
	TSharedRef<SWidget> ChipRow(const TCHAR* Label, OverwatchLoadout::ESlot In);
	TSharedRef<SWidget> Chip(const FString& Label, TFunction<bool()> IsOn, TFunction<void()> OnClick);
	FString LabTelemetry() const;

	void SetTab(ETab T);
	void SetSlot(OverwatchLoadout::ESlot In, bool bFocusGrid = false);
	void RebuildGrid();
	void Equip(const FString& Id);
	TArray<OverwatchLoadout::ESlot> SlotsForTab() const;
	TArray<const OverwatchLoadout::FPart*> GridParts() const;
	const FString& Ballistics();
	FString IntelText() const;
	void MoveCursor(int32 Dx, int32 Dy);

	TSharedRef<SWidget> Txt(const FString& T, const struct FSlateFontInfo& F, const FLinearColor& C) const;
	TSharedRef<SWidget> TabBar();
	TSharedRef<SWidget> RigPanel();
	TSharedRef<SWidget> StationRow(float TileW, float TileH);
	TSharedRef<SWidget> PartTile(const OverwatchLoadout::FPart* P, int32 Index);
	TSharedRef<SWidget> StatPanel();
	TSharedRef<SWidget> StatRow(const TCHAR* Label, int32 Which);
	TSharedRef<SWidget> Prompts();
	TSharedRef<SWidget> TextPanel(TFunction<FString()> Get, bool bMono);
};
