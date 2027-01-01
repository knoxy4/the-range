#include "RollCam.h"

#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Engine/Font.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

#include "RollGore.h"
#include "RollOpp.h"
#include "RollSfx.h"
#include "TheRange.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"

namespace
{
	TAutoConsoleVariable<int32> CvCam(TEXT("roll.Cam"), 1, TEXT("Kill-cam: 0 off, 1 fatal hits on something vital (and every third other kill), 2 every kill, 3 every hit."));
	TAutoConsoleVariable<float> CvCamCool(TEXT("roll.CamCool"), 5.f, TEXT("Seconds between kill-cams."));
	TAutoConsoleVariable<float> CvCamLongScale(TEXT("roll.CamLongScale"), 1.2f, TEXT("Kill-cam, shots past 60 m (overwatch): flight seconds per second of real ~700 m/s flight, before roll.CamSlow."));
TAutoConsoleVariable<float> CvCamLongMax(TEXT("roll.CamLongMax"), 2.0f, TEXT("Kill-cam, shots past 60 m: cap on that flight (seconds, before roll.CamSlow)."));
TAutoConsoleVariable<float> CvCamSlow(TEXT("roll.CamSlow"), 2.5f, TEXT("Scales how slow the kill-cam runs (2.5 = as tuned; the dilations in roll.CamFlightDil / CamWoundDil are for 2.5)."));

	// ---- unit-shape ray tests, in the piece's local space (basic shapes are 100 cm across)
	bool RaySphere(const FVector& O, const FVector& D, float& T)
	{
		const float B = FVector::DotProduct(O, D);
		const float C = O.SizeSquared() - 2500.f;
		const float Disc = B * B - C;
		if (Disc < 0.f) { return false; }
		T = -B - FMath::Sqrt(Disc);
		return T >= 0.f;
	}
	bool RayBox(const FVector& O, const FVector& D, float& T)
	{
		float T0 = 0.f, T1 = 1e9f;
		for (int32 A = 0; A < 3; ++A)
		{
			const float Oa = O[A], Da = D[A];
			if (FMath::Abs(Da) < 1e-6f) { if (FMath::Abs(Oa) > 50.f) { return false; } continue; }
			float Ta = (-50.f - Oa) / Da, Tb = (50.f - Oa) / Da;
			if (Ta > Tb) { Swap(Ta, Tb); }
			T0 = FMath::Max(T0, Ta); T1 = FMath::Min(T1, Tb);
			if (T0 > T1) { return false; }
		}
		T = T0;
		return true;
	}
	bool RayCyl(const FVector& O, const FVector& D, float& T)
	{
		// Infinite cylinder r 50 on Z, then clip to |z| <= 50; caps ignored (bones are long and thin).
		const float A = D.X * D.X + D.Y * D.Y;
		if (A < 1e-8f) { return false; }
		const float B = O.X * D.X + O.Y * D.Y;
		const float C = O.X * O.X + O.Y * O.Y - 2500.f;
		const float Disc = B * B - A * C;
		if (Disc < 0.f) { return false; }
		T = (-B - FMath::Sqrt(Disc)) / A;
		if (T < 0.f) { return false; }
		const float Z = O.Z + D.Z * T;
		return FMath::Abs(Z) <= 50.f;
	}
	bool RayPiece(const FRollAnatPiece& P, const FVector& WorldO, const FVector& WorldD, float& WorldT)
	{
		const FTransform& X = P.Xf;
		const FVector O = X.InverseTransformPosition(WorldO);
		FVector D = X.InverseTransformVector(WorldD); // scale folds in; renormalize and keep the ratio
		const float Len = D.Size();
		if (Len < 1e-6f) { return false; }
		D /= Len;
		float T = 0.f;
		bool bHit = false;
		switch (P.Shape)
		{
		case FRollAnatPiece::Sphere: bHit = RaySphere(O, D, T); break;
		case FRollAnatPiece::Box:    bHit = RayBox(O, D, T); break;
		case FRollAnatPiece::Cyl:    bHit = RayCyl(O, D, T); break;
		}
		if (!bHit) { return false; }
		WorldT = T / Len;
		return true;
	}

	FTransform Between(const FVector& A, const FVector& B, float Radius)
	{
		const FVector Axis = B - A;
		const float L = FMath::Max(Axis.Size(), 1.f);
		return FTransform(FRotationMatrix::MakeFromZ(Axis / L).ToQuat(), (A + B) * 0.5f, FVector(Radius * 2.f, Radius * 2.f, L) / 100.f);
	}
	FTransform Blob(const FVector& C, const FQuat& Q, const FVector& SizeCm)
	{
		return FTransform(Q, C, SizeCm / 100.f);
	}

	const TCHAR* Ordinal(int32 N)
	{
		static const TCHAR* Names[] = { TEXT("1st"), TEXT("2nd"), TEXT("3rd"), TEXT("4th"), TEXT("5th"), TEXT("6th"), TEXT("7th"), TEXT("8th"), TEXT("9th"), TEXT("10th"), TEXT("11th"), TEXT("12th") };
		return Names[FMath::Clamp(N - 1, 0, 11)];
	}

	FString RegionOf(USkeletalMeshComponent* Mesh, const FVector& P)
	{
		struct FR { const TCHAR* Bone; const TCHAR* Name; };
		static const FR Regions[] = {
			{ TEXT("head"), TEXT("head") }, { TEXT("neck_01"), TEXT("neck") },
			{ TEXT("spine_05"), TEXT("upper chest") }, { TEXT("spine_04"), TEXT("chest") }, { TEXT("spine_03"), TEXT("lower chest") },
			{ TEXT("spine_02"), TEXT("abdomen") }, { TEXT("spine_01"), TEXT("lower abdomen") }, { TEXT("pelvis"), TEXT("pelvis") },
			{ TEXT("clavicle_l"), TEXT("left shoulder") }, { TEXT("clavicle_r"), TEXT("right shoulder") },
			{ TEXT("upperarm_l"), TEXT("left upper arm") }, { TEXT("upperarm_r"), TEXT("right upper arm") },
			{ TEXT("lowerarm_l"), TEXT("left forearm") }, { TEXT("lowerarm_r"), TEXT("right forearm") },
			{ TEXT("hand_l"), TEXT("left hand") }, { TEXT("hand_r"), TEXT("right hand") },
			{ TEXT("thigh_l"), TEXT("left thigh") }, { TEXT("thigh_r"), TEXT("right thigh") },
			{ TEXT("calf_l"), TEXT("left shin") }, { TEXT("calf_r"), TEXT("right shin") },
			{ TEXT("foot_l"), TEXT("left foot") }, { TEXT("foot_r"), TEXT("right foot") },
		};
		float Best = 1e9f; const TCHAR* Name = TEXT("torso");
		for (const FR& R : Regions)
		{
			if (Mesh->GetBoneIndex(R.Bone) == INDEX_NONE) { continue; }
			const float D = FVector::DistSquared(Mesh->GetBoneLocation(R.Bone), P);
			if (D < Best) { Best = D; Name = R.Name; }
		}
		// Front/back from the body's facing.
		const FVector Fwd = Mesh->GetForwardVector();
		const FVector Centre = Mesh->GetBoneIndex(TEXT("spine_03")) != INDEX_NONE ? Mesh->GetBoneLocation(TEXT("spine_03")) : Mesh->GetComponentLocation();
		const float F = FVector::DotProduct(P - Centre, Fwd);
		return FString(Name) + (F < -6.f ? TEXT(", back") : TEXT(""));
	}
}

// ---------------------------------------------------------------- anatomy

