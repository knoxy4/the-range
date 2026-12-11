#pragma once

#include "CoreMinimal.h"
#include "OverwatchBallistics.h"

/**
 * OVERWATCH loadout: what's on the rifle and in the spotter's bag, and what it adds up to. Ported in shape from CAGED's
 * Bench (a slot record saved as text, parts from a catalog, one rollup every screen reads), with the rollup in C++ here
 * because SwingShift has no sim. Every stat is a number the game already flies: the cartridge handed to OverwatchBallistics,
 * the scope's magnification range, the sway and recoil the pawn applies, the rounds in the mag. These are game values,
 * tuned for feel, not a build sheet.
 */
namespace OverwatchLoadout
{
	enum class ESlot : uint8 { Optic, Muzzle, Barrel, Support, Magazine, Ammo, Bullet, Glass, Lrf, WindMeter, Dope, Count };
	constexpr int32 SlotCount = int32(ESlot::Count);

	/** The record word for a slot (`optic`, `muzzle`...) and its on-screen name. */
	const TCHAR* SlotWord(ESlot S);
	const TCHAR* SlotLabel(ESlot S);

	/** How a tile draws its little picture (SOverwatchLoadout paints these; no art assets). */
	enum class EIcon : uint8 { Scope, Can, Brake, Hider, Bare, Barrel, Bipod, Bag, Mag, Round, Spotting, Lrf, Kestrel, Book, None };

	struct FPart
	{
		const TCHAR* Id = TEXT("");
		ESlot Slot = ESlot::Optic;
		const TCHAR* Name = TEXT("");
		const TCHAR* Blurb = TEXT("");
		EIcon Icon = EIcon::None;
		// Rifle effects. Multipliers stack; zero means "leave it".
		float MvAdd = 0.f;            // m/s on the muzzle velocity
		float SwayMul = 1.f;          // breathing sway
		float RecoilMul = 1.f;        // sight-picture jump on the shot
		float LoudMul = 1.f;          // report loudness (muzzle x ammo): how far the crack carries and who it alerts
		float ReloadMul = 1.f;        // mag change time
		float ScopeLo = 0.f, ScopeHi = 0.f;   // optic: magnification range
		int32 Rounds = 0;             // magazine: capacity
		// Ammo: the load itself.
		float MassGrains = 0.f, Mv = 0.f, BcG7 = 0.f, StabilitySG = 0.f;
		// Spotter gear.
		float GlassLo = 0.f, GlassHi = 0.f;
		int32 Level = 0;              // LRF: 1 range, 2 range + angle; wind meter: 1 fitted; DOPE: 1 blank, 2 filled for this rifle
		bool bDefault = false;
	};

	/** Every part, in tile order. */
	const TArray<FPart>& Catalog();
	const FPart* Find(const FString& Id);
	TArray<const FPart*> PartsFor(ESlot S);
	const FPart* DefaultFor(ESlot S);

	/** One build: a part id per slot. Saved as `OW_LOADOUT 1` then one `<slot> <id>` line each, like a Bench look record. */
	struct FLoadout
	{
		FString Parts[SlotCount];
		const FPart* Get(ESlot S) const;
		void Set(ESlot S, const FString& Id) { Parts[int32(S)] = Id; }
		FString Dump() const;
		/** Unknown slots or ids are skipped and the slot keeps its default; a wrong header refuses the record. */
		static bool Parse(const FString& Text, FLoadout& Out, FString& OutWhy);
		static FLoadout Defaults();
	};

	/** The bullet's construction, as the Wound Lab plays it (OverwatchWoundLab.h). Game behaviour, not a spec sheet. */
	enum class EBullet : uint8 { Ball, ArmorPiercing, HollowPoint, Frangible, Incendiary, Count };

	/** What a build adds up to. */
	struct FStats
	{
		OverwatchBallistics::FCartridge Cartridge;   // MV includes the barrel and muzzle; Name points at the ammo part's static name
		float ScopeLo = 5.f, ScopeHi = 25.f;
		float GlassLo = 20.f, GlassHi = 60.f;
		float SwayMul = 1.f, RecoilMul = 1.f;
		float Loudness = 1.f;          // 1 = a bare .338 muzzle
		float ReloadSeconds = 3.2f;
		int32 Rounds = 10;
		int32 LrfLevel = 1;
		bool bWindMeter = false;
		int32 DopeLevel = 2;
		EBullet Bullet = EBullet::Ball;
		float SupersonicM = 0.f;       // how far the round stays above the speed of sound (0 = it never was)
		// The four bars, 0..1.
		float Velocity = 0.f, Stability = 0.f, Suppression = 0.f, Range = 0.f;
	};

	FStats Rollup(const FLoadout& L);

	/** The local player's build, loaded from Saved/Overwatch/loadout.txt on first use. */
	const FLoadout& Current();
	/** Rolled-up stats for Current(), cached. */
	const FStats& CurrentStats();
	void SetCurrent(const FLoadout& L, bool bSave = true);
	FString SavePath();

	/** Bumps on every change to Current(): pawns re-read their numbers when it moves. */
	uint32 Revision();
}
