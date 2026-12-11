#include "RollWardrobe.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "ChaosClothAsset/ClothAssetBase.h"
#include "ChaosClothAsset/ClothComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RollOpp.h"
#include "RollGore.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TheRange.h"

namespace
{
	TAutoConsoleVariable<int32> CvWardrobe(TEXT("roll.Wardrobe"), 1, TEXT("Range: 1 = dress the MetaHuman targets from Content/Roll/Opps/wardrobe.txt (Fab MetaHuman outfits), 0 = bare body."));
	TAutoConsoleVariable<FString> CvWardrobeBody(TEXT("roll.WardrobeBody"), TEXT("m_med_nrw"), TEXT("Wardrobe: body type to dress (default m_med_nrw = male medium normal-weight, GUY). Only CA_<name>_<body> cloth assets are worn; every other body type (f_*, *_ovw) is rejected."));
	TAutoConsoleVariable<FString> CvFitted(TEXT("roll.WardrobeFitted"), TEXT("/Game/MetaHumans/GUY/Clothing/GUY_Outfits.GUY_Outfits"), TEXT("Wardrobe: the fitted outfit the MetaHuman Creator assembled for GUY (a skeletal mesh on the MetaHuman skeleton, leader-posed). Empty = off, then the loose Fab garments (wardrobe.txt) dress the body."));
	TAutoConsoleVariable<FString> CvCapXf(TEXT("roll.CapXf"), TEXT("12 0 0  0 90 90  0.6"), TEXT("Wardrobe: the Fab cap on the head socket: x y z (cm), pitch yaw roll (deg), uniform scale."));
	TAutoConsoleVariable<int32> CvWardrobeSeed(TEXT("roll.WardrobeSeed"), -1, TEXT("Wardrobe: -1 = a random outfit per target, else every target uses this seed."));

	const TCHAR* const Slots[] = { TEXT("top"), TEXT("bottom"), TEXT("shoes"), TEXT("outer"), TEXT("head") };
	constexpr int32 NumSlots = UE_ARRAY_COUNT(Slots);
	
	TArray<FString> GBySlot[NumSlots];   // garment folders (/Game/Fab/MetaHuman/Jeans_slm) per slot
	bool GLoaded = false;

	int32 SlotIndex(const FString& S)
	{
		for (int32 I = 0; I < NumSlots; ++I) { if (S.Equals(Slots[I], ESearchCase::IgnoreCase)) { return I; } }
		return INDEX_NONE;
	}

	void Load()
	{
		if (GLoaded) { return; }
		GLoaded = true;
		FString Text;
		const FString File = FPaths::ProjectContentDir() / TEXT("Roll/Opps/wardrobe.txt");
		if (!FFileHelper::LoadFileToString(Text, *File))
		{
			UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe: no %s, bare bodies"), *File);
			return;
		}
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines);
		for (FString& L : Lines)
		{
			L.TrimStartAndEndInline();
			if (L.IsEmpty() || L.StartsWith(TEXT("#"))) { continue; }
			FString Slot, Path;
			if (!L.Split(TEXT(","), &Slot, &Path)) { continue; }
			const int32 I = SlotIndex(Slot.TrimStartAndEnd());
			Path.TrimStartAndEndInline();
			if (I != INDEX_NONE && !Path.IsEmpty()) { GBySlot[I].AddUnique(Path); }
		}
		FString Counts;
		for (int32 I = 0; I < NumSlots; ++I) { Counts += FString::Printf(TEXT("%s %d  "), Slots[I], GBySlot[I].Num()); }
		UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe: wardrobe.txt garments: %s"), *Counts);
	}

	/** The body-size garment: <Garment>/ClothAssets/CA_<name>_m_med_nrw (a single-size Chaos cloth asset skinned to the MetaHuman skeleton). */
	FString FindCloth(const FString& GarmentDir)
	{
		const FString SizeSuffix = TEXT("_") + CvWardrobeBody.GetValueOnGameThread();
		IAssetRegistry& AR = IAssetRegistry::GetChecked();
		for (const TCHAR* Sub : { TEXT("ClothAssets"), TEXT("clothassets") })
		{
			TArray<FAssetData> Assets;
			AR.GetAssetsByPath(FName(*(GarmentDir / Sub)), Assets, false);
			if (Assets.Num() == 0)
			{
				AR.ScanPathsSynchronous({ GarmentDir / Sub }, false);
				AR.GetAssetsByPath(FName(*(GarmentDir / Sub)), Assets, false);
			}
			FString Best;
			for (const FAssetData& A : Assets)
			{
				const FString N = A.AssetName.ToString();
				const FString Lower = N.ToLower();
				// Exact body type only: CA_<name>_m_med_nrw. Never another body type's asset (f_med_*, *_ovw), never a DataFlow (DF_*).
				if (!Lower.StartsWith(TEXT("ca_")) || !Lower.EndsWith(SizeSuffix.ToLower())) { continue; }
				if (Lower.Contains(TEXT("_f_med_")) && !SizeSuffix.StartsWith(TEXT("_f_"))) { continue; }
				if (Best.IsEmpty() || N.Len() < Best.Len()) { Best = A.GetObjectPathString(); }
			}
			if (!Best.IsEmpty()) { return Best; }
		}
		return FString();
	}
}