void RollBuildAnatomy(USkeletalMeshComponent* Mesh, TArray<FRollAnatPiece>& Out)
{
	Out.Reset();
	if (!Mesh) { return; }
	auto Has = [Mesh](const TCHAR* B) { return Mesh->GetBoneIndex(B) != INDEX_NONE; };
	auto At = [Mesh](const TCHAR* B) { return Mesh->GetBoneLocation(B); };
	if (!Has(TEXT("pelvis")) || !Has(TEXT("spine_05")) || !Has(TEXT("head"))) { return; }

	// Body frame off the live pose: up the spine, forward where the pelvis faces, right across.
	const FVector Pelvis = At(TEXT("pelvis"));
	const FVector S1 = At(TEXT("spine_01")), S2 = At(TEXT("spine_02")), S3 = At(TEXT("spine_03")), S4 = At(TEXT("spine_04")), S5 = At(TEXT("spine_05"));
	const FVector Neck = Has(TEXT("neck_01")) ? At(TEXT("neck_01")) : S5 + (S5 - S4);
	const FVector Head = At(TEXT("head"));
	FVector UpV = (S5 - S1).GetSafeNormal();
	FVector FwdV = Mesh->GetForwardVector();
	// The mannequin's component forward is -Y in some rigs; the pelvis bone's facing is what we trust: take whichever of
	// the mesh axes is most perpendicular to the spine and points where the clavicles are not.
	FwdV = (FwdV - UpV * FVector::DotProduct(FwdV, UpV)).GetSafeNormal();
	FVector RightV = FVector::CrossProduct(UpV, FwdV).GetSafeNormal();
	if (Has(TEXT("clavicle_l")) && Has(TEXT("clavicle_r")))
	{
		const FVector Across = (At(TEXT("clavicle_r")) - At(TEXT("clavicle_l"))).GetSafeNormal();
		if (FVector::DotProduct(Across, RightV) < 0.f) { RightV = -RightV; FwdV = -FwdV; }
		// Forward is perpendicular to both; keep the one on the ribcage side (clavicles sit forward of the spine).
		const FVector ClavMid = (At(TEXT("clavicle_r")) + At(TEXT("clavicle_l"))) * 0.5f;
		FVector F2 = FVector::CrossProduct(RightV, UpV).GetSafeNormal();
		if (FVector::DotProduct(ClavMid - S5, F2) < 0.f) { F2 = -F2; }
		FwdV = F2;
		RightV = FVector::CrossProduct(UpV, FwdV).GetSafeNormal();
	}
	const float TL = FMath::Max((S5 - S1).Size(), 20.f);                  // torso length
	const float CW = Has(TEXT("clavicle_l")) ? FMath::Max((At(TEXT("clavicle_r")) - At(TEXT("clavicle_l"))).Size(), 15.f) * 1.35f : TL * 0.9f; // chest width
	const float K = TL / 42.f;                                            // size factor vs an average man
	const FQuat BodyQ = FRotationMatrix::MakeFromXZ(FwdV, UpV).ToQuat();

	const FLinearColor BoneC = TheRangeColor(236, 228, 205);
	const FLinearColor CartC = TheRangeColor(200, 205, 190);
	auto Add = [&Out](FRollAnatPiece::EShape Shape, FRollAnatPiece::EType Type, const FTransform& Xf, const TCHAR* Bone, const FString& Label, const TCHAR* Verb, const FLinearColor& C, float Cost, float Damage)
	{
		FRollAnatPiece P;
		P.Shape = Shape; P.Type = Type; P.Xf = Xf; P.OnBone = Bone; P.Label = Label; P.Verb = Verb; P.Color = C; P.Cost = Cost; P.Damage = Damage;
		Out.Add(P);
	};

	// Skull, jaw, brain.
	const FVector SkullC = Head + UpV * 9.f * K + FwdV * 1.5f * K;
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Bone, Blob(SkullC, BodyQ, FVector(17.f, 15.5f, 19.f) * K), TEXT("head"), TEXT("Skull"), TEXT("penetrated"), BoneC, 170.f, 20.f);
	Add(FRollAnatPiece::Box, FRollAnatPiece::Bone, Blob(Head + FwdV * 3.f * K + UpV * 1.5f * K, BodyQ, FVector(9.f, 10.f, 5.f) * K), TEXT("head"), TEXT("Jaw"), TEXT("shattered"), BoneC, 80.f, 10.f);
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Vital, Blob(SkullC, BodyQ, FVector(15.5f, 14.f, 17.f) * K), TEXT("head"), TEXT("Brain"), TEXT("destroyed"), TheRangeColor(205, 160, 165), 30.f, 100.f);
	// Spine: cervical / thoracic / lumbar, with the cord.
	const FVector Chain[] = { Pelvis, S1, S2, S3, S4, S5, Neck, Head };
	const TCHAR* ChainBones[] = { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"), TEXT("neck_01") };
	const TCHAR* ChainNames[] = { TEXT("Sacrum"), TEXT("Lumbar spine"), TEXT("Lumbar spine"), TEXT("Thoracic spine"), TEXT("Thoracic spine"), TEXT("Thoracic spine"), TEXT("Cervical spine") };
	for (int32 I = 0; I < 7; ++I)
	{
		const bool bCord = I >= 3; // thoracic and up: the cord ends it
		Add(FRollAnatPiece::Cyl, bCord ? FRollAnatPiece::Vital : FRollAnatPiece::Bone, Between(Chain[I], Chain[I + 1], 2.6f * K), ChainBones[I], ChainNames[I], bCord ? TEXT("cord severed") : TEXT("fractured"), BoneC, 130.f, bCord ? 100.f : 22.f);
	}
	// Ribs: ten pairs, three segments each, hung between the thoracic spine and the sternum.
	const FVector RibTop = S5 + UpV * 3.f * K, RibBot = S2 + UpV * 2.f * K;
	for (int32 I = 0; I < 10; ++I)
	{
		const float F = float(I) / 9.f;
		const float Shape = 0.55f + 0.45f * FMath::Sin(PI * (I + 1.5f) / 12.f);
		const float W = CW * 0.5f * Shape, Dp = CW * 0.40f * Shape;
		const FVector P = FMath::Lerp(RibTop, RibBot, F);
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const FVector R = RightV * float(Side);
			const FVector A = P + R * W * 0.25f - FwdV * Dp * 0.85f;
			const FVector B = P + R * W - FwdV * Dp * 0.05f - UpV * 1.f * K;
			const FVector C = P + R * W * 0.72f + FwdV * Dp * 0.80f - UpV * 2.5f * K;
			const FVector D = P + R * W * 0.10f + FwdV * Dp * 0.98f - UpV * 3.5f * K;
			const FString Name = FString::Printf(TEXT("%s %s rib"), Side < 0 ? TEXT("L") : TEXT("R"), Ordinal(I + 1));
			const TCHAR* Bone = F < 0.35f ? TEXT("spine_05") : (F < 0.7f ? TEXT("spine_04") : TEXT("spine_03"));
			Add(FRollAnatPiece::Cyl, FRollAnatPiece::Bone, Between(A, B, 1.1f * K), Bone, Name, TEXT("fractured"), BoneC, 90.f, 12.f);
			Add(FRollAnatPiece::Cyl, FRollAnatPiece::Bone, Between(B, C, 1.1f * K), Bone, Name, TEXT("fractured"), BoneC, 90.f, 12.f);
			Add(FRollAnatPiece::Cyl, FRollAnatPiece::Bone, Between(C, D, 1.0f * K), Bone, Name, TEXT("fractured"), I < 7 ? BoneC : CartC, 70.f, 10.f);
		}
	}
	// Sternum, clavicles, scapulae, pelvis.
	Add(FRollAnatPiece::Box, FRollAnatPiece::Bone, Blob(FMath::Lerp(RibTop, RibBot, 0.3f) + FwdV * CW * 0.40f - UpV * 2.f * K, BodyQ, FVector(2.f, 4.5f, TL * 0.42f) * FVector(K, K, 1.f)), TEXT("spine_04"), TEXT("Sternum"), TEXT("fractured"), BoneC, 120.f, 15.f);
	if (Has(TEXT("clavicle_l")) && Has(TEXT("upperarm_l")))
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const TCHAR* Cl = Side < 0 ? TEXT("clavicle_l") : TEXT("clavicle_r");
			const TCHAR* Ua = Side < 0 ? TEXT("upperarm_l") : TEXT("upperarm_r");
			const FVector Sh = At(Ua);
			Add(FRollAnatPiece::Cyl, FRollAnatPiece::Bone, Between(S5 + FwdV * CW * 0.3f + UpV * 2.f * K, Sh + FwdV * 3.f * K, 1.2f * K), Cl, Side < 0 ? TEXT("L clavicle") : TEXT("R clavicle"), TEXT("fractured"), BoneC, 90.f, 12.f);
			Add(FRollAnatPiece::Box, FRollAnatPiece::Bone, Blob(Sh - FwdV * CW * 0.22f - UpV * 7.f * K - RightV * float(Side) * 2.f * K, BodyQ, FVector(1.5f, 11.f, 14.f) * K), Cl, Side < 0 ? TEXT("L scapula") : TEXT("R scapula"), TEXT("fractured"), BoneC, 110.f, 12.f);
		}
	}
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const FQuat Q = FQuat(UpV, FMath::DegreesToRadians(-35.f * Side)) * BodyQ;
		Add(FRollAnatPiece::Box, FRollAnatPiece::Bone, Blob(Pelvis + RightV * float(Side) * CW * 0.26f + UpV * 2.f * K + FwdV * 2.f * K, Q, FVector(4.f, 13.f, 14.f) * K), TEXT("pelvis"), TEXT("Pelvis"), TEXT("fractured"), BoneC, 150.f, 16.f);
	}
	// Limbs: one long bone per segment (two in the forearm and shin, close enough).
	struct FLimb { const TCHAR* A; const TCHAR* B; const TCHAR* Name; float R; float Dmg; };
	const FLimb Limbs[] = {
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("L humerus"), 1.6f, 18.f }, { TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("R humerus"), 1.6f, 18.f },
		{ TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("L forearm"), 1.3f, 12.f }, { TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("R forearm"), 1.3f, 12.f },
		{ TEXT("thigh_l"), TEXT("calf_l"), TEXT("L femur"), 2.2f, 30.f }, { TEXT("thigh_r"), TEXT("calf_r"), TEXT("R femur"), 2.2f, 30.f },
		{ TEXT("calf_l"), TEXT("foot_l"), TEXT("L tibia"), 1.8f, 22.f }, { TEXT("calf_r"), TEXT("foot_r"), TEXT("R tibia"), 1.8f, 22.f },
	};
	for (const FLimb& L : Limbs)
	{
		if (!Has(L.A) || !Has(L.B)) { continue; }
		Add(FRollAnatPiece::Cyl, FRollAnatPiece::Bone, Between(At(L.A), At(L.B), L.R * K), L.A, L.Name, TEXT("shattered"), BoneC, 140.f, L.Dmg);
	}
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		const TCHAR* H = Side < 0 ? TEXT("hand_l") : TEXT("hand_r");
		const TCHAR* Ft = Side < 0 ? TEXT("foot_l") : TEXT("foot_r");
		if (Has(H)) { Add(FRollAnatPiece::Box, FRollAnatPiece::Bone, Blob(At(H), BodyQ, FVector(8.f, 4.f, 8.f) * K), H, Side < 0 ? TEXT("L hand") : TEXT("R hand"), TEXT("shattered"), BoneC, 60.f, 6.f); }
		if (Has(Ft)) { Add(FRollAnatPiece::Box, FRollAnatPiece::Bone, Blob(At(Ft) + FwdV * 6.f * K, BodyQ, FVector(14.f, 6.f, 5.f) * K), Ft, Side < 0 ? TEXT("L foot") : TEXT("R foot"), TEXT("shattered"), BoneC, 60.f, 6.f); }
	}

	// Organs, in the chest and belly. Heart left of centre; liver right; stomach and spleen left; kidneys at the back.
	const FVector ChestC = FMath::Lerp(S5, S3, 0.5f) + FwdV * CW * 0.16f;
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(ChestC - RightV * CW * 0.21f, BodyQ, FVector(CW * 0.26f, CW * 0.28f, TL * 0.56f)), TEXT("spine_04"), TEXT("Left lung"), TEXT("perforated"), TheRangeColor(176, 96, 104), 25.f, 40.f);
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(ChestC + RightV * CW * 0.21f, BodyQ, FVector(CW * 0.27f, CW * 0.29f, TL * 0.58f)), TEXT("spine_04"), TEXT("Right lung"), TEXT("perforated"), TheRangeColor(176, 96, 104), 25.f, 40.f);
	const FVector HeartC = FMath::Lerp(S4, S3, 0.35f) + FwdV * CW * 0.24f - RightV * CW * 0.07f;
	const FQuat HeartQ = FQuat(FwdV, FMath::DegreesToRadians(-30.f)) * BodyQ;
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Vital, Blob(HeartC, HeartQ, FVector(9.f, 10.f, 13.f) * K), TEXT("spine_03"), TEXT("Heart"), TEXT("ruptured"), TheRangeColor(118, 18, 26), 30.f, 100.f);
	Add(FRollAnatPiece::Cyl, FRollAnatPiece::Vital, Between(HeartC + UpV * 6.f * K, S1 + FwdV * 4.f * K, 1.3f * K), TEXT("spine_02"), TEXT("Aorta"), TEXT("transected"), TheRangeColor(150, 30, 40), 10.f, 100.f);
	Add(FRollAnatPiece::Box, FRollAnatPiece::Organ, Blob(FMath::Lerp(S3, S2, 0.55f) + FwdV * CW * 0.20f + RightV * CW * 0.16f, BodyQ, FVector(CW * 0.34f, CW * 0.52f, TL * 0.24f)), TEXT("spine_02"), TEXT("Liver"), TEXT("lacerated"), TheRangeColor(92, 30, 26), 30.f, 45.f);
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(FMath::Lerp(S3, S2, 0.65f) + FwdV * CW * 0.22f - RightV * CW * 0.16f, BodyQ, FVector(CW * 0.26f, CW * 0.30f, CW * 0.22f)), TEXT("spine_02"), TEXT("Stomach"), TEXT("perforated"), TheRangeColor(178, 128, 118), 15.f, 22.f);
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(FMath::Lerp(S3, S2, 0.5f) - FwdV * CW * 0.05f - RightV * CW * 0.30f, BodyQ, FVector(5.f, 7.f, 11.f) * K), TEXT("spine_02"), TEXT("Spleen"), TEXT("ruptured"), TheRangeColor(96, 28, 40), 15.f, 25.f);
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(FMath::Lerp(S2, S1, 0.4f) - FwdV * CW * 0.13f + RightV * float(Side) * CW * 0.17f, BodyQ, FVector(5.f, 6.f, 11.f) * K), TEXT("spine_02"), Side < 0 ? TEXT("Left kidney") : TEXT("Right kidney"), TEXT("lacerated"), TheRangeColor(122, 40, 44), 15.f, 28.f);
	}
	const FVector GutC = FMath::Lerp(S2, Pelvis, 0.55f) + FwdV * CW * 0.16f;
	for (int32 I = 0; I < 3; ++I)
	{
		Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(GutC + UpV * (float(I) - 1.f) * TL * 0.11f + FwdV * (I == 1 ? 2.f : 0.f) * K, BodyQ, FVector(CW * 0.40f, CW * 0.56f, TL * 0.14f)), TEXT("spine_01"), TEXT("Intestines"), TEXT("perforated"), TheRangeColor(196, 142, 128), 15.f, 15.f);
	}
	Add(FRollAnatPiece::Sphere, FRollAnatPiece::Organ, Blob(Pelvis + FwdV * CW * 0.20f - UpV * 2.f * K, BodyQ, FVector(7.f, 8.f, 6.f) * K), TEXT("pelvis"), TEXT("Bladder"), TEXT("ruptured"), TheRangeColor(200, 170, 120), 10.f, 15.f);
}

void RollEvaluateWound(USkeletalMeshComponent* Mesh, const TArray<FRollAnatPiece>& Anat, const FVector& Entry, const FVector& Dir, int32 Caliber, FRollWound& Out)
{
	Out = FRollWound();
	Out.Entry = Entry;
	Out.Dir = Dir;
	Out.Energy = Caliber == 3 ? 3400.f : (Caliber >= 2 ? 2000.f : 700.f); // 3 = .338 Norma 300 gr at 400-800 m (overwatch lane); pistol round: 10mm Auto 180 gr (was 9x19, 520 J)
	// Where the body ends along this line: trace the skin from the far side back.
	float Thickness = 28.f;
	if (Mesh)
	{
		FHitResult Back;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RollWoundExit), false);
		if (Mesh->LineTraceComponent(Back, Entry + Dir * 120.f, Entry + Dir * 1.f, Params))
		{
			Thickness = FMath::Clamp(float((Back.ImpactPoint - Entry) | Dir), 4.f, 120.f);
		}
	}
	// Everything the line passes through, by distance.
	struct FEv { int32 Piece; float T; };
	TArray<FEv> Events;
	for (int32 I = 0; I < Anat.Num(); ++I)
	{
		float T = 0.f;
		if (RayPiece(Anat[I], Entry - Dir * 2.f, Dir, T) && T - 2.f < Thickness + 2.f) { Events.Add({ I, FMath::Max(T - 2.f, 0.f) }); }
	}
	Events.Sort([](const FEv& A, const FEv& B) { return A.T < B.T; });
	// Spend the round's energy: tissue per cm, and each piece. Same-named pieces (rib segments, gut loops) count once.
	const float PerCm = Caliber == 3 ? 15.f : (Caliber >= 2 ? 13.f : 8.5f);
	const float DmgPerCm = Caliber == 3 ? 2.6f : (Caliber >= 2 ? 1.9f : 1.2f);
	float E = Out.Energy;
	float Walked = 0.f;
	float Stop = Thickness;
	TSet<FString> Seen;
	for (const FEv& Ev : Events)
	{
		const FRollAnatPiece& P = Anat[Ev.Piece];
		const float Tissue = FMath::Max(Ev.T - Walked, 0.f);
		E -= Tissue * PerCm;
		Walked = Ev.T;
		if (E <= 0.f) { Stop = Ev.T; break; }
		const bool bNew = !Seen.Contains(P.Label);
		Seen.Add(P.Label);
		Out.Pieces.Add(Ev.Piece);
		Out.At.Add(Ev.T);
		if (bNew)
		{
			FString Verb = P.Verb;
			if (P.Type == FRollAnatPiece::Bone && Caliber >= 2 && Verb == TEXT("fractured")) { Verb = TEXT("shattered"); }
			if (P.Type == FRollAnatPiece::Bone && Caliber == 1 && E < 220.f && Verb == TEXT("shattered")) { Verb = TEXT("fractured"); }
			Out.Lines.Add(FString::Printf(TEXT("%s — %s"), *P.Label, *Verb));
			Out.Damage += P.Damage * (P.Type == FRollAnatPiece::Organ && Caliber >= 2 ? 1.5f : 1.f);
			if (P.Type == FRollAnatPiece::Vital) { Out.bVital = true; }
		}
		E -= P.Cost * (Caliber >= 2 ? 0.75f : 1.f);
		if (E <= 0.f) { Stop = Ev.T + 1.f; break; }
	}
	if (E > 0.f) { E -= (Thickness - Walked) * PerCm; if (E <= 0.f) { Stop = Thickness - 1.f; } }
	Out.bExited = E > 0.f;
	Out.Length = FMath::Clamp(Out.bExited ? Thickness : Stop, 3.f, 120.f);
	Out.Damage += Out.Length * DmgPerCm;
	if (Mesh)
	{
		Out.EntryRegion = RegionOf(Mesh, Entry);
		Out.ExitRegion = RegionOf(Mesh, Entry + Dir * Out.Length);
	}
	if (Out.bExited) { Out.Lines.Add(FString::Printf(TEXT("Exit — %s"), *Out.ExitRegion)); }
	else { Out.Lines.Add(FString::Printf(TEXT("Round retained — %s"), *Out.ExitRegion)); }
}

