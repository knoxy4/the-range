#include "OverwatchWound.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "OverwatchBulletCam.h"
#include "RollGore.h"
#include "RollOpp.h"
#include "TheRange.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	TAutoConsoleVariable<int32> CvWoundFx(TEXT("ow.WoundFx"), 1, TEXT("1 = the wound profile is drawn on the body when the hit lands: channel, temporary-cavity pulse, bone fragments, blood at the exit."));
	TAutoConsoleVariable<int32> CvWoundLog(TEXT("ow.WoundLog"), 1, TEXT("1 = log each body hit's trauma note (OverwatchWound)."));

	TMap<TWeakObjectPtr<const AActor>, OverwatchWound::FProfile> GLast;

	/**
	 * Density g/cm^3 and whether the tissue takes stretch (elastic) or shatters in it.
	 * Densities: ICRU Report 44 (1989), Tissue Substitutes in Radiation Dosimetry and Measurement, as tabulated by NIST
	 *   (Hubbell & Seltzer, X-Ray Mass Attenuation Coefficients, Table 2): adipose 0.95, whole blood 1.06, cortical bone 1.92,
	 *   brain 1.04, skeletal muscle 1.05, soft tissue 1.06, lung tissue 1.05 (deflated).
	 * Inflated lung 0.26: Woodard & White 1986, "The composition of body tissues", Br J Radiol 59:1209-1218 [VERIFY: page/table;
	 *   value as used for lung phantoms, e.g. the Livermore thoracic phantom spec]. Skin 1.09: same source [VERIFY: table].
	 * Elasticity: ICRC, Giannou & Baldan 2009, War Surgery vol. 1, ch. 3.4.3 "Tissue elasticity" (PDF p. 74-75): lung and skin
	 *   excellent tolerance of stretch, skeletal muscle and empty bowel wall good; brain, liver, spleen and kidney non-elastic,
	 *   "shatter when stretched"; fluid-filled organs (heart, full bladder, full stomach) react badly; vessels elastic, pushed
	 *   aside. Also Fackler 1987, "What's Wrong with the Wound Ballistics Literature, and Why", LAIR Report 239, sec. 1.
	 * Fluid-filled (heart, bladder, stomach) are marked inelastic: they burst rather than stretch (ICRC as above).
	 */
	void TissueOf(EOwTissue T, float& Rho, bool& bElastic)
	{
		switch (T)
		{
		case EOwTissue::Bone:      Rho = 1.92f; bElastic = false; return;   // ICRU 44 cortical bone
		case EOwTissue::Cartilage: Rho = 1.10f; bElastic = true;  return;   // [VERIFY: no ICRU 44 entry; Woodard & White list cartilage ~1.10]
		case EOwTissue::Brain:     Rho = 1.04f; bElastic = false; return;   // ICRU 44 brain; non-elastic (ICRC 3.4.3)
		case EOwTissue::Cord:      Rho = 1.04f; bElastic = false; return;   // as brain
		case EOwTissue::Heart:     Rho = 1.06f; bElastic = false; return;   // ICRU 44 soft tissue / blood; fluid-filled, bursts (ICRC 3.4.3)
		case EOwTissue::Lung:      Rho = 0.26f; bElastic = true;  return;   // inflated (Woodard & White 1986); excellent tolerance (ICRC 3.4.3)
		case EOwTissue::Liver:     Rho = 1.06f; bElastic = false; return;   // ICRU 44 soft tissue; non-elastic (ICRC 3.4.3)
		case EOwTissue::Spleen:    Rho = 1.06f; bElastic = false; return;   // non-elastic (ICRC 3.4.3)
		case EOwTissue::Kidney:    Rho = 1.05f; bElastic = false; return;   // non-elastic (ICRC 3.4.3)
		case EOwTissue::Pancreas:  Rho = 1.04f; bElastic = false; return;   // solid gland [VERIFY: not named by ICRC; treated as solid organ]
		case EOwTissue::Gut:       Rho = 1.02f; bElastic = false; return;   // stomach: full = fluid-filled, bursts (ICRC 3.4.3) [VERIFY: fill state unknown]
		case EOwTissue::Bowel:     Rho = 1.02f; bElastic = true;  return;   // empty bowel wall, good tolerance (ICRC 3.4.3) [VERIFY: density]
		case EOwTissue::Bladder:   Rho = 1.02f; bElastic = false; return;   // full bladder bursts (ICRC 3.4.3) [VERIFY: fill state]
		case EOwTissue::Muscle:    Rho = 1.05f; bElastic = true;  return;   // ICRU 44 skeletal muscle; good tolerance (ICRC 3.4.3)
		case EOwTissue::Airway:    Rho = 1.08f; bElastic = true;  return;   // cartilage rings [VERIFY]
		case EOwTissue::Artery:    Rho = 1.06f; bElastic = true;  return;   // ICRU 44 blood; vessels elastic, pushed aside (ICRC 3.4.3)
		case EOwTissue::Vein:      Rho = 1.06f; bElastic = true;  return;
		}
		Rho = 1.05f; bElastic = true;
	}

	/**
	 * Haemorrhage. Adult blood volume 70 ml/kg, 5-5.6 l in a 70 kg man; shock classes by acute loss: III 30-40 % (1.5-2 l),
	 * IV > 40 % (> 2 l) with loss of consciousness past ~50 % (ICRC, Giannou & Baldan 2009, War Surgery vol. 1, ch. 8,
	 * PDF p. 181-182, after the ATLS classification). Incapacitation here = reaching Class IV: 2.0 l.
	 * Bleed rates are not published per structure; they are taken as the normal flow through it (Guyton & Hall, Textbook of
	 * Medical Physiology, 13th ed. 2016, ch. 17 "Local and humoral control of tissue blood flow", table 17-1: cardiac output
	 * 5000 ml/min; liver 1350, kidneys 1100, brain 700, skeletal muscle 750, heart 225) scaled by how much of the organ the
	 * wound opens [VERIFY: the scaling is ours]. Destruction of the heart or aorta: "sufficient oxygen within the brain to support
	 * full, voluntary action for 10-15 seconds after the heart has been destroyed" (Patrick, FBI Academy, Handgun Wounding
	 * Factors and Effectiveness, 1989).
	 */
	constexpr float BleedCritMl = 2000.f;
	float ClockFromFlow(float FlowMlMin) { return FlowMlMin > 1.f ? BleedCritMl / FlowMlMin * 60.f : -1.f; }
	FString Side(float X) { return X > 1.5f ? TEXT("L ") : (X < -1.5f ? TEXT("R ") : TEXT("")); }

	/** Where on the body a point is, as a note would name it: side from the body's left (+X in mesh space) and the bone it is nearest. */
	FString Region(USkeletalMeshComponent* M, const FVector& At)
	{
		if (!M) { return TEXT("torso"); }
		const FName B = M->FindClosestBone(At);
		const FVector L = M->GetComponentTransform().InverseTransformPosition(At);
		const FString N = B.ToString().ToLower();
		FString R = TEXT("trunk");
		if (N.Contains(TEXT("head")) || N.Contains(TEXT("facial"))) { R = TEXT("head"); }
		else if (N.Contains(TEXT("neck"))) { R = TEXT("neck"); }
		else if (N.Contains(TEXT("clavicle")) || N.Contains(TEXT("spine_05"))) { R = TEXT("upper chest"); }
		else if (N.Contains(TEXT("spine_04")) || N.Contains(TEXT("spine_03"))) { R = TEXT("chest"); }
		else if (N.Contains(TEXT("spine_02")) || N.Contains(TEXT("spine_01"))) { R = TEXT("abdomen"); }
		else if (N.Contains(TEXT("pelvis"))) { R = TEXT("pelvis"); }
		else if (N.Contains(TEXT("thigh"))) { R = TEXT("thigh"); }
		else if (N.Contains(TEXT("calf"))) { R = TEXT("lower leg"); }
		else if (N.Contains(TEXT("upperarm"))) { R = TEXT("upper arm"); }
		else if (N.Contains(TEXT("lowerarm")) || N.Contains(TEXT("hand"))) { R = TEXT("forearm"); }
		// front or back from the body's front (+Y in mesh space)
		const FVector C = M->GetComponentTransform().InverseTransformPosition(M->GetBoneLocation(B));
		const FString Face = (L.Y - C.Y) > 0.f ? TEXT("anterior ") : TEXT("posterior ");
		return Side(L.X) + (R == TEXT("head") || R == TEXT("neck") || R.Contains(TEXT("arm")) || R.Contains(TEXT("leg")) || R == TEXT("thigh") ? FString() : Face) + R;
	}
}