namespace RollWardrobe
{
	int32 PickSeed(int32 TargetIndex)
	{
		const int32 Forced = CvWardrobeSeed.GetValueOnGameThread();
		if (Forced >= 0) { return Forced; }
		return (FMath::Rand() ^ (TargetIndex * 7919)) & 0x7fffff;
	}

	/** The fitted outfit: a skeletal mesh (shirt + shorts, baked to GUY's body shape) leader-posed on the body, wearing M_RollWoundCloth so it takes the wound holes and blooms. */
	static bool DressFitted(ARollOpp* Opp, USkeletalMeshComponent* Body, FRandomStream& Rs, int32 TargetIndex, int32 Generation)
	{
		const FString Path = CvFitted.GetValueOnGameThread();
		if (Path.IsEmpty()) { return false; }
		USkeletalMesh* Outfit = LoadObject<USkeletalMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Outfit) { UE_LOG(LogTheRange, Warning, TEXT("ROLL wardrobe: fitted outfit %s did not load as a skeletal mesh"), *Path); return false; }
		USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(Opp, *FString::Printf(TEXT("Fitted_%d_%d"), TargetIndex, Generation));
		C->SetSkeletalMesh(Outfit);
		C->SetupAttachment(Body);
		C->SetRelativeTransform(FTransform::Identity);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->bCastDynamicShadow = true;
		C->RegisterComponent();
		C->SetLeaderPoseComponent(Body);
		TheRangeInkId(C);
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollWoundCloth.M_RollWoundCloth"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		// Shirt and shorts colours: dark and washed palettes a crew would wear.
		const FLinearColor Shirts[] = { FLinearColor(0.62f, 0.60f, 0.56f), FLinearColor(0.035f, 0.035f, 0.04f), FLinearColor(0.07f, 0.09f, 0.2f), FLinearColor(0.26f, 0.025f, 0.03f), FLinearColor(0.7f, 0.7f, 0.68f), FLinearColor(0.1f, 0.2f, 0.16f), FLinearColor(0.3f, 0.3f, 0.32f) };
		const FLinearColor Shorts[] = { FLinearColor(0.03f, 0.03f, 0.035f), FLinearColor(0.05f, 0.08f, 0.18f), FLinearColor(0.2f, 0.17f, 0.11f), FLinearColor(0.12f, 0.12f, 0.13f), FLinearColor(0.045f, 0.07f, 0.04f) };
		const FLinearColor ShirtC = Shirts[Rs.RandRange(0, UE_ARRAY_COUNT(Shirts) - 1)];
		const FLinearColor ShortC = Shorts[Rs.RandRange(0, UE_ARRAY_COUNT(Shorts) - 1)];
		TArray<UMaterialInstanceDynamic*> Mids;
		FString SlotList;
		for (int32 Slot = 0; Slot < C->GetNumMaterials(); ++Slot)
		{
			const FString SlotName = Outfit->GetMaterials().IsValidIndex(Slot) ? Outfit->GetMaterials()[Slot].MaterialSlotName.ToString() : FString();
			SlotList += FString::Printf(TEXT("[%d %s] "), Slot, *SlotName);
			if (!Parent) { continue; }
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Parent, Opp);
			const bool bShorts = SlotName.Contains(TEXT("Short"), ESearchCase::IgnoreCase);
			const FLinearColor Col = bShorts ? ShortC : ShirtC;
			Mid->SetVectorParameterValue(TEXT("Color"), Col);
			C->SetMaterial(Slot, Mid);
			Mids.Add(Mid);
		}
		if (Mids.Num() > 0) { Opp->GetWoundBuffer(true)->AddSkin(Mids); }
		UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe fitted: target %d %s bones %d materials %d %s wound cloth %s"), TargetIndex, *Outfit->GetName(), Outfit->GetRefSkeleton().GetNum(), C->GetNumMaterials(), *SlotList, Parent ? TEXT("on") : TEXT("MISSING (run make_look)"));
		return true;
	}

	/** A non-garment mesh from wardrobe.txt (`head,mesh:/Game/...`): the Fab cap, on the head socket at roll.CapXf. */
	static bool AttachMesh(ARollOpp* Opp, USkeletalMeshComponent* Body, const FString& ObjPath, int32 TargetIndex, int32 Generation)
	{
		UObject* Obj = LoadObject<UObject>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Obj) { UE_LOG(LogTheRange, Warning, TEXT("ROLL wardrobe: mesh %s did not load"), *ObjPath); return false; }
		TArray<FString> P;
		FString CapStr = CvCapXf.GetValueOnGameThread();
		{ TArray<FString> Cands; CapStr.ParseIntoArray(Cands, TEXT(";")); if (Cands.Num() > 1) { CapStr = Cands[TargetIndex % Cands.Num()]; } }   // roll.CapXf "a;b;c": one candidate per target, for tuning by frame
		CapStr.ReplaceInline(TEXT("|"), TEXT(" "));   // "|" works as a number separator on the command line
		CapStr.ParseIntoArrayWS(P);
		auto F = [&P](int32 I, float D) { return P.IsValidIndex(I) ? FCString::Atof(*P[I]) : D; };
		const FTransform Xf(FRotator(F(3, 0.f), F(4, 0.f), F(5, 0.f)), FVector(F(0, 0.f), F(1, 0.f), F(2, 0.f)), FVector(F(6, 1.f)));
		USceneComponent* Made = nullptr;
		if (UStaticMesh* SM = Cast<UStaticMesh>(Obj))
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Opp, *FString::Printf(TEXT("Cap_%d_%d"), TargetIndex, Generation));
			C->SetStaticMesh(SM);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Made = C;
		}
		else if (USkeletalMesh* Sk = Cast<USkeletalMesh>(Obj))
		{
			USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(Opp, *FString::Printf(TEXT("Cap_%d_%d"), TargetIndex, Generation));
			C->SetSkeletalMesh(Sk);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Made = C;
		}
		if (!Made) { return false; }
		Made->SetupAttachment(Body, TEXT("head"));
		Made->SetRelativeTransform(Xf);
		Made->RegisterComponent();
		if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Made)) { Prim->bCastDynamicShadow = true; TheRangeInkId(Prim); }
		{
			FBoxSphereBounds Bn = Cast<UPrimitiveComponent>(Made) ? Cast<UPrimitiveComponent>(Made)->Bounds : FBoxSphereBounds();
			const FTransform HT = Body->GetSocketTransform(TEXT("head"), RTS_World);
			UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe cap: target %d %s (%s) at %s | local bounds ext %s | head fwd %s up %s"), TargetIndex, *Obj->GetName(), *Obj->GetClass()->GetName(), *CapStr, *(Bn.BoxExtent / FMath::Max(F(6, 1.f), 0.0001f)).ToString(), *HT.GetUnitAxis(EAxis::X).ToString(), *HT.GetUnitAxis(EAxis::Z).ToString());
		}
		return true;
	}

	int32 Dress(ARollOpp* Opp, USkeletalMeshComponent* Body, int32 Seed, int32 TargetIndex, int32 Generation)
	{
		if (!Opp || !Body || CvWardrobe.GetValueOnGameThread() == 0) { return 0; }
		Load();
		FRandomStream Rs(Seed * 7919 + 17);
		FString Names[NumSlots];
		int32 Count = 0, Lods = 0;
		// The fitted outfit (shirt + shorts, baked to GUY) replaces the loose top/bottom/outer garments, which poked through him; shoes and head stay from the list.
		const bool bFitted = DressFitted(Opp, Body, Rs, TargetIndex, Generation);
		if (bFitted) { ++Count; }
		for (int32 S = 0; S < NumSlots; ++S)
		{
			const TArray<FString>& Opts = GBySlot[S];
			if (Opts.Num() == 0) { continue; }
			// Always consume the same randoms so a slot's pick does not depend on the others being present.
			const float Chance = Rs.FRand();
			const int32 Pick = Rs.RandRange(0, Opts.Num() - 1);
			if (S == 3 && Chance >= 0.5f) { continue; }   // outer
			if (S == 4 && Chance >= 0.4f) { continue; }   // head
			if (bFitted && (S == 0 || S == 1 || S == 3)) { continue; }
			if (Opts[Pick].StartsWith(TEXT("mesh:")))
			{
				if (AttachMesh(Opp, Body, Opts[Pick].Mid(5), TargetIndex, Generation)) { Names[S] = TEXT("cap"); ++Count; }
				continue;
			}
			const FString AssetPath = FindCloth(Opts[Pick]);
			if (AssetPath.IsEmpty()) { UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe: %s has no %s mesh, skipped"), *Opts[Pick], *CvWardrobeBody.GetValueOnGameThread()); continue; }
			UChaosClothAssetBase* Asset = LoadObject<UChaosClothAssetBase>(nullptr, *AssetPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Asset) { UE_LOG(LogTheRange, Warning, TEXT("ROLL wardrobe: %s did not load"), *AssetPath); continue; }
			if (!Asset->GetName().ToLower().Contains(CvWardrobeBody.GetValueOnGameThread().ToLower())) { UE_LOG(LogTheRange, Warning, TEXT("ROLL wardrobe: %s is not body %s, skipped"), *Asset->GetName(), *CvWardrobeBody.GetValueOnGameThread()); continue; }
			UChaosClothComponent* C = NewObject<UChaosClothComponent>(Opp, *FString::Printf(TEXT("Wardrobe_%d_%d_%s"), TargetIndex, Generation, Slots[S]));
			C->SetEnableSimulation(false);   // v1: skinned only, no Chaos sim
			C->SetAsset(Asset);
			C->SetupAttachment(Body);
			C->SetRelativeTransform(FTransform::Identity);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetGenerateOverlapEvents(false);
			C->bCastDynamicShadow = true;
			C->RegisterComponent();
			C->SetLeaderPoseComponent(Body);
			TheRangeInkId(C);
			Names[S] = Asset->GetName();
			const int32 L = Asset->GetLODNum();
			Lods = FMath::Max(Lods, L);
			UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe garment: target %d %s %s lods %d materials %d bones %d"), TargetIndex, Slots[S], *Asset->GetPathName(), L, Asset->GetMaterials().Num(), Asset->GetRefSkeleton().GetNum());
			if (TargetIndex == 0)
			{
				FString Mats;
				for (int32 M = 0; M < Asset->GetMaterials().Num(); ++M) { Mats += FString::Printf(TEXT("[%d %s -> %s] "), M, *Asset->GetMaterials()[M].MaterialSlotName.ToString(), Asset->GetMaterials()[M].MaterialInterface ? *Asset->GetMaterials()[M].MaterialInterface->GetName() : TEXT("none")); }
				UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe slots: %s %s"), Slots[S], *Mats);
			}
			++Count;
		}
		const auto N = [&](int32 S) { return Names[S].IsEmpty() ? FString(TEXT("-")) : Names[S]; };
		UE_LOG(LogTheRange, Display, TEXT("ROLL wardrobe: target %d seed %d top %s bottom %s shoes %s outer %s head %s lods %d"),
			TargetIndex, Seed, *N(0), *N(1), *N(2), *N(3), *N(4), Lods);
		return Count;
	}
}