// ---------------------------------------------------------------- the camera

namespace
{
	TAutoConsoleVariable<float> CvCamFlightDil(TEXT("roll.CamFlightDil"), 0.02f, TEXT("Kill-cam: world time dilation while the round flies, at roll.CamSlow 2.5 (scaled by 2.5 / CamSlow)."));
	TAutoConsoleVariable<float> CvCamWoundDil(TEXT("roll.CamWoundDil"), 0.012f, TEXT("Kill-cam: world time dilation inside the body and through the last exit, at roll.CamSlow 2.5."));
	TAutoConsoleVariable<float> CvBurstWindow(TEXT("roll.BurstWindow"), 0.6f, TEXT("Draco rounds this close together (s) are one burst; a burst's hits are held this long for the kill-cam to claim."));
	TAutoConsoleVariable<float> CvCamHoldDist(TEXT("roll.CamHoldDist"), 140.f, TEXT("Kill-cam hold (gore6): cm from the middle of the body (head to hips), 90-160, cut by a clearance sweep. The whole upper body in frame, the wound in the upper third, the pad and the lamp post behind."));
	TAutoConsoleVariable<float> CvCamHoldFov(TEXT("roll.CamHoldFov"), 64.f, TEXT("Kill-cam hold: horizontal field of view."));
	TAutoConsoleVariable<float> CvCamHoldBias(TEXT("roll.CamHoldBias"), 1.f, TEXT("Kill-cam hold: 0 = the wound sits on the upper-third line, 1 = the frame is centred on the head-to-hips middle."));
	TAutoConsoleVariable<float> CvCamOrbit(TEXT("roll.CamOrbit"), 15.f, TEXT("Kill-cam hold: orbit speed round the body, degrees per real second, wound side first (0.3 s still on every new round's arrival)."));
	TAutoConsoleVariable<float> CvCamHoldSecs(TEXT("roll.CamHoldSecs"), 2.5f, TEXT("Kill-cam: real seconds of hold after the last round has left the body."));
	TAutoConsoleVariable<int32> CvPoolCam(TEXT("roll.PoolCam"), 0, TEXT("Test: 1 = while no kill-cam runs, view the first downed body's pool from 40 cm above the pad, 1.5 m away."));
	TAutoConsoleVariable<float> CvCamOrbitMax(TEXT("roll.CamOrbitMax"), 25.f, TEXT("Kill-cam hold: the orbit never turns the eye more than this many degrees off its starting side (the wound stays in frame; at 15 deg/s it used to sweep 45 deg while a burst replayed and end on the body's profile)."));
TAutoConsoleVariable<int32> CvCamOnce(TEXT("roll.CamOnce"), 0, TEXT("Test: 1 = only the first kill gets a kill-cam; later kills apply at once (frame automation: the pool cam then has the stage to itself)."));
TAutoConsoleVariable<float> CvPoolCamDist(TEXT("roll.PoolCamDist"), 250.f, TEXT("Test: roll.PoolCam 1 stands this many cm from the downed body, eye 0.3 of that above the pad."));
TAutoConsoleVariable<int32> CvWoundCam(TEXT("roll.WoundCam"), 0, TEXT("Test: 1 = view the newest entry wound of the first wounded opp from 70 cm, looking a little below it (rivulet frames); 2 = the newest exit wound."));
	TAutoConsoleVariable<int32> CvBurstCam(TEXT("roll.BurstCam"), 1, TEXT("1 = a Draco burst is replayed round by round on the kill-cam, 0 = every round decides on its own."));
	TAutoConsoleVariable<float> CvBurstStretch(TEXT("roll.BurstStretch"), 8.f, TEXT("Kill-cam burst: cam seconds per second of real gap between rounds (the replay is slowed, not run at the dilation)."));
	TAutoConsoleVariable<int32> CvGoreShot(TEXT("roll.GoreShot"), 0, TEXT("Test: 1 = save screenshots at the kill-cam's beats (Saved/Screenshots/RollGore)."));
TAutoConsoleVariable<int32> CvHoldExit(TEXT("roll.CamHoldExit"), 0, TEXT("Test: 1 = the kill-cam hold sits on the EXIT side of the body (to check the exit wound in a frame)."));
	constexpr int32 MaxRounds = 6;
	constexpr float BurstGap = 0.2f;   // quiet this long after an armed burst and the cam starts

	float Slow() { return FMath::Max(CvCamSlow.GetValueOnGameThread(), 0.2f); }
	float DilFlight() { return FMath::Clamp(CvCamFlightDil.GetValueOnGameThread() * 2.5f / Slow(), 0.002f, 1.f); }
	float DilWound() { return FMath::Clamp(CvCamWoundDil.GetValueOnGameThread() * 2.5f / Slow(), 0.002f, 1.f); }
	float Smooth(float A) { A = FMath::Clamp(A, 0.f, 1.f); return A * A * (3.f - 2.f * A); }

	FName NearestBone(USkeletalMeshComponent* M, const FVector& P)
	{
		static const TCHAR* const Bones[] = { TEXT("head"), TEXT("neck_01"), TEXT("spine_05"), TEXT("spine_04"), TEXT("spine_03"), TEXT("spine_02"), TEXT("spine_01"), TEXT("pelvis"),
			TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r") };
		FName Best = NAME_None;
		double BestD = 1e18;
		for (const TCHAR* B : Bones)
		{
			if (M->GetBoneIndex(B) == INDEX_NONE) { continue; }
			const double D = FVector::DistSquared(M->GetBoneLocation(B), P);
			if (D < BestD) { BestD = D; Best = B; }
		}
		return Best;
	}
	FVector SideOf(const FVector& D)
	{
		FVector R = FVector::CrossProduct(FVector::UpVector, D).GetSafeNormal();
		return R.IsNearlyZero() ? FVector::RightVector : R;
	}
}

ARollKillCam::ARollKillCam()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Cam = CreateDefaultSubobject<UCameraComponent>(TEXT("Cam"));
	Cam->SetupAttachment(Root);
	Cam->FieldOfView = 50.f;
	Rand.Initialize(1337);
}

ARollKillCam* ARollKillCam::Get(UWorld* World, bool bCreate)
{
	if (!World) { return nullptr; }
	for (TActorIterator<ARollKillCam> It(World); It; ++It) { return *It; }
	if (!bCreate) { return nullptr; }
	ARollKillCam* C = World->SpawnActor<ARollKillCam>();
	if (C)
	{
		C->SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		C->CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		C->CylMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		C->ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
		C->BaseMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		C->XrayMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Xray.M_KotH_Xray"));
		C->CavityMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollCavity.M_RollCavity"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		C->FleshMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Flesh.M_KotH_Flesh"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UE_LOG(LogTheRange, Display, TEXT("ROLL cam: shapes %s %s %s %s, xray %s"), C->SphereMesh ? TEXT("ok") : TEXT("MISSING"), C->CubeMesh ? TEXT("ok") : TEXT("MISSING"), C->CylMesh ? TEXT("ok") : TEXT("MISSING"), C->ConeMesh ? TEXT("ok") : TEXT("MISSING"), C->XrayMat ? TEXT("ok") : TEXT("missing (run make_look; the skin will hide instead)"));
	}
	return C;
}

bool ARollKillCam::IsRunning(UWorld* World)
{
	ARollKillCam* C = Get(World, false);
	return C && C->Phase != EPhase::Idle;
}

bool ARollKillCam::Wants(const FRollWound& W, bool bKills, float Distance) const
{
	const int32 Mode = CvCam.GetValueOnGameThread();
	if (Mode <= 0 || Phase != EPhase::Idle || Distance < 250.f) { return false; }
	if (CvCamOnce.GetValueOnGameThread() > 0 && LastCamAt > 0.f) { return false; }
	if (GetWorld()->GetRealTimeSeconds() - LastCamAt < CvCamCool.GetValueOnGameThread()) { return false; }
	if (Mode >= 3) { return true; }
	if (!bKills) { return false; }
	if (Mode == 2) { return true; }
	return W.bVital || KillsSinceCam >= 2;
}

// ---------------------------------------------------------------- rounds in, hits out

void ARollKillCam::ApplyShot(const FRollShot& S)
{
	ARollOpp* O = S.Opp.Get();
	if (!O) { return; }
	const bool bWasDead = O->IsDead();
	O->TakeHit(S.Hit, S.Dir, S.Caliber, S.AnatNum > 0 ? S.Wound.Damage : -1.f);
	if (!bWasDead && O->IsDead()) { NoteKill(); }
	UE_LOG(LogTheRange, Display, TEXT("ROLL hit: %s dmg %.0f hp %.0f kills %d anat %d len %.0f at %.0f cm | %s"), *S.Hit.BoneName.ToString(), S.Wound.Damage, O->GetHealth(), S.bKills ? 1 : 0, S.AnatNum, S.Wound.Length, S.Hit.Distance, *FString::Join(S.Wound.Lines, TEXT(" | ")));
}

void ARollKillCam::OfferShot(AActor* InCar, ARollOpp* O, const FHitResult& InHit, const FVector& Origin, const FVector& Muzzle, const FVector& InDir, int32 Cal, const TCHAR* GunName, const FRollWound& W, int32 AnatNum, bool bBurstGun)
{
	FRollShot S;
	S.Opp = O; S.Muzzle = Muzzle; S.Origin = Origin; S.Dir = InDir.GetSafeNormal(); S.Hit = InHit; S.Wound = W; S.Caliber = Cal; S.AnatNum = AnatNum;
	S.T = GetWorld()->GetRealTimeSeconds();
	S.Bone = InHit.BoneName;
	if (USkeletalMeshComponent* M = O->GetMesh())
	{
		const int32 B = M->GetBoneIndex(S.Bone);
		S.EntryLocal = B != INDEX_NONE ? M->GetBoneTransform(B).InverseTransformPosition(InHit.ImpactPoint) : FVector::ZeroVector;
	}
	if (O->IsDead() || Phase != EPhase::Idle) { S.bKills = false; ApplyShot(S); return; }
	const bool bBurst = bBurstGun && CvBurstCam.GetValueOnGameThread() != 0;
	if (!bBurst)
	{
		S.bKills = O->GetHealth() <= W.Damage;
		if (Wants(W, S.bKills, InHit.Distance))
		{
			TArray<FRollShot> One;
			One.Add(S);
			Begin(InCar, One, GunName);
		}
		else { ApplyShot(S); }
		return;
	}
	// A burst gun: the round waits for the window. Another body's rounds go first.
	if (Held.Num() > 0 && Held[0].Opp.Get() != O) { ReleaseHeld(); }
	float Pending = 0.f;
	bool bVital = W.bVital;
	for (const FRollShot& H : Held) { Pending += H.Wound.Damage; bVital |= H.Wound.bVital; }
	S.bKills = O->GetHealth() - Pending <= W.Damage;
	Held.Add(S);
	HeldCar = InCar;
	HeldGun = GunName;
	if (!bArmed)
	{
		FRollWound Probe = W;
		Probe.bVital = bVital;
		bArmed = Wants(Probe, S.bKills, InHit.Distance);
	}
	if (bArmed && Held.Num() >= MaxRounds) { StartHeld(); }
}

void ARollKillCam::StartHeld()
{
	TArray<FRollShot> Burst = MoveTemp(Held);
	Held.Reset();
	bArmed = false;
	Begin(HeldCar.Get(), Burst, *HeldGun);
}