namespace OverwatchWound
{
	FRound RoundFor(float SpeedMs, int32 BulletKind)
	{
		FRound R;
		R.SpeedMs = FMath::Max(SpeedMs, 50.f);
		// the loadout's bullet types as the tissue sees them (OverwatchLoadout::EBullet: Ball, ArmorPiercing, HollowPoint, Frangible, Incendiary)
		R.Construction = BulletKind == 1 ? EConstruction::Penetrator : BulletKind == 2 ? EConstruction::Expanding : BulletKind == 3 ? EConstruction::Frangible : EConstruction::Ball;
		return R;
	}

	bool Evaluate(UOverwatchAnatomyComponent* Anat, const FVector& Entry, const FVector& InDir, float BodyCm, const FRound& R, FProfile& Out)
	{
		Out = FProfile();
		const FVector Dir = InDir.GetSafeNormal();
		Out.Entry = Entry;
		Out.Dir = Dir;
		Out.BodyCm = FMath::Max(BodyCm, 4.f);
		TArray<FOwStructureHit> Hits;
		if (Anat) { Anat->Trace(Entry - Dir * 2.f, Dir, Out.BodyCm + 4.f, Hits); for (FOwStructureHit& H : Hits) { H.InCm -= 2.f; H.OutCm -= 2.f; } }
		USkeletalMeshComponent* Body = Anat ? Anat->GetBody() : nullptr;
		// the physics hull runs a few cm outside the skin: past the last structure the track crosses, allow 6 cm of soft tissue to the
		// skin [VERIFY: back muscle + skin behind the spine, ours] so the channel does not leave the body's shell
		if (Hits.Num() > 0)
		{
			float LastOut = 0.f;
			for (const FOwStructureHit& H : Hits) { LastOut = FMath::Max(LastOut, H.OutCm); }
			Out.BodyCm = FMath::Clamp(LastOut + 6.f, 4.f, Out.BodyCm);
		}

		const float M = R.MassG * 1e-3f;                       // kg
		const float D = R.DiameterMm * 1e-3f;                  // m
		const float LoverD = R.LengthMm / FMath::Max(R.DiameterMm, 1.f);
		float V = R.SpeedMs;
		Out.EnergyInJ = 0.5f * M * V * V;
		// yaw onset: a full-metal-jacket rifle bullet runs a straight "narrow channel" before it yaws, "typically 15-25 cm", the 7.62 mm
		// AK-47's 15-20 cm (ICRC, Giannou & Baldan 2009, War Surgery vol. 1, ch. 3.3, PDF p. 67); the 7.62 mm NATO wound profile shows
		// the permanent cavity growing from ~15 cm and tumbling at 20-25 cm (Powers & Robertson 2005, Oral Maxillofac Surg Clin N Am
		// 17:251-259, after Fackler's wound profile). Ball: 15 cm. Penetrator: 20 cm, mid-range [VERIFY: no profile for this class].
		// Expanding and frangible rounds do not yaw.
		float Onset = R.Construction == EConstruction::Penetrator ? 20.f : 15.f;
		const bool bCanYaw = R.Construction == EConstruction::Ball || R.Construction == EConstruction::Penetrator;
		const float Step = 0.5f;
		bool bInBone = false;
		float BoneJ = 0.f, BoneAt = 0.f;
		float YawStart = -1.f;
		FVector BoneDirLast = Dir;
		for (float X = 0.f; X < Out.BodyCm; X += Step)
		{
			FSample S;
			S.DepthCm = X;
			// the layer: a structure if the trace puts one here (the latest-entered wins: a vessel inside an organ), else skin / fat / muscle
			for (int32 I = 0; I < Hits.Num(); ++I) { if (X >= Hits[I].InCm && X <= Hits[I].OutCm) { S.Part = Hits[I].Part; S.Tissue = Hits[I].Tissue; } }
			const float Exit = Out.BodyCm - X;
			if (S.Part == INDEX_NONE) { S.Tissue = EOwTissue::Muscle; }
			float Rho; bool bElastic;
			TissueOf(S.Tissue, Rho, bElastic);
			if (S.Part == INDEX_NONE && (X < 0.3f || Exit < 0.3f)) { Rho = 1.09f; }                // skin 1.09 (Woodard & White 1986) [VERIFY: 3 mm thickness]
			else if (S.Part == INDEX_NONE && (X < 1.5f || Exit < 1.5f)) { Rho = 0.95f; }           // adipose 0.95 (ICRU 44) [VERIFY: 1.2 cm thickness varies widely]
			// a bone strike destabilises the round: it begins to turn within a couple of cm
			const bool bBone = S.Tissue == EOwTissue::Bone;
			if (bBone && bCanYaw && YawStart < 0.f) { Onset = FMath::Min(Onset, X + 2.f); }
			float Yaw = 0.f;
			if (bCanYaw && X >= Onset)
			{
				if (YawStart < 0.f) { YawStart = X; }
				Yaw = FMath::Min((X - YawStart) / 8.f, 1.f) * 90.f;   // broadside over ~8 cm, then on toward base-first: the bullet "tumbles, turning a full 270" and ends tail first (ICRC 2009 ch. 3.3, fig. 3.14) [VERIFY: the 8 cm rate]
				if (X - YawStart > 14.f) { Yaw = 90.f + FMath::Min((X - YawStart - 14.f) / 10.f, 1.f) * 70.f; }   // and on toward base-first
			}
			S.YawDeg = Yaw;
			const float SinY = FMath::Sin(FMath::DegreesToRadians(FMath::Min(Yaw, 180.f)));
			// presented area and drag: nose-on to broadside; an expanding round opens to ~1.8 calibres over its first 3 cm [VERIFY]
			float Dia = D;
			if (R.Construction == EConstruction::Expanding) { Dia = D * FMath::Lerp(1.f, 1.8f, FMath::Clamp(X / 3.f, 0.f, 1.f)); }
			const float Area = PI * FMath::Square(Dia * 0.5f) * (1.f + SinY * (LoverD * 4.f / PI - 1.f));
			const float Cd = 0.30f + 0.70f * SinY + (R.Construction == EConstruction::Expanding ? 0.4f : 0.f);   // [VERIFY]
			const float DvDx = -(Rho * 1000.f * Cd * Area) / (2.f * M) * V;                          // per metre
			const float Vn = FMath::Max(V + DvDx * (Step * 0.01f), 0.f);
			S.JPerCm = 0.5f * M * (V * V - Vn * Vn) / Step;
			V = Vn;
			S.SpeedMs = V;
			// permanent cavity (crush): in the narrow channel "a diameter about 1.5 times the calibre" (ICRC 2009 ch. 3.3, PDF p. 67);
			// yawed, the crush is "the diameter of the bullet or fragment, up to the long axis" (Univ. of Utah WebPath, Firearms Tutorial,
			// "Ballistics", terminal ballistics item 1)
			const float CalCm = Dia * 100.f;
			S.PermRcm = 0.5f * (1.5f * CalCm + SinY * FMath::Max(R.LengthMm * 0.1f - 1.5f * CalCm, 0.f));
			// temporary cavity (stretch): its volume "is proportional to the kinetic energy dissipated" (ICRC 2009 ch. 3.4.2, PDF p. 74), so
			// its radius goes with the square root of the energy left per cm; scaled so the high-energy maximum falls inside "10 and 15
			// times the calibre" in diameter (same, PDF p. 67 and 74) and capped there. 0.30 cm/sqrt(J/cm): ~400 J/cm -> 6 cm radius, 14
			// calibres [VERIFY: the constant is our fit to that range]. Smaller in light, compressible lung [VERIFY: 0.6].
			S.TempRcm = FMath::Min(0.30f * FMath::Sqrt(FMath::Max(S.JPerCm, 0.f)), 7.5f * CalCm) * (S.Tissue == EOwTissue::Lung ? 0.6f : 1.f);
			// what is lost: elastic tissue keeps "relatively little residual damage after stretch" (ICRC 3.4.3); inelastic tissue shatters
			// in it - here out to 55 % of the stretch radius [VERIFY: the fraction is ours, no published figure]
			S.DamageRcm = bElastic ? S.PermRcm + 0.08f * S.TempRcm : FMath::Max(S.PermRcm, 0.55f * S.TempRcm);
			if (bBone) { S.DamageRcm = FMath::Max(S.DamageRcm, S.PermRcm * 2.f); }
			if (S.TempRcm > Out.PeakTempRcm) { Out.PeakTempRcm = S.TempRcm; Out.PeakTempAtCm = X; }
			// bone: track the energy it took, and throw fragments when the round leaves it
			if (bBone) { if (!bInBone) { BoneAt = X; BoneJ = 0.f; } bInBone = true; BoneJ += S.JPerCm * Step; }
			else if (bInBone)
			{
				bInBone = false;
				// bone fragments become secondary missiles (ICRC 2009 ch. 3.4.5, PDF p. 79; Utah WebPath "Ballistics"); the count is ours [VERIFY]
				const int32 N = FMath::Clamp(FMath::RoundToInt(BoneJ / 40.f), 2, 12);
				FRandomStream Rs(int32(BoneAt * 131.f) + N);
				for (int32 K = 0; K < N; ++K)
				{
					FFragment F;
					F.From = Entry + Dir * X;
					F.Dir = FMath::VRandCone(Dir, FMath::DegreesToRadians(35.f), FMath::DegreesToRadians(35.f));
					F.Dir = (F.Dir + Rs.VRand() * 0.15f).GetSafeNormal();
					F.RangeCm = FMath::Min(Rs.FRandRange(2.f, 3.f + BoneJ / 60.f), FMath::Max(Out.BodyCm - X - 1.f, 0.5f));   // they stay in the body
					F.SizeCm = Rs.FRandRange(0.25f, 0.9f);
					Out.Fragments.Add(F);
				}
			}
			Out.Samples.Add(S);
			Out.TrackCm = X + Step;
			if (V < 60.f) { break; }   // it stops here [VERIFY: no sourced residual-velocity floor for leaving through skin]
		}
		Out.bExit = Out.TrackCm >= Out.BodyCm - 0.01f && V >= 60.f;
		Out.YawOnsetCm = YawStart;
		Out.EnergyLeftJ = 0.5f * M * V * V;
		Out.Exit = Entry + Dir * Out.TrackCm;

		// per structure: what happened to it, and its clock
		auto MaxDamage = [&Out](float A, float B) { float Mx = 0.f; for (const FSample& S : Out.Samples) { if (S.DepthCm >= A && S.DepthCm <= B) { Mx = FMath::Max(Mx, S.DamageRcm); } } return Mx; };
		auto MaxTemp = [&Out](float A, float B) { float Mx = 0.f; for (const FSample& S : Out.Samples) { if (S.DepthCm >= A && S.DepthCm <= B) { Mx = FMath::Max(Mx, S.TempRcm); } } return Mx; };
		float InvClock = 0.f;
		auto Add = [&](const FOwStructureHit& H, bool bFrag)
		{
			FEvent E;
			E.Part = H.Part; E.Label = H.Label; E.Tissue = H.Tissue; E.InCm = H.InCm; E.OutCm = H.OutCm; E.bFragments = bFrag;
			const float Dmg = bFrag ? 0.4f : MaxDamage(H.InCm, H.OutCm);
			const float Tmp = bFrag ? 0.f : MaxTemp(H.InCm, H.OutCm);
			E.DamageRcm = Dmg;
			const bool bThrough = H.OutCm <= Out.TrackCm;
			const FString How = bFrag ? TEXT("struck by bone fragments") : (bThrough ? TEXT("perforated") : TEXT("penetrated, round lodged"));
			// clocks, seconds to incapacitation from this alone. CNS: "Immediate incapacitation may occur with gunshot wounds to the brain
			// and upper cervical cord" (Univ. of Utah WebPath, Firearms Tutorial, "Handgun Ballistics"); unless the CNS is hit,
			// incapacitation "can take a long time" (Patrick, FBI 1989). Heart / aorta: 10-15 s of brain oxygen (Patrick 1989). Bleeds:
			// time to lose 2.0 l (ICRC Class IV) at the flow through the structure (Guyton & Hall, table 17-1) - see ClockFromFlow.
			const float Opened = FMath::Clamp(Dmg / 6.f, 0.15f, 0.8f);   // share of a solid organ's flow the wound opens [VERIFY: ours]
			switch (H.Tissue)
			{
			case EOwTissue::Brain: E.Injury = FString::Printf(TEXT("%s; destroyed along the track (%.1f cm channel)"), *How, Dmg * 2.f); E.ClockS = 0.f; break;
			case EOwTissue::Cord:
			{
				// cervical cord (the pieces riding neck_* / head): immediate (WebPath, above). Thoracic and upper lumbar: paraplegia - the legs
				// go at once, consciousness does not [VERIFY: clinical framing ours]
				const bool bCut = Dmg >= 0.6f;
				const FName Bone = Anat && Anat->GetParts().IsValidIndex(H.Part) ? Anat->GetParts()[H.Part].Bone : NAME_None;
				const bool bCervical = Bone.ToString().StartsWith(TEXT("neck")) || Bone == TEXT("head");
				E.Injury = bCut ? (bCervical ? TEXT("transected (cervical)") : TEXT("transected; paraplegia")) : TEXT("contused");
				E.ClockS = bCut && bCervical ? 0.f : -1.f;
				break;
			}
			case EOwTissue::Bone: E.Injury = bFrag ? TEXT("chipped") : (Dmg > 1.2f ? TEXT("comminuted fracture, fragments driven forward") : TEXT("fractured")); break;
			case EOwTissue::Cartilage: E.Injury = bFrag ? TEXT("struck by fragments") : TEXT("fractured"); break;
			// heart: a fluid-filled organ "may even explode" in the cavity (ICRC 3.4.3); either way 10-15 s (Patrick 1989)
			case EOwTissue::Heart: E.Injury = Tmp > 3.f ? TEXT("ruptured by the temporary cavity") : How; E.ClockS = Tmp > 3.f ? 10.f : 13.f; break;
			// lung: haemopneumothorax; low-pressure pulmonary bleeding, most such chest wounds are managed with a chest drain alone (ICRC
			// War Surgery vol. 2, chest chapter) [VERIFY: 300 s is ours]
			case EOwTissue::Lung: E.Injury = How + TEXT("; haemopneumothorax"); E.ClockS = 300.f; break;
			case EOwTissue::Liver: E.Injury = FString::Printf(TEXT("lacerated, %.0f cm stellate tear"), FMath::Max(Dmg * 2.f, 1.f)); E.ClockS = ClockFromFlow(1350.f * Opened); break;   // liver 1350 ml/min (Guyton)
			case EOwTissue::Spleen: E.Injury = FString::Printf(TEXT("lacerated, %.0f cm tear"), FMath::Max(Dmg * 2.f, 1.f)); E.ClockS = ClockFromFlow(250.f * Opened * 2.f); break;   // ~5 % of output [VERIFY: spleen not in Guyton's table]
			case EOwTissue::Kidney: E.Injury = FString::Printf(TEXT("lacerated, %.0f cm tear"), FMath::Max(Dmg * 2.f, 1.f)); E.ClockS = ClockFromFlow(550.f * Opened * 2.f); break;   // half of 1100 ml/min (Guyton)
			case EOwTissue::Pancreas: E.Injury = How; E.ClockS = 900.f; break;   // [VERIFY: no flow figure in Guyton's table; slow]
			case EOwTissue::Gut: case EOwTissue::Bowel: E.Injury = How + TEXT("; contamination"); E.ClockS = -1.f; break;   // kills by sepsis over hours-days (ICRC)
			case EOwTissue::Bladder: E.Injury = How; break;
			case EOwTissue::Airway: E.Injury = How; E.ClockS = 600.f; break;   // [VERIFY]
			case EOwTissue::Muscle: E.Injury = How; break;
			case EOwTissue::Artery:
			{
				// a transected artery bleeds through an open end with no downstream resistance: taken as 3x its normal flow [VERIFY: ours].
				// Normal flows: aorta = cardiac output 5000 ml/min (Guyton); common carotid ~360 ml/min (~6 ml/s, Holdsworth et al. 1999,
				// Physiol Meas 20:219-240) [VERIFY: from memory]; subclavian, common iliac, femoral ~ the arm / leg flow at rest,
				// 300-500 ml/min [VERIFY: no single source to hand]. The aorta is clocked as the heart (Patrick 1989).
				const bool bCut = Dmg >= 0.5f;
				E.Injury = bCut ? TEXT("transected") : TEXT("lacerated");
				float Flow = 350.f;
				if (H.Label.Contains(TEXT("aorta"))) { E.ClockS = bCut ? 12.f : ClockFromFlow(5000.f * 0.5f); break; }
				else if (H.Label.Contains(TEXT("carotid"))) { Flow = 360.f; }
				else if (H.Label.Contains(TEXT("subclavian"))) { Flow = 350.f; }
				else if (H.Label.Contains(TEXT("iliac"))) { Flow = 500.f; }
				else if (H.Label.Contains(TEXT("femoral"))) { Flow = 300.f; }
				E.ClockS = ClockFromFlow(Flow * (bCut ? 3.f : 1.f));
				break;
			}
			case EOwTissue::Vein:
			{
				// veins bleed at low pressure: taken at their normal flow when transected, half when lacerated [VERIFY: ours]. Inferior vena
				// cava ~ two thirds of venous return, ~3300 ml/min [VERIFY: share]; superior cava the rest; jugular ~ carotid inflow 360;
				// subclavian vein ~ arm flow 350 [VERIFY].
				const bool bCut = Dmg >= 0.6f;
				E.Injury = bCut ? TEXT("transected") : TEXT("lacerated");
				float Flow = 300.f;
				if (H.Label.Contains(TEXT("cava"))) { Flow = 3300.f; }
				else if (H.Label.Contains(TEXT("jugular"))) { Flow = 360.f; }
				else if (H.Label.Contains(TEXT("subclavian"))) { Flow = 350.f; }
				E.ClockS = ClockFromFlow(Flow * (bCut ? 1.f : 0.5f));
				break;
			}
			}			if (E.ClockS == 0.f) { Out.bImmediate = true; if (Out.Cause.IsEmpty()) { Out.Cause = FString::Printf(TEXT("%s %s"), *E.Label, *E.Injury); } }
			else if (E.ClockS > 0.f) { InvClock += 1.f / E.ClockS; }
			Out.Events.Add(E);
		};
		TSet<int32> Seen;
		for (const FOwStructureHit& H : Hits) { if (H.InCm < Out.TrackCm && H.OutCm > -1.f) { Add(H, false); Seen.Add(H.Part); } }
		// what the bone fragments reach that the round did not
		if (Anat)
		{
			for (const FFragment& F : Out.Fragments)
			{
				TArray<FOwStructureHit> Fh;
				Anat->Trace(F.From, F.Dir, F.RangeCm, Fh);
				for (const FOwStructureHit& H : Fh) { if (!Seen.Contains(H.Part) && H.Tissue != EOwTissue::Bone) { Seen.Add(H.Part); Add(H, true); } }
			}
		}
		Out.ClockS = Out.bImmediate ? 0.f : (InvClock > 0.f ? 1.f / InvClock : -1.f);
		if (Out.Cause.IsEmpty())
		{
			const FEvent* Worst = nullptr;
			for (const FEvent& E : Out.Events) { if (E.ClockS > 0.f && (!Worst || E.ClockS < Worst->ClockS)) { Worst = &E; } }
			if (Worst) { Out.Cause = FString::Printf(TEXT("haemorrhage from %s (%s)"), *Worst->Label, *Worst->Injury); }
		}

		// the note
		TArray<FString>& N = Out.Note;
		const FString EntryAt = Region(Body, Entry);
		N.Add(FString::Printf(TEXT("GSW x1, high-velocity rifle (%.1f mm, %.0f m/s at the skin, %.0f J)."), R.DiameterMm, R.SpeedMs, Out.EnergyInJ));
		N.Add(FString::Printf(TEXT("Entry: %s, %.1f cm round defect with abrasion collar."), *EntryAt, R.DiameterMm * 0.1f));
		N.Add(FString::Printf(TEXT("Track: %.0f cm%s%s."), Out.TrackCm, Out.YawOnsetCm >= 0.f ? *FString::Printf(TEXT(", round yawing from %.0f cm"), Out.YawOnsetCm) : TEXT(", no yaw"),
			Out.PeakTempRcm > 0.f ? *FString::Printf(TEXT(", temporary cavity to %.1f cm radius at %.0f cm"), Out.PeakTempRcm, Out.PeakTempAtCm) : TEXT("")));
		int32 K = 1;
		for (const FEvent& E : Out.Events)
		{
			N.Add(FString::Printf(TEXT("  %d. %s%s: %s."), K++, *E.Label.Left(1).ToUpper(), *(E.Label.Mid(1) + (E.bFragments ? TEXT(" (secondary)") : TEXT(""))), *E.Injury));
		}
		if (Out.Fragments.Num() > 0) { N.Add(FString::Printf(TEXT("Secondary bone fragments: %d."), Out.Fragments.Num())); }
		if (Out.bExit)
		{
			const float ExitR = FMath::Max(Out.Samples.Num() ? Out.Samples.Last().PermRcm : 0.5f, R.DiameterMm * 0.08f) * (Out.YawOnsetCm >= 0.f ? 2.f : 1.2f);
			N.Add(FString::Printf(TEXT("Exit: %s, %.1f cm %s."), *Region(Body, Out.Exit), ExitR * 2.f, Out.YawOnsetCm >= 0.f ? TEXT("stellate, everted") : TEXT("slit-like")));
		}
		else { N.Add(TEXT("No exit: round retained.")); }
		if (Out.bImmediate) { N.Add(FString::Printf(TEXT("Assessment: immediate incapacitation (%s)."), *Out.Cause)); }
		else if (Out.ClockS > 0.f) { N.Add(FString::Printf(TEXT("Assessment: %s; incapacitation est. %s."), *Out.Cause, Out.ClockS < 120.f ? *FString::Printf(TEXT("%.0f s"), Out.ClockS) : *FString::Printf(TEXT("%.0f min"), Out.ClockS / 60.f))); }
		else { N.Add(TEXT("Assessment: no immediately life-threatening injury on this track.")); }
		return true;
	}

