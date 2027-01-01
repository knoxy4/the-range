#include "OverwatchLoadout.h"

#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace OverwatchLoadout
{
	namespace
	{
		using E = EIcon;

		FPart Rifle(const TCHAR* Id, ESlot S, const TCHAR* Name, const TCHAR* Blurb, EIcon Icon, float Mv, float Sway, float Recoil, float Loud, float Reload, bool bDef = false)
		{
			FPart P; P.Id = Id; P.Slot = S; P.Name = Name; P.Blurb = Blurb; P.Icon = Icon;
			P.MvAdd = Mv; P.SwayMul = Sway; P.RecoilMul = Recoil; P.LoudMul = Loud; P.ReloadMul = Reload; P.bDefault = bDef;
			return P;
		}
		FPart Optic(const TCHAR* Id, const TCHAR* Name, const TCHAR* Blurb, float Lo, float Hi, float Sway, bool bDef = false)
		{
			FPart P = Rifle(Id, ESlot::Optic, Name, Blurb, E::Scope, 0.f, Sway, 1.f, 1.f, 1.f, bDef);
			P.ScopeLo = Lo; P.ScopeHi = Hi;
			return P;
		}
		FPart Mag(const TCHAR* Id, const TCHAR* Name, const TCHAR* Blurb, int32 Rounds, float Reload, float Sway, bool bDef = false)
		{
			FPart P = Rifle(Id, ESlot::Magazine, Name, Blurb, E::Mag, 0.f, Sway, 1.f, 1.f, Reload, bDef);
			P.Rounds = Rounds;
			return P;
		}
		FPart Ammo(const TCHAR* Id, const TCHAR* Name, const TCHAR* Blurb, float Grains, float Mv, float Bc, float Sg, float Loud, bool bDef = false)
		{
			// recoil goes with the momentum of the bullet against the issue load's
			FPart P = Rifle(Id, ESlot::Ammo, Name, Blurb, E::Round, 0.f, 1.f, (Grains * Mv) / (300.f * 820.f), Loud, 1.f, bDef);
			P.MassGrains = Grains; P.Mv = Mv; P.BcG7 = Bc; P.StabilitySG = Sg;
			return P;
		}
		FPart Gear(const TCHAR* Id, ESlot S, const TCHAR* Name, const TCHAR* Blurb, EIcon Icon, int32 Level, float Lo = 0.f, float Hi = 0.f, bool bDef = false)
		{
			FPart P; P.Id = Id; P.Slot = S; P.Name = Name; P.Blurb = Blurb; P.Icon = Icon; P.Level = Level; P.GlassLo = Lo; P.GlassHi = Hi; P.bDefault = bDef;
			return P;
		}

		TArray<FPart> MakeCatalog()
		{
			TArray<FPart> C;
			// Optic
			C.Add(Optic(TEXT("fixed_10"), TEXT("FIXED 10X"), TEXT("One power, no turning. The steadiest picture on the rack, and a small one at 1800 m."), 10.f, 10.f, 0.9f));
			C.Add(Optic(TEXT("scope_3_18"), TEXT("3-18X"), TEXT("Wide at the bottom end for finding the mark, enough at the top for the compound."), 3.f, 18.f, 0.95f));
			C.Add(Optic(TEXT("scope_5_25"), TEXT("5-25X"), TEXT("The issue scope. Mil reticle, 0.1 mil clicks."), 5.f, 25.f, 1.f, true));
			C.Add(Optic(TEXT("scope_7_35"), TEXT("7-35X"), TEXT("The most glass. Every breath shows at the top end."), 7.f, 35.f, 1.15f));
			// Muzzle
			C.Add(Rifle(TEXT("muzzle_bare"), ESlot::Muzzle, TEXT("BARE CROWN"), TEXT("Nothing on the end. The rifle jumps and you lose your own splash."), E::Bare, 0.f, 1.f, 1.5f, 0.9f, 1.f));
			C.Add(Rifle(TEXT("muzzle_brake"), ESlot::Muzzle, TEXT("MUZZLE BRAKE"), TEXT("Kills the jump so you watch the round land. Loud, and it throws dust off the berm."), E::Brake, 0.f, 1.f, 1.f, 1.f, 1.f, true));
			C.Add(Rifle(TEXT("muzzle_hider"), ESlot::Muzzle, TEXT("FLASH HIDER"), TEXT("Middle ground: less flash for the far side to see, more jump than the brake."), E::Hider, 0.f, 1.f, 1.3f, 0.85f, 1.f));
			C.Add(Rifle(TEXT("muzzle_can"), ESlot::Muzzle, TEXT("SUPPRESSOR"), TEXT("Quiet at the hide, so a miss alerts fewer of them. Weight on the front end."), E::Can, 0.f, 1.08f, 0.85f, 0.35f, 1.f));
			// Barrel
			C.Add(Rifle(TEXT("barrel_20"), ESlot::Barrel, TEXT("20 IN CARBINE"), TEXT("Short and handy. Gives up velocity, and the drop shows past 1500 m."), E::Barrel, -40.f, 0.9f, 1.1f, 1.05f, 1.f));
			C.Add(Rifle(TEXT("barrel_24"), ESlot::Barrel, TEXT("24 IN STANDARD"), TEXT("The issue barrel."), E::Barrel, 0.f, 1.f, 1.f, 1.f, 1.f, true));
			C.Add(Rifle(TEXT("barrel_26f"), ESlot::Barrel, TEXT("26 IN FLUTED"), TEXT("More velocity, cut light. A little more jump."), E::Barrel, 12.f, 0.95f, 1.05f, 1.f, 1.f));
			C.Add(Rifle(TEXT("barrel_27h"), ESlot::Barrel, TEXT("27 IN HEAVY"), TEXT("The most velocity and the softest shot. Slow to swing."), E::Barrel, 18.f, 1.08f, 0.92f, 1.f, 1.f));
			// Support
			C.Add(Rifle(TEXT("support_none"), ESlot::Support, TEXT("NO SUPPORT"), TEXT("Off the elbow. Light, and it moves with every breath."), E::None, 0.f, 1.7f, 1.25f, 1.f, 1.f));
			C.Add(Rifle(TEXT("support_bipod"), ESlot::Support, TEXT("BIPOD"), TEXT("Legs on the berm. The issue rest."), E::Bipod, 0.f, 1.f, 1.f, 1.f, 1.f, true));
			C.Add(Rifle(TEXT("support_bag"), ESlot::Support, TEXT("REAR BAG"), TEXT("A sand sock under the stock. Steadies the back end only."), E::Bag, 0.f, 1.15f, 1.05f, 1.f, 1.f));
			C.Add(Rifle(TEXT("support_both"), ESlot::Support, TEXT("BIPOD + REAR BAG"), TEXT("Both ends rested. The steadiest picture you can build."), E::Bipod, 0.f, 0.65f, 0.92f, 1.f, 1.f));
			// Magazine
			C.Add(Mag(TEXT("mag_5"), TEXT("5 ROUND"), TEXT("Flush and light. Quicker to swap, swapped more."), 5, 0.8f, 0.97f));
			C.Add(Mag(TEXT("mag_10"), TEXT("10 ROUND"), TEXT("The issue magazine."), 10, 1.f, 1.f, true));
			C.Add(Mag(TEXT("mag_15"), TEXT("15 ROUND"), TEXT("Long and heavy. Slower to swap, rarely swapped."), 15, 1.2f, 1.05f));
			// Ammo: .338 Norma loads. Game values tuned for feel; the match load is the M1-validated one.
			C.Add(Ammo(TEXT("ammo_match"), TEXT(".338 MATCH 300 GR"), TEXT("The issue load. The range card and the M1 table are built on it."), 300.f, 820.f, 0.40f, 1.8f, 1.f, true));
			C.Add(Ammo(TEXT("ammo_vld"), TEXT(".338 LONG RANGE 300 GR"), TEXT("A sleeker bullet: a touch slower out, holds speed and bucks the wind better far out."), 300.f, 800.f, 0.44f, 1.8f, 1.f));
			C.Add(Ammo(TEXT("ammo_light"), TEXT(".338 LIGHT 250 GR"), TEXT("Fast and flat to 1000 m, then it bleeds speed and drifts."), 250.f, 895.f, 0.34f, 2.0f, 0.95f));
			C.Add(Ammo(TEXT("ammo_sub"), TEXT(".338 SUBSONIC 300 GR"), TEXT("No crack downrange. With the can it is near silent. Huge drop: a short-range tool."), 300.f, 320.f, 0.40f, 1.8f, 0.4f));
			// Bullet construction: the Wound Lab's rounds. Level is the EBullet.
			C.Add(Gear(TEXT("bullet_ball"), ESlot::Bullet, TEXT("BALL"), TEXT("A full metal jacket. Straight through soft targets, and it keeps going."), E::Round, int32(EBullet::Ball), 0.f, 0.f, true));
			C.Add(Gear(TEXT("bullet_ap"), ESlot::Bullet, TEXT("ARMOR PIERCING"), TEXT("A hard core. Leaves a narrow channel in soft targets. Its cover defeat shows in the Wound Lab; in the valley, cover still stops it."), E::Round, int32(EBullet::ArmorPiercing)));
			C.Add(Gear(TEXT("bullet_hp"), ESlot::Bullet, TEXT("HOLLOW POINT"), TEXT("Opens up and spends everything early. Big cavity, rarely exits (Wound Lab)."), E::Round, int32(EBullet::HollowPoint)));
			C.Add(Gear(TEXT("bullet_frangible"), ESlot::Bullet, TEXT("FRANGIBLE"), TEXT("Breaks apart on anything hard. No over-penetration (Wound Lab)."), E::Round, int32(EBullet::Frangible)));
			C.Add(Gear(TEXT("bullet_incendiary"), ESlot::Bullet, TEXT("INCENDIARY"), TEXT("Flashes on the first hard thing it meets: the spotter sees the strike at any range."), E::Round, int32(EBullet::Incendiary)));
			// Spotter station
			C.Add(Gear(TEXT("glass_15_45"), ESlot::Glass, TEXT("15-45X SPOTTING SCOPE"), TEXT("Wide field for finding movement; less to read splash with."), E::Spotting, 0, 15.f, 45.f));
			C.Add(Gear(TEXT("glass_20_60"), ESlot::Glass, TEXT("20-60X SPOTTING SCOPE"), TEXT("The issue glass. Mil reticle."), E::Spotting, 0, 20.f, 60.f, true));
			C.Add(Gear(TEXT("glass_30_80"), ESlot::Glass, TEXT("30-80X SPOTTING SCOPE"), TEXT("Reads trace and splash at 1800 m. Mirage shows at every power."), E::Spotting, 0, 30.f, 80.f));
			C.Add(Gear(TEXT("lrf_range"), ESlot::Lrf, TEXT("RANGEFINDER"), TEXT("Line-of-sight distance only. The angle is yours to work out."), E::Lrf, 1));
			C.Add(Gear(TEXT("lrf_angle"), ESlot::Lrf, TEXT("RANGEFINDER + ANGLE"), TEXT("Distance and the angle to the mark."), E::Lrf, 2, 0.f, 0.f, true));
			C.Add(Gear(TEXT("wind_none"), ESlot::WindMeter, TEXT("NO WIND METER"), TEXT("Read it off the flags, the grass and the mirage."), E::None, 0, 0.f, 0.f, true));
			C.Add(Gear(TEXT("wind_meter"), ESlot::WindMeter, TEXT("WIND METER"), TEXT("Speed and direction at the hide. Only at the hide: downrange is still a read."), E::Kestrel, 1));
			C.Add(Gear(TEXT("dope_blank"), ESlot::Dope, TEXT("BLANK DOPE BOOK"), TEXT("Nothing written in it. Every hold comes from the spotter's head."), E::Book, 1));
			C.Add(Gear(TEXT("dope_filled"), ESlot::Dope, TEXT("DOPE BOOK, FILLED"), TEXT("Holds for this rifle and this load, written out by range."), E::Book, 2, 0.f, 0.f, true));
			return C;
		}

		float SpeedOfSound()
		{
			const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("ow.SpeedOfSound"));
			return V ? FMath::Max(V->GetFloat(), 1.f) : 336.f;
		}

		/** How far the round stays supersonic: binary search on time of flight with the real integrator, no world, no target. */
		float SupersonicRange(const OverwatchBallistics::FCartridge& C)
		{
			const float Vs = SpeedOfSound();
			if (C.MuzzleVelocity <= Vs) { return 0.f; }
			const TArray<AActor*> Ignore;
			const FVector Origin(0.f, 0.f, 1.0e7f);
			OverwatchBallistics::FResult R;
			auto At = [&](float T) { OverwatchBallistics::Fly(nullptr, C, Origin, FVector::ForwardVector, Ignore, T, -1.0e12f, 0, R); };
			float Lo = 0.f, Hi = 6.f;
			At(Hi);
			if (R.ImpactSpeed > Vs) { return R.RangeM; }
			for (int32 i = 0; i < 16; ++i)
			{
				const float Mid = 0.5f * (Lo + Hi);
				At(Mid);
				if (R.ImpactSpeed > Vs) { Lo = Mid; } else { Hi = Mid; }
			}
			At(Lo);
			return R.RangeM;
		}

		FLoadout GCurrent;
		FStats GStats;
		bool bLoaded = false;
		uint32 GRevision = 1;

		void EnsureLoaded()
		{
			if (bLoaded) { return; }
			bLoaded = true;
			GCurrent = FLoadout::Defaults();
			FString Text, Why;
			if (FFileHelper::LoadFileToString(Text, *SavePath()))
			{
				FLoadout L;
				if (FLoadout::Parse(Text, L, Why)) { GCurrent = L; }
			}
			GStats = Rollup(GCurrent);
		}
	}

	const TCHAR* SlotWord(ESlot S)
	{
		static const TCHAR* W[] = { TEXT("optic"), TEXT("muzzle"), TEXT("barrel"), TEXT("support"), TEXT("magazine"), TEXT("ammo"), TEXT("bullet"), TEXT("glass"), TEXT("lrf"), TEXT("wind"), TEXT("dope") };
		return int32(S) < SlotCount ? W[int32(S)] : TEXT("");
	}

	const TCHAR* SlotLabel(ESlot S)
	{
		static const TCHAR* W[] = { TEXT("OPTIC"), TEXT("MUZZLE"), TEXT("BARREL"), TEXT("SUPPORT"), TEXT("MAGAZINE"), TEXT("LOAD"), TEXT("BULLET"), TEXT("SPOTTING SCOPE"), TEXT("RANGEFINDER"), TEXT("WIND METER"), TEXT("DOPE BOOK") };
		return int32(S) < SlotCount ? W[int32(S)] : TEXT("");
	}

	const TArray<FPart>& Catalog()
	{
		static const TArray<FPart> C = MakeCatalog();
		return C;
	}

	const FPart* Find(const FString& Id)
	{
		for (const FPart& P : Catalog()) { if (Id == P.Id) { return &P; } }
		return nullptr;
	}

	TArray<const FPart*> PartsFor(ESlot S)
	{
		TArray<const FPart*> Out;
		for (const FPart& P : Catalog()) { if (P.Slot == S) { Out.Add(&P); } }
		return Out;
	}

	const FPart* DefaultFor(ESlot S)
	{
		const FPart* First = nullptr;
		for (const FPart& P : Catalog())
		{
			if (P.Slot != S) { continue; }
			if (P.bDefault) { return &P; }
			if (!First) { First = &P; }
		}
		return First;
	}

	const FPart* FLoadout::Get(ESlot S) const
	{
		const FPart* P = Find(Parts[int32(S)]);
		return (P && P->Slot == S) ? P : DefaultFor(S);
	}

	FLoadout FLoadout::Defaults()
	{
		FLoadout L;
		for (int32 i = 0; i < SlotCount; ++i) { if (const FPart* P = DefaultFor(ESlot(i))) { L.Parts[i] = P->Id; } }
		return L;
	}

	FString FLoadout::Dump() const
	{
		FString S = TEXT("OW_LOADOUT 1\n");
		for (int32 i = 0; i < SlotCount; ++i)
		{
			if (const FPart* P = Get(ESlot(i))) { S += FString::Printf(TEXT("%s %s\n"), SlotWord(ESlot(i)), P->Id); }
		}
		return S;
	}

	bool FLoadout::Parse(const FString& Text, FLoadout& Out, FString& OutWhy)
	{
		if (Text.Len() > 4096) { OutWhy = TEXT("record over 4096 bytes"); return false; }
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		int32 First = 0;
		while (First < Lines.Num() && (Lines[First].TrimStartAndEnd().IsEmpty() || Lines[First].TrimStart().StartsWith(TEXT("#")))) { ++First; }
		if (First >= Lines.Num() || Lines[First].TrimStartAndEnd() != TEXT("OW_LOADOUT 1")) { OutWhy = TEXT("not an OW_LOADOUT 1 record"); return false; }
		Out = Defaults();
		for (int32 i = First + 1; i < Lines.Num(); ++i)
		{
			const FString L = Lines[i].TrimStartAndEnd();
			if (L.IsEmpty() || L.StartsWith(TEXT("#"))) { continue; }
			FString Word, Id;
			if (!L.Split(TEXT(" "), &Word, &Id)) { continue; }
			Id = Id.TrimStartAndEnd();
			for (int32 s = 0; s < SlotCount; ++s)
			{
				if (Word == SlotWord(ESlot(s)))
				{
					const FPart* P = Find(Id);
					if (P && P->Slot == ESlot(s)) { Out.Parts[s] = Id; }
					break;
				}
			}
		}
		return true;
	}

	FStats Rollup(const FLoadout& L)
	{
		FStats S;
		const FPart* Ammo = L.Get(ESlot::Ammo);
		const FPart* Optic = L.Get(ESlot::Optic);
		const FPart* Muzzle = L.Get(ESlot::Muzzle);
		const FPart* Mag = L.Get(ESlot::Magazine);

		OverwatchBallistics::FCartridge C = OverwatchBallistics::NormaMag338();
		if (Ammo)
		{
			C.Name = Ammo->Name;
			C.MassGrains = Ammo->MassGrains;
			C.MuzzleVelocity = Ammo->Mv;
			C.BcG7 = Ammo->BcG7;
			C.StabilitySG = Ammo->StabilitySG;
		}
		// Barrel and muzzle velocity changes scale with the load: a subsonic load doesn't gain a full-power barrel's 40 m/s.
		const float MvScale = C.MuzzleVelocity / 820.f;
		float MvAdd = 0.f;
		const ESlot RifleSlots[] = { ESlot::Optic, ESlot::Muzzle, ESlot::Barrel, ESlot::Support, ESlot::Magazine, ESlot::Ammo };
		for (const ESlot Slot : RifleSlots)
		{
			const FPart* P = L.Get(Slot);
			if (!P) { continue; }
			MvAdd += P->MvAdd;
			S.SwayMul *= P->SwayMul;
			S.RecoilMul *= P->RecoilMul;
		}
		C.MuzzleVelocity = FMath::Max(C.MuzzleVelocity + MvAdd * MvScale, 100.f);
		S.Cartridge = C;

		if (Optic) { S.ScopeLo = Optic->ScopeLo; S.ScopeHi = Optic->ScopeHi; }
		S.Loudness = (Muzzle ? Muzzle->LoudMul : 1.f) * (Ammo ? Ammo->LoudMul : 1.f) * (L.Get(ESlot::Barrel) ? L.Get(ESlot::Barrel)->LoudMul : 1.f);
		if (Mag) { S.Rounds = Mag->Rounds; S.ReloadSeconds = 3.2f * Mag->ReloadMul; }
		if (const FPart* G = L.Get(ESlot::Glass)) { S.GlassLo = G->GlassLo; S.GlassHi = G->GlassHi; }
		if (const FPart* P = L.Get(ESlot::Lrf)) { S.LrfLevel = P->Level; }
		if (const FPart* P = L.Get(ESlot::WindMeter)) { S.bWindMeter = P->Level > 0; }
		if (const FPart* P = L.Get(ESlot::Dope)) { S.DopeLevel = P->Level; }
		if (const FPart* P = L.Get(ESlot::Bullet)) { S.Bullet = EBullet(FMath::Clamp(P->Level, 0, int32(EBullet::Count) - 1)); }

		S.SupersonicM = SupersonicRange(C);

		S.Velocity = FMath::Clamp((C.MuzzleVelocity - 300.f) / 650.f, 0.03f, 1.f);
		const float Shake = 0.6f * S.SwayMul + 0.4f * S.RecoilMul;
		S.Stability = FMath::Clamp((1.7f - Shake) / 1.15f, 0.03f, 1.f);
		S.Suppression = FMath::Clamp(1.1f - S.Loudness, 0.03f, 1.f);
		S.Range = S.SupersonicM > 0.f ? FMath::Clamp(S.SupersonicM / 2200.f, 0.03f, 1.f) : 0.12f;   // subsonic: a short-range tool
		return S;
	}

	const FLoadout& Current() { EnsureLoaded(); return GCurrent; }
	const FStats& CurrentStats() { EnsureLoaded(); return GStats; }
	uint32 Revision() { EnsureLoaded(); return GRevision; }

	void SetCurrent(const FLoadout& L, bool bSave)
	{
		EnsureLoaded();
		GCurrent = L;
		GStats = Rollup(GCurrent);
		++GRevision;
		if (bSave) { FFileHelper::SaveStringToFile(GCurrent.Dump(), *SavePath()); }
	}

	FString SavePath() { return FPaths::ProjectSavedDir() / TEXT("Overwatch") / TEXT("loadout.txt"); }
}