void ARollKillCam::ReleaseHeld()
{
	if (bArmed) { StartHeld(); return; }
	for (const FRollShot& S : Held) { ApplyShot(S); }
	Held.Reset();
}

void ARollKillCam::TickHeld()
{
	if (Held.Num() == 0) { return; }
	const float Now = GetWorld()->GetRealTimeSeconds();
	const float Win = FMath::Max(CvBurstWindow.GetValueOnGameThread(), 0.1f);
	if (bArmed)
	{
		if (Now - Held.Last().T >= BurstGap || Now - Held[0].T >= Win) { StartHeld(); }
		return;
	}
	while (Held.Num() > 0 && Now - Held[0].T > Win)
	{
		ApplyShot(Held[0]);
		Held.RemoveAt(0);
	}
}

FString ARollKillCam::Prefix(int32 Round) const
{
	return Rounds.Num() > 1 ? FString::Printf(TEXT("R%d "), Round + 1) : FString();
}

void ARollKillCam::AddLedger(const FString& Line)
{
	if (Ledger.Num() < 16 && !Ledger.Contains(Line)) { Ledger.Add(Line); }
}

FVector ARollKillCam::EntryOf(const FRound& R) const
{
	if (ARollOpp* O = Opp.Get())
	{
		if (USkeletalMeshComponent* M = O->GetMesh())
		{
			const int32 B = M->GetBoneIndex(R.Shot.Bone);
			if (B != INDEX_NONE) { return M->GetBoneTransform(B).TransformPosition(R.Shot.EntryLocal); }
		}
	}
	return R.Shot.Hit.ImpactPoint;
}

void ARollKillCam::Snap(const TCHAR* Tag)
{
	if (CvGoreShot.GetValueOnGameThread() <= 0 || ShotsTaken >= 40) { return; }
	FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/RollGore/%02d_%s.png"), ShotsTaken++, Tag), false, false);
}

void ARollKillCam::Begin(AActor* InCar, TArray<FRollShot>& Shots, const TCHAR* GunName)
{
	ARollOpp* O = Shots.Num() > 0 ? Shots[0].Opp.Get() : nullptr;
	if (!O || !InCar || !O->GetMesh())
	{
		for (const FRollShot& S : Shots) { ApplyShot(S); }
		return;
	}
	Car = InCar;
	Opp = O;
	// The other bodies within 4.5 m are hidden while the cam runs: a target standing between the eye and the wound filled the frame (gore v3 frames).
	HiddenOpps.Reset();
	for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It)
	{
		if (*It != O && !It->IsHidden() && FVector::Dist(It->GetActorLocation(), O->GetActorLocation()) < 450.f) { It->SetActorHiddenInGame(true); HiddenOpps.Add(*It); }
	}
	Rounds.Reset();
	Extra.Reset();
	for (int32 I = 0; I < Shots.Num(); ++I)
	{
		if (I < MaxRounds) { FRound R; R.Shot = Shots[I]; R.Wound = Shots[I].Wound; Rounds.Add(R); }
		else { Extra.Add(Shots[I]); }
	}
	Caliber = Rounds[0].Shot.Caliber;
	Dir = Rounds[0].Shot.Dir;
	Right = SideOf(Dir);
	Up = FVector::CrossProduct(Dir, Right).GetSafeNormal();
	if (Up.Z < 0.f) { Up = -Up; Right = -Right; }
	const float T0 = Rounds[0].Shot.T;
	const float Stretch = FMath::Max(CvBurstStretch.GetValueOnGameThread(), 0.1f);
	for (FRound& R : Rounds)
	{
		R.Start = R.Shot.Muzzle + R.Shot.Dir * 15.f;                      // picked up at the muzzle
		R.P = R.Start;
		const float L = float((R.Shot.Hit.ImpactPoint - R.Start).Size());
		// Past 60 m (the overwatch lane's ranges) the camera rides the round for a flight that reads as the distance: ~700 m/s average,
		// scaled by roll.CamLongScale and capped by roll.CamLongMax, so a 1500 m shot is a ride and a 40 m shot is unchanged.
		const float Base = FMath::Clamp(L / 2200.f, 0.5f, 1.2f);
		const float Long = L > 6000.f ? FMath::Min(L / 70000.f * CvCamLongScale.GetValueOnGameThread(), CvCamLongMax.GetValueOnGameThread()) : 0.f;
		R.FlightTime = FMath::Max(Base, Long) * Slow();
		R.LaunchAt = (R.Shot.T - T0) * Stretch;                           // real gaps, stretched: back-dated so round 1 is at the muzzle now
	}
	const float L0 = float((Rounds[0].Shot.Hit.ImpactPoint - Rounds[0].Start).Size());
	Header = FString::Printf(TEXT("%s  ·  %s  ·  %.0f m%s"), GunName, Caliber == 3 ? TEXT(".338 Norma Mag") : (Caliber >= 2 ? TEXT("7.62×39") : TEXT("10mm Auto")), L0 / 100.f, Rounds.Num() > 1 ? *FString::Printf(TEXT("  ·  ×%d"), Rounds.Num()) : TEXT(""));
	Ledger.Reset();
	Ledger.Add(Header);
	LedgerAlpha = 1.f;
	LastCamAt = GetWorld()->GetRealTimeSeconds();
	KillsSinceCam = 0;
	CamT = 0.f;
	bLaidOut = false; bAllDone = false; OrbitT0 = -1.f;
	bHoldClean = false; bHoldLogged = false; CavPulse = 0.f;
	bHoldPre = false; bSnapOrbit = false; OrbitDeg = 0.f; OrbitPauseUntil = -1.f; CavBone = NAME_None;
	ShotStage = 0;
	bSnapMist = false; ExitSnapAt = -1.f; bSnapExit = false; MistSnapAt = -1.f;
	EnsureVisuals(Rounds.Num());
	for (int32 I = 0; I < Bullets.Num(); ++I) { Bullets[I]->SetVisibility(false); Noses[I]->SetVisibility(false); Cones[I]->SetVisibility(false); }
	if (AActor* C = Car.Get()) { if (URollSfx* Sfx = C->FindComponentByClass<URollSfx>()) { Sfx->Play(TEXT("shot_"), 0.55f, 0.02f, nullptr, 0.28f); } }
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0))
	{
		PlaceCamera(Rounds[0].Start - Dir * 30.f + Right * 14.f + Up * 7.f, Rounds[0].Start + Dir * 45.f, 50.f);
		PC->SetViewTargetWithBlend(this, 0.f);
	}
	LastEye = Cam->GetComponentLocation();
	SetPhase(EPhase::Flight);
	UE_LOG(LogTheRange, Display, TEXT("ROLL cam: burst n=%d (+%d unseen) | %s | %s"), Rounds.Num(), Extra.Num(), *Header, *FString::Join(Rounds[0].Wound.Lines, TEXT(" | ")));
}

// ---------------------------------------------------------------- the round, drawn

void ARollKillCam::EnsureVisuals(int32 Count)
{
	if (!ShockPaint && XrayMat)
	{
		ShockPaint = UMaterialInstanceDynamic::Create(XrayMat, this);
		ShockPaint->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.75f, 0.88f, 1.f));
		ShockPaint->SetScalarParameterValue(TEXT("Opacity"), 0.07f);
	}
	while (Bullets.Num() < Count)
	{
		const int32 I = Bullets.Num();
		auto Make = [this, I](UStaticMesh* Mesh, const TCHAR* Name) -> UStaticMeshComponent*
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("%s%d"), Name, I));
			C->SetStaticMesh(Mesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetVisibility(false);
			return C;
		};
		UStaticMeshComponent* B = Make(CylMesh, TEXT("Bullet"));
		UStaticMeshComponent* N = Make(SphereMesh, TEXT("Nose"));
		UStaticMeshComponent* K = Make(ConeMesh, TEXT("Shock"));
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(TheRangeSurfaceMaterial(BaseMaterial), this);
		Paint->SetVectorParameterValue(TEXT("Color"), TheRangeColor(196, 120, 70));
		Paint->SetVectorParameterValue(TEXT("BaseColor"), TheRangeColor(196, 120, 70));
		B->SetMaterial(0, Paint);
		N->SetMaterial(0, Paint);
		if (ShockPaint) { K->SetMaterial(0, ShockPaint); }
		B->RegisterComponent(); N->RegisterComponent(); K->RegisterComponent();
		Bullets.Add(B); Noses.Add(N); Cones.Add(K);
	}
}

void ARollKillCam::PlaceRound(int32 I, const FVector& P, const FQuat& Q, bool bShock)
{
	if (!Bullets.IsValidIndex(I)) { return; }
	const bool bBig = Rounds[I].Shot.Caliber >= 2;
	const float Dia = bBig ? 2.4f : 2.8f;          // slugs drawn about 2.5x life size so they read at 30 cm
	const float Len = bBig ? 6.0f : 3.4f;
	const FVector Z = Q.GetUpVector();
	Bullets[I]->SetWorldLocationAndRotation(P - Z * (Dia * 0.25f), Q);
	Bullets[I]->SetWorldScale3D(FVector(Dia, Dia, Len - Dia * 0.5f) / 100.f);
	Noses[I]->SetWorldLocationAndRotation(P + Z * (Len * 0.5f - Dia * 0.5f), Q);
	Noses[I]->SetWorldScale3D(FVector(Dia) / 100.f);
	Bullets[I]->SetVisibility(true);
	Noses[I]->SetVisibility(true);
	// The air-shock cone: the tip at the nose, opening back along the flight.
	const bool bCone = bShock && XrayMat != nullptr;
	Cones[I]->SetVisibility(bCone);
	if (bCone)
	{
		Cones[I]->SetWorldLocationAndRotation(P + Z * (Len * 0.5f) - Z * 7.f, Q);
		Cones[I]->SetWorldScale3D(FVector(Dia * 2.2f, Dia * 2.2f, 14.f) / 100.f);
	}
}

// ---------------------------------------------------------------- phases

void ARollKillCam::SetPhase(EPhase P)
{
	Phase = P;
	PhaseT = 0.f;
	switch (P)
	{
	case EPhase::Flight: Dilation = DilFlight(); break;
	case EPhase::Wound:  Dilation = DilWound(); break;
	case EPhase::Drop:   break; // ramps in Tick
	case EPhase::Return: Dilation = 1.f; break;
	case EPhase::Idle:   Dilation = 1.f; break;
	}
	if (GetWorld()->GetNetMode() != NM_Client) { UGameplayStatics::SetGlobalTimeDilation(GetWorld(), FMath::Clamp(Dilation, 0.002f, 1.f)); }   // server owns dilation
}

void ARollKillCam::PlaceCamera(const FVector& WantEye, const FVector& LookAt, float Fov)
{
	// Keep the eye out of walls and parked cars: sweep from what it looks at toward where it wants to be.
	FVector Eye = WantEye;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollCamClear), false, this);
	for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }   // other bodies never pull the eye in (and are hidden near the cam)
	if (AActor* C = Car.Get()) { Params.AddIgnoredActor(C); }
	FHitResult Clear;
	if (GetWorld()->SweepSingleByChannel(Clear, LookAt, WantEye, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(12.f), Params))
	{
		Eye = Clear.Location + (LookAt - WantEye).GetSafeNormal() * 6.f;
	}
	SetActorLocation(Eye);
	Cam->SetWorldLocationAndRotation(Eye, (LookAt - Eye).Rotation());
	Cam->FieldOfView = Fov;
	if (CvGoreShot.GetValueOnGameThread() >= 2 && GetWorld()->GetRealTimeSeconds() - DbgAt > 0.5f)
	{
		DbgAt = GetWorld()->GetRealTimeSeconds();
		UE_LOG(LogTheRange, Display, TEXT("ROLL cam dbg: phase %d t %.2f want (%.0f %.0f %.0f) eye (%.0f %.0f %.0f) look (%.0f %.0f %.0f) blocked %s %s"), int32(Phase), CamT, WantEye.X, WantEye.Y, WantEye.Z, Eye.X, Eye.Y, Eye.Z, LookAt.X, LookAt.Y, LookAt.Z,
			Clear.bBlockingHit ? TEXT("yes") : TEXT("no"), Clear.bBlockingHit && Clear.GetComponent() ? *Clear.GetComponent()->GetName() : TEXT(""));
	}
}