	const FProfile* Last(const AActor* Body) { return GLast.Find(Body); }
	void Remember(const AActor* Body, const FProfile& P)
	{
		GLast.Add(Body, P);
		if (CvWoundLog.GetValueOnGameThread() != 0) { for (const FString& L : P.Note) { UE_LOG(LogTheRange, Display, TEXT("OW wound: %s"), *L); } }
	}
}

// ----------------------------------------------------------------------------------------------------------------- visuals

AOverwatchWoundFx::AOverwatchWoundFx()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubF(TEXT("/Engine/BasicShapes/Cube.Cube"));
	CylMesh = CylF.Object; SphereMesh = SphF.Object; CubeMesh = CubF.Object;
}

AOverwatchWoundFx* AOverwatchWoundFx::Spawn(ARollOpp* InOpp, const OverwatchWound::FProfile& P)
{
	if (!InOpp || CvWoundFx.GetValueOnGameThread() == 0 || P.Samples.Num() == 0) { return nullptr; }
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AOverwatchWoundFx* Fx = InOpp->GetWorld()->SpawnActor<AOverwatchWoundFx>(P.Entry, FRotator::ZeroRotator, Sp);
	if (!Fx) { return nullptr; }
	Fx->Opp = InOpp;
	Fx->Prof = P;
	Fx->StartHealth = InOpp->GetHealth();
	Fx->Build();
	return Fx;
}