void ARollKillCam::ComputeHold(const FVector& Focus)
{
	HoldWant = FMath::Clamp(CvCamHoldDist.GetValueOnGameThread(), 90.f, 170.f);
	HoldNeed = HoldWant;
	FVector H = -Dir; H.Z = 0.f; H = H.GetSafeNormal();
	if (H.IsNearlyZero()) { H = FVector(-1.f, 0.f, 0.f); }
	// Which side of the body is the wound cluster on? Body frame from the shoulders: right = upperarm_r - upperarm_l, forward = right x up.
	FVector BRight = FVector::ZeroVector, BFwd = FVector::ZeroVector, Mid = Focus;
	if (ARollOpp* O = Opp.Get())
	{
		if (USkeletalMeshComponent* M = O->GetMesh())
		{
			const FVector L = M->GetBoneLocation(TEXT("upperarm_l")), Rr = M->GetBoneLocation(TEXT("upperarm_r"));
			FVector R = Rr - L; R.Z = 0.f;
			if (!R.IsNearlyZero())
			{
				BRight = R.GetSafeNormal();
				BFwd = FVector::CrossProduct(BRight, FVector::UpVector).GetSafeNormal();
				Mid = (L + Rr) * 0.5f;
			}
		}
	}
	FVector WoundVec = FVector::ZeroVector;
	const TCHAR* SideName = TEXT("n/a");
	float Lat = 0.f, Fb = 0.f;
	if (!BRight.IsNearlyZero())
	{
		const FVector Rel = Focus - Mid;
		Lat = float(FVector::DotProduct(Rel, BRight)); Fb = float(FVector::DotProduct(Rel, BFwd));
		if (FMath::Abs(Lat) >= 5.f && FMath::Abs(Lat) >= 0.5f * FMath::Abs(Fb)) { WoundVec = BRight * (Lat > 0.f ? 1.f : -1.f); SideName = Lat > 0.f ? TEXT("R") : TEXT("L"); }
		else { WoundVec = BFwd * (Fb >= 0.f ? 1.f : -1.f); SideName = Fb >= 0.f ? TEXT("front") : TEXT("back"); }
	}
	const FVector From = Focus + FVector(0.f, 0.f, 10.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollHoldClear), false, this);
	for (TActorIterator<ARollOpp> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }
	if (AActor* C = Car.Get()) { Params.AddIgnoredActor(C); }
	float Clear[2] = { 0.f, 0.f };
	FVector Side[2] = { H.RotateAngleAxis(35.f, FVector::UpVector), H.RotateAngleAxis(-35.f, FVector::UpVector) };
	for (int32 S = 0; S < 2; ++S)
	{
		FHitResult Hit;
		const FVector To = From + Side[S] * (HoldNeed + 12.f);
		Clear[S] = GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(10.f), Params) ? float(Hit.Distance) : HoldNeed + 12.f;
	}
	HoldClearL = Clear[0]; HoldClearR = Clear[1];
	int32 Pick = Clear[0] >= Clear[1] ? 0 : 1;
	if (!WoundVec.IsNearlyZero())
	{
		// 35 deg off the entry axis, toward the wound's side of the body. Only if that side is not walled in.
		const int32 Want = FVector::DotProduct(Side[0], WoundVec) >= FVector::DotProduct(Side[1], WoundVec) ? 0 : 1;
		if (Clear[Want] >= 50.f) { Pick = Want; }
	}
	// gore8: a hanging arm hides a chest wound from a camera on the wound's own side (the 35 degree eye looked at the flank over the shoulder: the hole sat behind the forearm).
	// Try the eye at +-35, +-20, +-50, +-65 degrees off the entry axis, nearest first, the wound's side preferred; take the first with room behind it and a clear line to the wound
	// both where it starts and half way round the orbit's cap (a trace on the body's own physics bodies: an arm or hand in front of the wound's bone blocks it).
	float YawPick = Pick == 0 ? 35.f : -35.f;
	float PickClear = Clear[Pick];
	int32 NOcc = 0;
	{
		ARollOpp* Ob = Opp.Get();
		USkeletalMeshComponent* Mb = Ob ? Ob->GetMesh() : nullptr;
		auto Occluded = [&](float Yw) -> bool
		{
			if (!Mb) { return false; }
			const FVector Eye = Focus + H.RotateAngleAxis(Yw, FVector::UpVector) * HoldNeed;
			const FVector End = Focus + (Focus - Eye).GetSafeNormal() * 2.f;
			FCollisionQueryParams Po(SCENE_QUERY_STAT(RollHoldOcc), true);
			FHitResult Ho;
			if (!Mb->LineTraceComponent(Ho, Eye, End, Po)) { return false; }
			const FString Bn = Ho.BoneName.ToString();
			return Ho.Distance < (Eye - Focus).Size() - 3.f && (Bn.Contains(TEXT("arm")) || Bn.Contains(TEXT("hand")));
		};
		const float WantSign = Pick == 0 ? 1.f : -1.f;
		const float CapDeg = FMath::Max(CvCamOrbitMax.GetValueOnGameThread(), 0.f);
		float BestScore = 1e9f;
		for (const float Yw : { 35.f, -35.f, 20.f, -20.f, 50.f, -50.f, 65.f, -65.f })
		{
			const FVector Dv = H.RotateAngleAxis(Yw, FVector::UpVector);
			FHitResult Hs;
			const float Cl = GetWorld()->SweepSingleByChannel(Hs, From, From + Dv * (HoldNeed + 12.f), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(10.f), Params) ? float(Hs.Distance) : HoldNeed + 12.f;
			if (Cl < 50.f) { continue; }
			const float Sg = Yw >= 0.f ? 1.f : -1.f;
			if (Occluded(Yw) || Occluded(Yw + Sg * CapDeg * 0.5f)) { ++NOcc; continue; }
			const float Score = FMath::Abs(Yw) + (Sg == WantSign ? 0.f : 6.f);
			if (Score < BestScore) { BestScore = Score; YawPick = Yw; PickClear = Cl; }
		}
	}
	const float D = FMath::Clamp(FMath::Min(HoldNeed, PickClear - 8.f), 90.f, 160.f);   // gore6: never nearer than 90 cm (the camera sweep pulls it in if a wall is really there)
	HoldNeed = D;
	HoldD = D;
	OrbitBase = H.RotateAngleAxis(YawPick, FVector::UpVector) * D;   // the horizontal direction of the starting eye; HoldPose sets the real eye
	HoldYaw = YawPick;
	HoldHDist = D;
	OrbitAxis = H;
	UE_LOG(LogTheRange, Display, TEXT("ROLL cam hold: side %s (cluster lat %.1f fb %.1f cm from the shoulder line; eye %+.0f deg off the entry axis (%d candidate angles blocked by an arm), %.0f cm)"), SideName, Lat, Fb, YawPick, NOcc, D);
}

// gore6: the live entry axis (horizontal, body -> the side the round came from): bone-local, so a body that folds toward the wound takes the camera with it.
FVector ARollKillCam::HoldAxis() const
{
	FVector HLive = OrbitAxis;
	if (ARollOpp* O = Opp.Get())
	{
		if (USkeletalMeshComponent* Hm = O->GetMesh())
		{
			const int32 Hb = CavBone != NAME_None ? Hm->GetBoneIndex(CavBone) : INDEX_NONE;
			if (Hb != INDEX_NONE)
			{
				FVector Ax = -Hm->GetBoneTransform(Hb).TransformVectorNoScale(CavLocalDir); Ax.Z = 0.f;
				if (!Ax.IsNearlyZero()) { HLive = Ax.GetSafeNormal(); }
			}
		}
	}
	return HLive;
}

void ARollKillCam::BodyPivot(FVector& Pivot, float& HeadTopZ, float& HipsZ) const
{
	if (ARollOpp* O = Opp.Get())
	{
		if (USkeletalMeshComponent* M = O->GetMesh())
		{
			if (M->GetBoneIndex(TEXT("head")) != INDEX_NONE && M->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE)
			{
				const FVector Hd = M->GetBoneLocation(TEXT("head")), Pv = M->GetBoneLocation(TEXT("pelvis"));
				Pivot = (Hd + Pv) * 0.5f;
				HeadTopZ = float(Hd.Z) + 18.f;   // the head bone is at the skull's base
				HipsZ = float(Pv.Z) - 8.f;
				return;
			}
		}
	}
	FVector F = FVector::ZeroVector;
	for (const FRound& R : Rounds) { F += EntryOf(R); }
	if (Rounds.Num() > 0) { F /= float(Rounds.Num()); }
	Pivot = F; HeadTopZ = float(F.Z) + 40.f; HipsZ = float(F.Z) - 35.f;
}

static float ViewAspect()
{
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D S = FVector2D::ZeroVector;
		GEngine->GameViewport->GetViewportSize(S);
		if (S.Y > 1.0) { return float(S.X / S.Y); }
	}
	return 16.f / 9.f;
}

// gore6: the hold pose. The whole upper body is in the frame (head to hips, as far as the distance allows), the eye a little above the look-at, the
// wound cluster on the upper-third line (blended with the head-to-hips middle by roll.CamHoldBias). YawDeg is off the live entry axis.
void ARollKillCam::HoldPose(FVector& Eye, FVector& Look, float YawDeg) const
{
	FVector Pivot; float HeadZ = 0.f, HipsZ = 0.f;
	BodyPivot(Pivot, HeadZ, HipsZ);
	FVector Focus = FVector::ZeroVector;
	for (const FRound& R : Rounds) { Focus += EntryOf(R); }
	if (Rounds.Num() > 0) { Focus /= float(Rounds.Num()); } else { Focus = Pivot; }
	const float Fov = FMath::Clamp(CvCamHoldFov.GetValueOnGameThread(), 20.f, 100.f);
	const float HalfH = HoldD * FMath::Tan(FMath::DegreesToRadians(Fov * 0.5f)) / ViewAspect();   // half the frame's height at the body, cm
	const float ThirdZ = float(Focus.Z) - HalfH / 3.f;   // the frame's centre that puts the wound on the upper-third line
	const float MidZ = 0.5f * (HeadZ + HipsZ);
	const float LookZ = FMath::Lerp(ThirdZ, MidZ, FMath::Clamp(CvCamHoldBias.GetValueOnGameThread(), 0.f, 1.f));
	Look = FVector(Pivot.X, Pivot.Y, LookZ);
	const float Dz = FMath::Clamp(HoldD * 0.09f, 8.f, 16.f);
	const float Hd = FMath::Sqrt(FMath::Max(HoldD * HoldD - Dz * Dz, 1.f));
	Eye = Look + HoldAxis().RotateAngleAxis(YawDeg, FVector::UpVector) * Hd + FVector(0.f, 0.f, Dz);
}

float ARollKillCam::BodyCoverage(bool& bHeadIn, bool& bHipsIn) const
{
	bHeadIn = bHipsIn = false;
	ARollOpp* O = Opp.Get();
	USkeletalMeshComponent* M = O ? O->GetMesh() : nullptr;
	if (!M || !Cam) { return 0.f; }
	const FTransform CT = Cam->GetComponentTransform();
	const float TanH = FMath::Tan(FMath::DegreesToRadians(Cam->FieldOfView * 0.5f));
	const float Aspect = ViewAspect();
	bool bBehind = false;
	auto Proj = [&](const FVector& P) -> FVector2D
	{
		const FVector L = CT.InverseTransformPosition(P);
		if (L.X < 1.0) { bBehind = true; return FVector2D::ZeroVector; }
		return FVector2D(L.Y / L.X / TanH, L.Z / L.X / (TanH / Aspect));   // -1..1 across the frame
	};
	FBox2D Box(ForceInit);
	auto Bone = [&](const TCHAR* N) { if (M->GetBoneIndex(N) != INDEX_NONE) { Box += Proj(M->GetBoneLocation(N)); } };
	Bone(TEXT("upperarm_l")); Bone(TEXT("upperarm_r")); Bone(TEXT("lowerarm_l")); Bone(TEXT("lowerarm_r"));
	FVector2D Head = FVector2D::ZeroVector, Hips = FVector2D::ZeroVector;
	if (M->GetBoneIndex(TEXT("head")) != INDEX_NONE) { Head = Proj(M->GetBoneLocation(TEXT("head")) + FVector(0.0, 0.0, 18.0)); Box += Head; }
	if (M->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE) { Hips = Proj(M->GetBoneLocation(TEXT("pelvis")) - FVector(0.0, 0.0, 8.0)); Box += Hips; }
	if (bBehind || !Box.bIsValid) { return 0.f; }
	// The body is wider than its bones: a hand's width (8 cm) each side of the box.
	const float Dist = FMath::Max(float((CT.GetLocation() - M->GetBoneLocation(TEXT("pelvis"))).Size()), 1.f);
	const double Pad = 8.0 / Dist / TanH;
	Box.Min.X -= Pad; Box.Max.X += Pad;
	bHeadIn = FMath::Abs(Head.Y) <= 1.0 && FMath::Abs(Head.X) <= 1.0;
	bHipsIn = FMath::Abs(Hips.Y) <= 1.0 && FMath::Abs(Hips.X) <= 1.0;
	const FVector2D Lo(FMath::Clamp(Box.Min.X, -1.0, 1.0), FMath::Clamp(Box.Min.Y, -1.0, 1.0)), Hi(FMath::Clamp(Box.Max.X, -1.0, 1.0), FMath::Clamp(Box.Max.Y, -1.0, 1.0));
	return float((Hi.X - Lo.X) * (Hi.Y - Lo.Y) / 4.0);
}

void ARollKillCam::LogCoverage(const TCHAR* Tag) const
{
	FVector Pv; float Hz = 0.f, Bz = 0.f;
	BodyPivot(Pv, Hz, Bz);
	bool bHead = false, bHips = false;
	const float Cov = BodyCoverage(bHead, bHips);
	UE_LOG(LogTheRange, Display, TEXT("ROLL cam %s: achieved %.0f cm from the body centre (asked %.0f, framed %.0f, clearance %.0f / %.0f), fov %.0f, body frame coverage %.2f (head %s, hips %s), orbit %.0f deg, rounds %d"),
		Tag, float((Cam->GetComponentLocation() - Pv).Size()), HoldWant, HoldD, HoldClearL, HoldClearR, Cam->FieldOfView, Cov, bHead ? TEXT("in") : TEXT("OUT"), bHips ? TEXT("in") : TEXT("OUT"), OrbitDeg, Rounds.Num());
	// gore8: is the wound on the side the camera sees? Entry of round 1 against the body centre, in camera terms (toward the lens = positive), and the axes.
	if (Rounds.Num() > 0)
	{
		const FVector En = EntryOf(Rounds[0]);
		const FVector ToCam = (Cam->GetComponentLocation() - Pv).GetSafeNormal2D();
		const float Near = float(FVector::DotProduct(En - Pv, ToCam));
		const float Side = float(FVector::DotProduct(En - Pv, FVector::CrossProduct(FVector::UpVector, ToCam)));
		const FVector Ax = HoldAxis();
		UE_LOG(LogTheRange, Display, TEXT("ROLL cam %s wound view: entry %.1f cm toward the lens, %.1f cm across (+ right of the lens axis), shooter side yaw %.0f, live hold axis yaw %.0f, camera yaw %.0f"),
			Tag, Near, Side, float((-Dir).Rotation().Yaw), float(Ax.Rotation().Yaw), float((-ToCam).Rotation().Yaw));
	}
}

// Test (roll.PoolCam 1): with no kill-cam running, the view goes to a low camera 40 cm above the pad, 1.5 m from the first downed body, looking at its pool.
void ARollKillCam::TickPoolCam()
{
	UWorld* World = GetWorld();
	APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
	const int32 WoundMode = CvWoundCam.GetValueOnGameThread();
	if ((CvPoolCam.GetValueOnGameThread() <= 0 && WoundMode <= 0) || !PC)
	{
		if (bPoolCam && PC && Car.IsValid()) { PC->SetViewTargetWithBlend(Car.Get(), 0.f); }
		bPoolCam = false;
		return;
	}
	if (WoundMode > 0)
	{
		for (TActorIterator<ARollOpp> It(World); It; ++It)
		{
			URollWoundBuffer* WB = It->GetWoundBuffer(false);
			FVector P, Out;
			if (!WB || !It->GetMesh() || !WB->LatestWound(It->GetMesh(), WoundMode == 2, P, Out)) { continue; }
			Out.Z = 0.f;
			Out = Out.GetSafeNormal();
			if (Out.IsNearlyZero()) { continue; }
			static float LastWcLog = 0.f;
			if (World->GetRealTimeSeconds() - LastWcLog > 5.f) { LastWcLog = World->GetRealTimeSeconds(); UE_LOG(LogTheRange, Display, TEXT("ROLL woundcam: %s wound at (%.0f %.0f %.0f), %d wounds"), *It->GetName(), float(P.X), float(P.Y), float(P.Z), WB->Num()); }
			const FVector Eye = P + Out * 70.f + FVector(0.f, 0.f, 8.f);
			const FVector Aim = P - FVector(0.f, 0.f, 7.f);
			SetActorLocation(Eye);
			Cam->SetWorldLocationAndRotation(Eye, (Aim - Eye).Rotation());
			Cam->FieldOfView = 50.f;
			if (PC->GetViewTarget() != this) { PC->SetViewTargetWithBlend(this, 0.f); bPoolCam = true; }
			return;
		}
		return;
	}
	ARollOpp* Dead = nullptr;
	for (TActorIterator<ARollOpp> It(World); It; ++It) { if (It->IsDead() && It->GetMesh() && It->GetMesh()->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE) { Dead = *It; break; } }
	if (!Dead) { return; }
	// gore7: aim at the lowest point of the torso (the pool is under it), not the pelvis: eye 40 cm above the pad, 1.2 m back toward the car, pitched down 25 degrees.
	FVector Pel = Dead->GetMesh()->GetBoneLocation(TEXT("pelvis"));
	for (const TCHAR* Bn : { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03") })
	{
		if (Dead->GetMesh()->GetBoneIndex(FName(Bn)) == INDEX_NONE) { continue; }
		const FVector Bp = Dead->GetMesh()->GetBoneLocation(FName(Bn));
		if (Bp.Z < Pel.Z) { Pel = Bp; }
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollPoolCamGround), false, Dead);
	FHitResult G;
	const float FloorZ = World->LineTraceSingleByChannel(G, Pel + FVector(0.f, 0.f, 20.f), Pel - FVector(0.f, 0.f, 300.f), ECC_Visibility, Params) ? float(G.ImpactPoint.Z) : float(Pel.Z) - 12.f;
	FVector Away = FVector(0.f, -1.f, 0.f);
	if (AActor* C = Car.Get()) { Away = C->GetActorLocation() - Pel; Away.Z = 0.f; Away = Away.GetSafeNormal(); if (Away.IsNearlyZero()) { Away = FVector(0.f, -1.f, 0.f); } }
	// From the side of the body, not down the line of its legs (a body that falls toward the car sprawls its feet into the lens): the lateral of the pelvis-to-chest axis, on the car's side.
	FVector Side = Away;
	{
		USkeletalMeshComponent* Pm = Dead->GetMesh();
		const FName Top = Pm->GetBoneIndex(TEXT("spine_03")) != INDEX_NONE ? FName(TEXT("spine_03")) : FName(TEXT("spine_02"));
		FVector Axis = Pm->GetBoneLocation(Top) - Pm->GetBoneLocation(TEXT("pelvis"));
		Axis.Z = 0.f;
		if (Axis.Size() > 8.f)
		{
			FVector L = FVector::CrossProduct(Axis.GetSafeNormal(), FVector::UpVector);
			if (FVector::DotProduct(L, Away) < 0.f) { L = -L; }
			Side = L;
		}
	}
	const float PD = FMath::Clamp(CvPoolCamDist.GetValueOnGameThread(), 60.f, 400.f);
	const FVector Eye = FVector(Pel.X, Pel.Y, FloorZ + 0.3f * PD) + Side * PD;
	const FVector Aim(Pel.X, Pel.Y, FloorZ + 8.f);
	SetActorLocation(Eye);
	Cam->SetWorldLocationAndRotation(Eye, (Aim - Eye).Rotation());
	Cam->FieldOfView = 50.f;
	if (PC->GetViewTarget() != this) { PC->SetViewTargetWithBlend(this, 0.f); bPoolCam = true; }
}

void ARollKillCam::BoneBreak(const FVector& At, const FLinearColor& Color, const FVector& RoundDir)
{
	(void)Color;
	if (ARollGore* G = ARollGore::Get(GetWorld()))
	{
		G->Chunks(At, RoundDir, 6, 1.6f, 180.f, true);   // bone fragments, thrown forward with the chunk pool
		G->Burst(At, RoundDir, 5, 1.2f, 150.f);
	}
	if (AActor* C = Car.Get()) { if (URollSfx* Sfx = C->FindComponentByClass<URollSfx>()) { Sfx->Play(TEXT("click"), 0.5f, 0.1f, nullptr, 0.45f); } }
}

void ARollKillCam::OrganBurst(int32 Piece, const FVector& At, const FVector& RoundDir)
{
	if (Parts.IsValidIndex(Piece) && Parts[Piece])
	{
		// The piece darkens and swells; the pulse settles in Tick.
		Parts[Piece]->SetRelativeScale3D(Parts[Piece]->GetRelativeScale3D() * 1.18f);
		if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(Parts[Piece]->GetMaterial(0)))
		{
			const FLinearColor C = Anat[Piece].Color * 0.55f;
			M->SetVectorParameterValue(TEXT("Color"), C);
			M->SetVectorParameterValue(TEXT("BaseColor"), C);
		}
	}
	if (ARollGore* G = ARollGore::Get(GetWorld()))
	{
		G->Burst(At, RoundDir, Caliber >= 2 ? 14 : 9, 1.6f, 120.f);
		G->Chunks(At, RoundDir, 3, 1.5f, 130.f, false);   // torn tissue
	}
	// The hole the round leaves in it: a dark pit on the organ, riding it.
	if (SphereMesh && FleshMat && Parts.IsValidIndex(Piece) && Parts[Piece])
	{
		UStaticMeshComponent* Hc = NewObject<UStaticMeshComponent>(this);
		Hc->SetStaticMesh(SphereMesh);
		Hc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Hc->SetCastShadow(false);
		UMaterialInstanceDynamic* Pit = UMaterialInstanceDynamic::Create(FleshMat, this);
		Pit->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.012f, 0.0f, 0.002f));
		Hc->SetMaterial(0, Pit);
		Hc->SetWorldLocationAndRotation(At, FQuat::Identity);
		Hc->SetWorldScale3D(FVector(Caliber >= 2 ? 2.2f : 1.7f, 1.6f, 1.6f) / 100.f);
		Hc->RegisterComponent();
		Hc->AttachToComponent(Parts[Piece], FAttachmentTransformRules::KeepWorldTransform);
		Holes.Add(Hc);
	}
	if (Anat.IsValidIndex(Piece) && Anat[Piece].Type == FRollAnatPiece::Vital) { VitalBeat(At, RoundDir); }
	if (AActor* C = Car.Get()) { if (URollSfx* Sfx = C->FindComponentByClass<URollSfx>()) { Sfx->Play(TEXT("shot_"), 0.35f, 0.05f, nullptr, 0.22f); } }
}

// "That is why he is dead": the cord or the aorta goes and the whole picture flashes bright for a beat, with a heavy gout of blood.
void ARollKillCam::VitalBeat(const FVector& At, const FVector& RoundDir)
{
	VitalAt = GetWorld()->GetRealTimeSeconds();
	CavPulse = FMath::Max(CavPulse, 2.f);
	if (VitalFlash)
	{
		VitalFlash->SetVisibility(true);
		VitalFlash->SetWorldLocation(At);
		if (Opp.IsValid() && Opp->GetMesh() && CavBone != NAME_None) { VitalFlash->AttachToComponent(Opp->GetMesh(), FAttachmentTransformRules::KeepWorldTransform, CavBone); }
	}
	if (ARollGore* G = ARollGore::Get(GetWorld()))
	{
		G->Burst(At, RoundDir, 26, 2.0f, 240.f);
		G->Mist(At, 6.f);
	}
}

void ARollKillCam::LayOut()
{
	ARollOpp* O = Opp.Get();
	if (!O || !O->GetMesh()) { return; }
	USkeletalMeshComponent* M = O->GetMesh();
	RollBuildAnatomy(M, Anat);
	// Re-run every round's wound on the live pose so the events line up with where the pieces are now.
	for (FRound& R : Rounds)
	{
		FRollWound W;
		RollEvaluateWound(M, Anat, EntryOf(R), R.Shot.Dir, R.Shot.Caliber, W);
		if (W.Pieces.Num() > 0 || R.Wound.Pieces.Num() == 0) { R.Wound = W; }
	}
	Parts.Reset();
	PartRest.Reset();
	for (const FRollAnatPiece& P : Anat)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetStaticMesh(P.Shape == FRollAnatPiece::Sphere ? SphereMesh : (P.Shape == FRollAnatPiece::Box ? CubeMesh : CylMesh));
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		// Lit wet slab when M_KotH_Flesh exists: organs and the cord read as tissue, bone as pale hard matter. (Toon fallback otherwise.)
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(FleshMat ? FleshMat.Get() : TheRangeSurfaceMaterial(BaseMaterial), this);
		const FLinearColor PieceColor = P.Type == FRollAnatPiece::Bone ? FLinearColor(0.78f, 0.72f, 0.58f) : P.Color;
		Paint->SetVectorParameterValue(TEXT("Color"), PieceColor);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), PieceColor);
		Paint->SetScalarParameterValue(TEXT("Roughness"), P.Type == FRollAnatPiece::Bone ? 0.5f : 0.15f);
		Paint->SetScalarParameterValue(TEXT("RimAmt"), P.Type == FRollAnatPiece::Bone ? 0.f : 1.f);
		C->SetMaterial(0, Paint);
		C->SetWorldTransform(P.Xf);
		C->RegisterComponent();
		if (M->GetBoneIndex(P.OnBone) != INDEX_NONE) { C->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform, P.OnBone); }
		Parts.Add(C);
		PartRest.Add(C->GetRelativeScale3D());
	}
	// The skin goes to glass.
	O->SetXray(true, XrayMat);
	// Temporary cavity: the pressure wave behind the rounds. One for the whole burst; it grows, it is not reset per round.
	if (!PlaneMesh) { PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")); }
	UMaterialInterface* CavSrc = CavityMat ? CavityMat.Get() : XrayMat.Get();
	while (PlaneMesh && CavSrc && CavCards.Num() < FMath::Max(Rounds.Num(), 1))
	{
		UStaticMeshComponent* Cc = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("CavCard%d"), CavCards.Num()));
		Cc->SetStaticMesh(PlaneMesh);
		Cc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Cc->SetCastShadow(false);
		UMaterialInstanceDynamic* Pt = UMaterialInstanceDynamic::Create(CavSrc, this);
		Pt->SetScalarParameterValue(TEXT("Seed"), 3.7f + 11.3f * float(CavCards.Num()));
		Pt->SetScalarParameterValue(TEXT("Opacity"), 0.15f);
		Cc->SetMaterial(0, Pt);
		Cc->SetVisibility(false);
		Cc->RegisterComponent();
		CavCards.Add(Cc);
		CavPaints.Add(Pt);
	}
	bCavOn = CavCards.Num() > 0;
	for (UStaticMeshComponent* Cc : CavCards) { if (Cc) { Cc->SetVisibility(false); } }
	// The cavity card rides the first round's wound track; the bone is kept for the vital flash.
	CavBone = Rounds.Num() > 0 ? Rounds[0].Shot.Bone : NAME_None;
	const int32 CavB = CavBone != NAME_None ? M->GetBoneIndex(CavBone) : INDEX_NONE;
	if (CavB != INDEX_NONE) { CavLocalDir = M->GetBoneTransform(CavB).InverseTransformVectorNoScale(Dir); }
	if (!VitalFlash && SphereMesh && XrayMat)
	{
		VitalFlash = NewObject<UStaticMeshComponent>(this, TEXT("VitalFlash"));
		VitalFlash->SetStaticMesh(SphereMesh);
		VitalFlash->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		VitalFlash->SetCastShadow(false);
		VitalPaint = UMaterialInstanceDynamic::Create(XrayMat, this);
		VitalPaint->SetVectorParameterValue(TEXT("Color"), FLinearColor(5.f, 3.4f, 1.1f));   // HDR: blooms
		VitalPaint->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		VitalFlash->SetMaterial(0, VitalPaint);
		VitalFlash->RegisterComponent();
	}
	if (VitalFlash) { VitalFlash->SetVisibility(false); }
}