UStaticMeshComponent* AOverwatchWoundFx::Piece(UStaticMesh* Mesh, UMaterialInterface* Mat, const FVector& At)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	if (Mat) { C->SetMaterial(0, Mat); }
	C->SetupAttachment(GetRootComponent());
	C->RegisterComponent();
	C->SetWorldLocation(At);
	C->SetVisibility(false);
	// ride the body: attach to the bone nearest this point, keeping where it is now
	if (ARollOpp* O = Opp.Get()) { if (USkeletalMeshComponent* M = O->GetMesh()) { C->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform, M->FindClosestBone(At)); } }
	return C;
}

void AOverwatchWoundFx::Build()
{
	UMaterialInterface* Tissue = OverwatchTissueMaster();
	UMaterialInterface* Glass = OverwatchXrayGlass();
	// the channel: the permanent cavity, a ragged clot-dark lumen. Every 0.5 cm an irregular blob as wide as the crush there (the
	// profile's permanent-cavity radius), jittered in size, shape and position so the wall reads torn, not drilled; wet, not lit up.
	UMaterialInstanceDynamic* Ch = Tissue ? UMaterialInstanceDynamic::Create(Tissue, this) : nullptr;
	if (Ch)
	{
		Ch->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.075f, 0.006f, 0.005f));
		Ch->SetVectorParameterValue(TEXT("SubColor"), FLinearColor(0.35f, 0.015f, 0.01f));
		Ch->SetScalarParameterValue(TEXT("Rough"), 0.06f);
		Ch->SetScalarParameterValue(TEXT("Sheen"), 0.9f);
		Ch->SetScalarParameterValue(TEXT("Pores"), 0.55f);
		Ch->SetScalarParameterValue(TEXT("Spec"), 0.6f);
		Ch->SetScalarParameterValue(TEXT("Glow"), 0.f);
	}
	FRandomStream Rs(int32(Prof.TrackCm * 977.f) + Prof.Samples.Num());
	const FVector Side = FVector::CrossProduct(Prof.Dir, FVector::UpVector).GetSafeNormal();
	const FVector Up2 = FVector::CrossProduct(Side, Prof.Dir).GetSafeNormal();
	for (int32 I = 0; I < Prof.Samples.Num(); ++I)
	{
		const OverwatchWound::FSample& S = Prof.Samples[I];
		FSeg G;
		G.Depth = S.DepthCm; G.Rt = S.TempRcm;
		G.R = FMath::Max(S.PermRcm, 0.4f) * Rs.FRandRange(0.8f, 1.3f);
		const FVector Off = (Side * Rs.FRandRange(-1.f, 1.f) + Up2 * Rs.FRandRange(-1.f, 1.f)) * G.R * 0.25f;
		const FVector At = Prof.Entry + Prof.Dir * (S.DepthCm + 0.25f) + Off;
		G.Channel = Piece(SphereMesh, Ch, At);
		G.Channel->SetWorldRotation(FRotationMatrix::MakeFromZ(Prof.Dir).Rotator() + FRotator(0.f, 0.f, Rs.FRandRange(0.f, 360.f)));
		G.Channel->SetWorldScale3D(FVector(G.R * Rs.FRandRange(0.016f, 0.024f), G.R * Rs.FRandRange(0.016f, 0.024f), FMath::Max(G.R * 0.02f, 0.012f)));
		Segs.Add(G);
	}	// bone fragments
	UMaterialInstanceDynamic* Bn = Tissue ? UMaterialInstanceDynamic::Create(Tissue, this) : nullptr;
	if (Bn) { Bn->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.85f, 0.8f, 0.68f)); Bn->SetScalarParameterValue(TEXT("Rough"), 0.5f); Bn->SetScalarParameterValue(TEXT("Glow"), 2.f); }   // hot specks: at 0.3 the 3-9 mm chips vanished among the bones
	for (const OverwatchWound::FFragment& F : Prof.Fragments)
	{
		FFrag Fr;
		Fr.From = F.From; Fr.Dir = F.Dir; Fr.Range = F.RangeCm;
		Fr.AtCm = FVector::DotProduct(F.From - Prof.Entry, Prof.Dir);
		Fr.C = Piece(CubeMesh, Bn, F.From);
		Fr.C->SetWorldScale3D(FVector(F.SizeCm, F.SizeCm * 0.6f, F.SizeCm * 0.4f) * 0.01f);
		Fr.C->SetWorldRotation(FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), 0.f));
		Frags.Add(Fr);
	}
}