void ARollKillCam::TearDown()
{
	for (TWeakObjectPtr<ARollOpp>& H : HiddenOpps) { if (H.IsValid()) { H->SetActorHiddenInGame(false); } }
	HiddenOpps.Reset();
	for (UStaticMeshComponent* C : Parts) { if (C) { C->DestroyComponent(); } }
	Parts.Reset();
	for (int32 I = 0; I < Bullets.Num(); ++I) { Bullets[I]->SetVisibility(false); Noses[I]->SetVisibility(false); Cones[I]->SetVisibility(false); }
	for (UStaticMeshComponent* C : Holes) { if (C) { C->DestroyComponent(); } }
	Holes.Reset();
	for (UStaticMeshComponent* Cc : CavCards) { if (Cc) { Cc->SetVisibility(false); } }
	bCavOn = false;
	if (VitalFlash) { VitalFlash->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform); VitalFlash->SetVisibility(false); }
	if (ARollOpp* O = Opp.Get()) { O->SetXray(false, nullptr); }
	Anat.Reset();
	if (ARollGore* G = ARollGore::Get(GetWorld())) { UE_LOG(LogTheRange, Display, TEXT("ROLL gore: rounds %d | %s"), Rounds.Num(), *G->Summary()); }
	Rounds.Reset();
}

void ARollKillCam::ArriveRound(int32 I, ARollOpp* O)
{
	FRound& R = Rounds[I];
	if (!bLaidOut)
	{
		bLaidOut = true;
		BlendFrom = LastEye;
		LayOut();
		SetPhase(EPhase::Wound);
	}
	R.State = ERound::Body;
	R.BulletT = 0.f;
	R.BodyT = 0.f;
	R.NextEvent = 0;
	const FVector Entry = EntryOf(R);
	CavPulse = 1.f;
	OrbitPauseUntil = CamT + 0.3f;   // gore6: the orbit stands still 0.3 s on each new round's arrival
	MistSnapAt = GetWorld()->GetRealTimeSeconds() + 0.07f;   // test frame: the entry mist of this round
	AddLedger(Prefix(I) + FString::Printf(TEXT("Entry — %s"), *R.Wound.EntryRegion));
	USkeletalMeshComponent* M = O->GetMesh();
	const float K = Rounds.Num() > 1 ? 0.55f : 1.f;   // five rounds share the droplet pool
	if (M)
	{
		const int32 B = M->GetBoneIndex(R.Shot.Bone);
		if (B != INDEX_NONE)
		{
			const FTransform BT = M->GetBoneTransform(B);
			RollGore::AddWound(O, R.Shot.Bone, R.Shot.EntryLocal, BT.InverseTransformVectorNoScale(R.Shot.Dir), false, R.Shot.Caliber >= 2 ? 4.2f : 3.4f, 0.25f);
		}
	}
	if (ARollGore* G = ARollGore::Get(GetWorld())) { G->Spatter(Entry, R.Shot.Dir, K); }
	if (AActor* C = Car.Get()) { if (URollSfx* Sfx = C->FindComponentByClass<URollSfx>()) { Sfx->Play(TEXT("shot_"), 0.3f, 0.05f, nullptr, 0.22f); } }
}

void ARollKillCam::StepRound(int32 I, float Dt, ARollOpp* O)
{
	FRound& R = Rounds[I];
	const FVector D = R.Shot.Dir;
	const FVector Entry = EntryOf(R);
	R.BulletT = FMath::Min(R.BulletT + 55.f / Slow() * Dt, R.Wound.Length);   // cm of wound per real second
	R.BodyT += Dt;
	const FVector P = Entry + D * R.BulletT;
	R.P = P;
	// Events as the round reaches them.
	while (R.NextEvent < R.Wound.Pieces.Num() && R.Wound.At[R.NextEvent] <= R.BulletT)
	{
		const int32 Piece = R.Wound.Pieces[R.NextEvent];
		++R.NextEvent;
		if (!Anat.IsValidIndex(Piece)) { continue; }
		const FRollAnatPiece& Ap = Anat[Piece];
		const FVector Where = Entry + D * R.Wound.At[R.NextEvent - 1];
		if (Ap.Type == FRollAnatPiece::Bone) { BoneBreak(Where, Ap.Color, D); R.bTumbling = true; }
		else { OrganBurst(Piece, Where, D); }
		R.Deposited += Ap.Cost;
		for (const FString& L : R.Wound.Lines) { if (L.StartsWith(Ap.Label + TEXT(" —"))) { AddLedger(Prefix(I) + L); break; } }
	}
	// The round: tumbles once it has hit bone; a slug yaws through tissue.
	FQuat Q = FRotationMatrix::MakeFromZ(D).ToQuat();
	if (R.bTumbling) { R.Tumble += Dt * 520.f; Q = FQuat(SideOf(D), FMath::DegreesToRadians(R.Tumble)) * Q; }
	PlaceRound(I, P, Q, false);
	// Burst organs settle back.
	for (int32 E = 0; E < R.NextEvent && E < R.Wound.Pieces.Num(); ++E)
	{
		const int32 Pi = R.Wound.Pieces[E];
		UStaticMeshComponent* Pc = Parts.IsValidIndex(Pi) ? Parts[Pi].Get() : nullptr;
		if (Pc && PartRest.IsValidIndex(Pi) && Anat.IsValidIndex(Pi) && Anat[Pi].Type != FRollAnatPiece::Bone)
		{
			Pc->SetRelativeScale3D(FMath::Lerp(Pc->GetRelativeScale3D(), PartRest[Pi] * 0.92f, Dt * 4.f));
		}
	}
	if (R.BulletT >= R.Wound.Length - 0.01f && R.BodyT > 0.35f) { FinishRound(I, O, Entry); }
}

void ARollKillCam::FinishRound(int32 I, ARollOpp* O, const FVector& Entry)
{
	FRound& R = Rounds[I];
	const FVector D = R.Shot.Dir;
	const FVector P = Entry + D * R.Wound.Length;
	USkeletalMeshComponent* M = O->GetMesh();
	ARollGore* G = ARollGore::Get(GetWorld());
	const float K = Rounds.Num() > 1 ? 0.55f : 1.f;
	if (R.Wound.bExited)
	{
		bool bBone = false;
		for (int32 Pi : R.Wound.Pieces) { if (Anat.IsValidIndex(Pi) && Anat[Pi].Type == FRollAnatPiece::Bone) { bBone = true; break; } }
		const float Dia = FMath::Clamp((R.Shot.Caliber >= 2 ? 5.f : 3.6f) * (bBone ? 1.35f : 1.f), 3.f, 7.f);
		if (G) { G->ExitJet(P, D, Dia, bBone, K, O); }
		if (M)
		{
			const FName XBone = NearestBone(M, P);
			const int32 B = XBone != NAME_None ? M->GetBoneIndex(XBone) : INDEX_NONE;
			if (B != INDEX_NONE)
			{
				const FTransform BT = M->GetBoneTransform(B);
				RollGore::AddWound(O, XBone, BT.InverseTransformPosition(P), BT.InverseTransformVectorNoScale(D), true, Dia, bBone ? 0.85f : 0.55f);
			}
		}
	}
	else if (G) { G->Burst(P, D, 4, 1.f, 60.f); }
	// The round leaves the picture (or stops).
	Bullets[I]->SetVisibility(false); Noses[I]->SetVisibility(false); Cones[I]->SetVisibility(false);
	if (R.Wound.Lines.Num() > 0) { AddLedger(Prefix(I) + R.Wound.Lines.Last()); }
	// The real hit lands now, in order, on camera.
	FRollShot S = R.Shot;
	S.Hit.ImpactPoint = Entry;
	S.Hit.Location = Entry;
	S.Wound = R.Wound;
	S.AnatNum = Anat.Num();
	ApplyShot(S);
	R.State = ERound::Done;
}

// ---------------------------------------------------------------- the tick