void AOverwatchWoundFx::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ARollOpp* O = Opp.Get();
	if (!O) { Destroy(); return; }
	const double Now = FPlatformTime::Seconds();
	if (RevealAt < 0.0)
	{
		if (!(O->IsDead() || O->GetHealth() < StartHealth - 0.01f)) { return; }
		RevealAt = Now;
		// the wound on the anatomy: each struck structure opens along the channel and is torn out to its damage radius
		if (UOverwatchAnatomyComponent* A = UOverwatchAnatomyComponent::Find(O))
		{
			TMap<int32, float> Tear;
			float Cut = 0.f;
			for (const OverwatchWound::FSample& S : Prof.Samples) { Cut = FMath::Max(Cut, S.PermRcm); }
			for (const OverwatchWound::FEvent& E : Prof.Events) { if (E.Part != INDEX_NONE) { Tear.Add(E.Part, FMath::Max(E.DamageRcm, Cut)); } }
			A->SetWound(Prof.Entry, Prof.Exit, FMath::Max(Cut * 0.8f, 0.5f), Tear, FMath::Max(Prof.PeakTempRcm, 1.f));
		}
	}
	const float T = float(Now - RevealAt);
	const float Run = 2.4f;                                       // the channel opens behind the round over the cam's wound beat
	const float Reach = FMath::Clamp(T / Run, 0.f, 1.f) * Prof.TrackCm;
	for (FSeg& G : Segs)
	{
		const bool bOn = G.Depth <= Reach;
		if (G.Channel && bOn && !G.Channel->IsVisible()) { G.Channel->SetVisibility(true); }
	}
	// the temporary cavity, as the tissue itself: the anatomy along the track is pushed out from it and springs back, 3-4 pulsations
	// ("in biological tissues usually 3-4", ICRC 2009 ch. 3.3), here over ~1.4 s of real time (really milliseconds; the cam's slow
	// motion is the only way to see it). Pushed by 60 % of the profile's peak stretch radius [VERIFY: visual scale].
	if (UOverwatchAnatomyComponent* A = UOverwatchAnatomyComponent::Find(O))
	{
		const float Since = T - Prof.PeakTempAtCm / FMath::Max(Prof.TrackCm, 1.f) * Run;
		float Pulse = 0.f;
		if (Since > 0.f && Since < 1.4f) { Pulse = FMath::Abs(FMath::Sin(Since / 1.4f * 3.5f * PI)) * FMath::Exp(-Since * 2.2f); }
		A->SetStretch(Prof.PeakTempRcm * 0.6f * Pulse);
	}	for (FFrag& F : Frags)
	{
		if (!F.C || F.AtCm > Reach) { continue; }
		const float S = FMath::Clamp((T - F.AtCm / FMath::Max(Prof.TrackCm, 1.f) * Run) / 0.4f, 0.f, 1.f);
		if (!F.C->IsVisible()) { F.C->SetVisibility(true); F.C->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform); }
		if (S < 1.f) { F.C->SetWorldLocation(F.From + F.Dir * F.Range * S); }
		else if (!F.C->GetAttachParent() || F.C->GetAttachParent() == GetRootComponent())
		{
			if (USkeletalMeshComponent* M = O->GetMesh()) { F.C->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform, M->FindClosestBone(F.C->GetComponentLocation())); }
		}
	}
	if (!bBlood && Prof.bExit && Reach >= Prof.TrackCm)
	{
		bBlood = true;
		if (ARollGore* G = ARollGore::Get(GetWorld()))
		{
			// a fine fast cone, not one big slow puff: in the bullet-cam's frozen time the old 6 cm puffs sat on the exit as a flat disc
			G->MistBurst(Prof.Exit, Prof.Dir, 22, 350.f, 900.f, 2.2f, 0.9f, 22.f);
			G->Burst(Prof.Exit, Prof.Dir * 400.f, 10, 0.6f, 350.f);
		}
	}
}