void ARollKillCam::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Phase == EPhase::Idle)
	{
		LedgerAlpha = FMath::Max(LedgerAlpha - GetWorld()->DeltaRealTimeSeconds * 1.5f, 0.f);
		TickHeld();
		TickPoolCam();
		return;
	}
	const float Dt = FMath::Min(GetWorld()->DeltaRealTimeSeconds, 0.05f);
	PhaseT += Dt;
	CamT += Dt;
	ARollOpp* O = Opp.Get();
	AActor* C = Car.Get();
	if (!O || !C || Rounds.Num() == 0)
	{
		TearDown();
		SetPhase(EPhase::Idle);
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0)) { if (C) { PC->SetViewTargetWithBlend(C, 0.2f); } }
		return;
	}

	if (VitalFlash && VitalFlash->IsVisible())
	{
		const float A = (GetWorld()->GetRealTimeSeconds() - VitalAt) / 0.9f;
		if (A >= 1.f) { VitalFlash->SetVisibility(false); }
		else
		{
			if (VitalPaint) { VitalPaint->SetScalarParameterValue(TEXT("Opacity"), 0.8f * FMath::Square(1.f - A)); }
			const float Dm = FMath::Lerp(2.5f, 15.f, 1.f - FMath::Square(1.f - A));
			VitalFlash->SetWorldScale3D(FVector(Dm / 100.f));
		}
	}
	if (Phase == EPhase::Drop && bCavOn)
	{
		// The pulse fades as the body goes down.
		const float Tf = FMath::Clamp(PhaseT / (0.9f * Slow()), 0.f, 1.f);
		for (UMaterialInstanceDynamic* Pt : CavPaints) { if (Pt) { Pt->SetScalarParameterValue(TEXT("Opacity"), 0.36f * (1.f - Tf)); } }
		if (Tf >= 1.f) { for (UStaticMeshComponent* Cc : CavCards) { if (Cc) { Cc->SetVisibility(false); } } bCavOn = false; }
	}
	if (Phase == EPhase::Flight || Phase == EPhase::Wound)
	{
		// Every round on its own clock: launched at its recorded gap, flying its recorded path, landing its recorded wound.
		for (int32 I = 0; I < Rounds.Num(); ++I)
		{
			FRound& R = Rounds[I];
			if (R.State == ERound::Wait)
			{
				if (CamT < R.LaunchAt) { continue; }
				R.State = ERound::Fly;
				if (I > 0) { if (URollSfx* Sfx = C->FindComponentByClass<URollSfx>()) { Sfx->Play(TEXT("shot_"), 0.3f, 0.03f, nullptr, 0.28f); } }
			}
			if (R.State == ERound::Fly)
			{
				const float A = FMath::Clamp((CamT - R.LaunchAt) / R.FlightTime, 0.f, 1.f);
				const float Ease = A * A * (3.f - 2.f * A) * 0.3f + A * 0.7f; // mostly linear, soft start
				R.P = FMath::Lerp(R.Start, EntryOf(R), Ease);
				PlaceRound(I, R.P, FRotationMatrix::MakeFromZ(R.Shot.Dir).ToQuat(), true);
				if (A >= 1.f) { ArriveRound(I, O); }
			}
			else if (R.State == ERound::Body) { StepRound(I, Dt, O); }
		}
		// Everyone in and out?
		if (!bAllDone && bLaidOut)
		{
			bool bAll = true;
			for (const FRound& R : Rounds) { if (R.State != ERound::Done) { bAll = false; break; } }
			if (bAll)
			{
				bAllDone = true;
				AllDoneAt = CamT;
				for (const FRollShot& S : Extra) { ApplyShot(S); }   // past the sixth: applied, not shown
				Extra.Reset();
			}
		}
		// Focus: where the rounds went in.
		FVector Focus = FVector::ZeroVector;
		for (const FRound& R : Rounds) { Focus += EntryOf(R); }
		Focus /= float(Rounds.Num());
		// Cavity (gore4): one soft card per round, facing the camera, at the middle of that round's wound track, pulsing with each round; 0.12-0.18 opacity.
		if (bCavOn && bLaidOut)
		{
			CavPulse = FMath::Max(CavPulse - Dt * 3.f, 0.f);
			for (int32 I = 0; I < Rounds.Num() && I < CavCards.Num(); ++I)
			{
				const FRound& R = Rounds[I];
				UStaticMeshComponent* Cc = CavCards[I];
				if (!Cc) { continue; }
				if (R.State < ERound::Body || R.Wound.Energy < 1.f) { Cc->SetVisibility(false); continue; }
				const float Frac = FMath::Clamp((R.Deposited + R.BulletT * (R.Shot.Caliber >= 2 ? 13.f : 8.5f)) / R.Wound.Energy, 0.f, 1.f);
				const float Rad = ((R.Shot.Caliber >= 2 ? 5.f : 3.f) + 11.f * Frac) * (1.f + 0.07f * FMath::Sin(CamT * 9.f + float(I) * 1.7f) + 0.08f * FMath::Min(CavPulse, 1.f));
				const FVector Mid = (EntryOf(R) + R.P) * 0.5f;
				const FQuat Q = FRotationMatrix::MakeFromZ((Cam->GetComponentLocation() - Mid).GetSafeNormal()).ToQuat() * FQuat(FVector::UpVector, float(I) * 1.3f);
				Cc->SetWorldLocationAndRotation(Mid, Q);
				Cc->SetWorldScale3D(FVector(Rad * 3.4f / 100.f));   // the card's soft edge eats ~40 % of it
				Cc->SetVisibility(true);
				if (CavPaints.IsValidIndex(I) && CavPaints[I]) { CavPaints[I]->SetScalarParameterValue(TEXT("Opacity"), 2.4f * (0.12f + 0.06f * FMath::Min(CavPulse, 1.f))); }   // the card's soft falloff averages ~40 % of its peak: peak 0.29-0.43, mean 0.12-0.18 }
			}
		}

		if (Phase == EPhase::Flight)
		{
			// Chase round 1 from the muzzle: 25-35 cm behind-right of the slug, looking along it.
			const FRound& R0 = Rounds[0];
			const float A = FMath::Clamp(CamT / R0.FlightTime, 0.f, 1.f);
			FVector Eye = R0.P - Dir * 30.f + Right * 14.f + Up * 7.f;
			FVector Look = R0.P + Dir * 45.f;
			float Fov = FMath::Lerp(50.f, 42.f, A);
			// gore6: the chase stays close, 30 cm behind the round, but over the last 40 cm it pulls back to the hold framing, so the impact beat is already wide. No cut.
			const float Pb = Smooth(1.f - float((EntryOf(R0) - R0.P).Size()) / 40.f);
			if (Pb > 0.f)
			{
				if (!bHoldPre) { ComputeHold(Focus); bHoldPre = true; }
				FVector He, Hl;
				HoldPose(He, Hl, HoldYaw);
				Eye = FMath::Lerp(Eye, He, Pb); Look = FMath::Lerp(Look, Hl, Pb); Fov = FMath::Lerp(Fov, FMath::Clamp(CvCamHoldFov.GetValueOnGameThread(), 20.f, 100.f), Pb);
			}
			PlaceCamera(Eye, Look, Fov);
			if (ShotStage == 0 && A > 0.45f) { Snap(TEXT("flight")); ShotStage = 1; }
		}
		else
		{
			const FRound& R0 = Rounds[0];
			{
				if (OrbitT0 < 0.f)
				{
					if (!bHoldPre) { ComputeHold(Focus); bHoldPre = true; }
					BlendFrom = LastEye;
					OrbitT0 = CamT;
					OrbitDeg = 0.f;
				}
				const float Since = CamT - OrbitT0;
				// gore6: one framing for the whole burst (the cluster centroid, no per-round re-aim). The camera orbits the body at the hold distance, wound side first,
				// at roll.CamOrbit deg/s of real time, and stands still for 0.3 s each time another round arrives.
				if (CamT >= OrbitPauseUntil) { OrbitDeg = FMath::Min(OrbitDeg + FMath::Max(CvCamOrbit.GetValueOnGameThread(), 0.f) * Dt, FMath::Max(CvCamOrbitMax.GetValueOnGameThread(), 0.f)); }
				const float Sign = HoldYaw >= 0.f ? 1.f : -1.f;
				FVector HoldEye, HoldLook;
				HoldPose(HoldEye, HoldLook, HoldYaw + Sign * OrbitDeg + (CvHoldExit.GetValueOnGameThread() > 0 ? 180.f : 0.f));   // test: roll.CamHoldExit puts the eye on the exit side
				const float Bl = Smooth(Since / 0.45f);
				const FVector Eye = FMath::Lerp(BlendFrom, HoldEye, Bl);
				PlaceCamera(Eye, HoldLook, FMath::Clamp(CvCamHoldFov.GetValueOnGameThread(), 20.f, 100.f));
				if (!bHoldLogged && Since >= 0.5f)
				{
					bHoldLogged = true;
					LogCoverage(TEXT("hold"));
				}
				if (ARollGore* Gc = ARollGore::Get(GetWorld())) { Gc->CapVisible(24, 12); }   // clutter cap while the cam holds: 24 chunks, 12 of them bone
				if (bAllDone && !bHoldClean && CamT - AllDoneAt > 0.3f)
				{
					// After the last round lands: the skeleton overlay goes, the skin comes back with its holes. The ledger stays.
					bHoldClean = true;
					for (UStaticMeshComponent* Pc : Parts) { if (Pc) { Pc->SetVisibility(false); } }
					for (int32 Bi = 0; Bi < Bullets.Num(); ++Bi) { Bullets[Bi]->SetVisibility(false); Noses[Bi]->SetVisibility(false); Cones[Bi]->SetVisibility(false); }
					O->SetXray(false, nullptr);
				}
			}
			LastEye = Cam->GetComponentLocation();
			if (MistSnapAt > 0.f && GetWorld()->GetRealTimeSeconds() >= MistSnapAt) { MistSnapAt = -1.f; Snap(TEXT("mistN")); }
			if (!bSnapMist && R0.State >= ERound::Body && R0.BodyT > 0.12f) { bSnapMist = true; Snap(TEXT("mist")); }   // gore5: the entry mist lives 0.25 s real
			if (ShotStage == 1 && R0.State >= ERound::Body && R0.BodyT > 0.6f) { Snap(TEXT("wound")); ShotStage = 2; }
			if (!bSnapExit && R0.State == ERound::Done) { if (ExitSnapAt < 0.f) { ExitSnapAt = CamT + 0.3f; } else if (CamT >= ExitSnapAt) { bSnapExit = true; Snap(TEXT("exit")); } }
			if (bAllDone && ShotStage == 2 && CamT - AllDoneAt > 0.9f) { Snap(TEXT("hold")); ShotStage = 3; LogCoverage(TEXT("hold+0.9")); }
			if (bAllDone && !bSnapOrbit && CamT - AllDoneAt > FMath::Max(CvCamHoldSecs.GetValueOnGameThread() - 0.4f, 1.f)) { bSnapOrbit = true; Snap(TEXT("orbit")); LogCoverage(TEXT("orbit")); }
			if (bAllDone && CamT - AllDoneAt >= FMath::Max(CvCamHoldSecs.GetValueOnGameThread(), 0.5f))
			{
				// Through the last exit and 0.6 s of slow orbit: the skin comes back (with its wounds) and the world speeds up.
				O->SetXray(false, nullptr);
				DropFrom = LastEye;
				SetPhase(EPhase::Drop);
			}
		}
		if (Phase == EPhase::Flight) { LastEye = Cam->GetComponentLocation(); }
		return;
	}

	if (Phase == EPhase::Drop)
	{
		const float T = FMath::Clamp(PhaseT / (1.5f * Slow()), 0.f, 1.f);
		Dilation = FMath::Lerp(DilWound(), 1.f, T * T * T);
		if (GetWorld()->GetNetMode() != NM_Client) { UGameplayStatics::SetGlobalTimeDilation(GetWorld(), FMath::Clamp(Dilation, 0.002f, 1.f)); }   // server owns dilation
		FVector Focus = FVector::ZeroVector;
		for (const FRound& R : Rounds) { Focus += EntryOf(R); }
		Focus /= float(Rounds.Num());
		const FVector Pelvis = O->GetMesh() && O->GetMesh()->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE ? O->GetMesh()->GetBoneLocation(TEXT("pelvis")) : O->GetActorLocation();
		const FVector Far = Focus + Dir * -170.f + Right * 170.f + Up * 95.f;
		FVector Eye = FMath::Lerp(DropFrom, Far, Smooth(T));
		// gore6: the body falls while the eye slides; never let the eye come nearer to the chest than the hold distance (the straight lerp used to cut through the shirt).
		{
			const FVector Mid = Pelvis + FVector(0.f, 0.f, 30.f);
			const FVector Off = Eye - Mid;
			const float MinD = FMath::Max(HoldD, 120.f);
			if (Off.Size() < MinD) { Eye = Mid + Off.GetSafeNormal() * MinD; }
		}
		PlaceCamera(Eye, FMath::Lerp(Focus, Pelvis + FVector(0.f, 0.f, 30.f), T), FMath::Lerp(FMath::Clamp(CvCamHoldFov.GetValueOnGameThread(), 20.f, 100.f), 55.f, T));
		if (ShotStage == 3 && T > 0.12f) { Snap(TEXT("drop")); ShotStage = 4; }
		if (ShotStage == 4 && T > 0.5f) { Snap(TEXT("late")); ShotStage = 5; }
		if (T >= 1.f)
		{
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0)) { PC->SetViewTargetWithBlend(C, 0.35f); }
			SetPhase(EPhase::Return);
		}
		return;
	}

	if (Phase == EPhase::Return)
	{
		if (PhaseT > 0.4f)
		{
			TearDown();
			SetPhase(EPhase::Idle);
		}
	}
}

void ARollKillCam::DrawLedger(UCanvas* Canvas) const
{
	if (!Canvas || LedgerAlpha <= 0.f || Ledger.Num() == 0) { return; }
	UFont* Big = GEngine->GetLargeFont();
	UFont* Mid = GEngine->GetMediumFont();
	const float X = 48.f;
	const float LineH = 26.f;
	const float H = 46.f + LineH * (Ledger.Num() - 1) + 24.f;
	const float Y = Canvas->SizeY - H - 56.f;
	FCanvasTileItem Box(FVector2D(X - 18.f, Y - 14.f), FVector2D(420.f, H), FLinearColor(0.f, 0.f, 0.f, 0.55f * LedgerAlpha));
	Box.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Box);
	FCanvasTextItem Head(FVector2D(X, Y), FText::FromString(Ledger[0]), Big, FLinearColor(1.f, 0.95f, 0.85f, LedgerAlpha));
	Head.EnableShadow(FLinearColor::Black);
	Canvas->DrawItem(Head);
	for (int32 I = 1; I < Ledger.Num(); ++I)
	{
		const bool bEnd = Ledger[I].StartsWith(TEXT("Exit")) || Ledger[I].StartsWith(TEXT("Round retained"));
		const bool bEntry = Ledger[I].StartsWith(TEXT("Entry"));
		const FLinearColor Col = bEntry || bEnd ? FLinearColor(0.75f, 0.8f, 0.9f, LedgerAlpha) : FLinearColor(1.f, 0.35f, 0.3f, LedgerAlpha);
		FCanvasTextItem Line(FVector2D(X, Y + 40.f + LineH * (I - 1)), FText::FromString(Ledger[I]), Mid, Col);
		Line.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Line);
	}
}

void RollDrawKillCamLedger(UCanvas* Canvas, UWorld* World)
{
	if (!Canvas || !World) { return; }
	// The rider's blood: a red wash that creeps in from the edges when hit, and closes over everything when it ends.
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0))
	{
		(void)PC;   // rider-blood wash dropped: no player car in The Range
	}
	if (ARollKillCam* C = ARollKillCam::Get(World, false)) { C->DrawLedger(Canvas); }
}
