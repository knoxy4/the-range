#include "OverwatchAnatomy.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "UObject/UObjectGlobals.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OverwatchBulletCam.h"
#include "RollCam.h"
#include "RollOpp.h"
#include "TheRange.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionNormalize.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionTransform.h"
#endif

namespace
{
	TAutoConsoleVariable<int32> CvHdAnatomy(TEXT("ow.HdAnatomy"), 1, TEXT("1 = the kill-cam and bullet-cam show OVERWATCH's HD anatomy (Z-Anatomy) in the glassed body instead of ROLL's primitive pieces."));
	TAutoConsoleVariable<int32> CvHdAnatomyLog(TEXT("ow.HdAnatomyLog"), 1, TEXT("1 = log what the HD anatomy shows and what a cam's track crosses."));
	TAutoConsoleVariable<float> CvHdStruckGlow(TEXT("ow.HdStruckGlow"), 2.5f, TEXT("HD anatomy: emissive strength on a structure the round has passed (times its glow, which settles to 0.6)."));

	struct FPartDef { FName Name; FString Label; EOwTissue Tissue; FName Bone; };
	struct FFit { FString MeshPkg; TMap<FName, FTransform> Rel; };

	EOwTissue ParseTissue(const FString& S)
	{
		static const TMap<FString, EOwTissue> M = {
			{ TEXT("bone"), EOwTissue::Bone }, { TEXT("cartilage"), EOwTissue::Cartilage }, { TEXT("brain"), EOwTissue::Brain }, { TEXT("cord"), EOwTissue::Cord },
			{ TEXT("heart"), EOwTissue::Heart }, { TEXT("lung"), EOwTissue::Lung }, { TEXT("liver"), EOwTissue::Liver }, { TEXT("spleen"), EOwTissue::Spleen },
			{ TEXT("kidney"), EOwTissue::Kidney }, { TEXT("pancreas"), EOwTissue::Pancreas }, { TEXT("gut"), EOwTissue::Gut }, { TEXT("bowel"), EOwTissue::Bowel },
			{ TEXT("bladder"), EOwTissue::Bladder }, { TEXT("muscle"), EOwTissue::Muscle }, { TEXT("airway"), EOwTissue::Airway }, { TEXT("artery"), EOwTissue::Artery },
			{ TEXT("vein"), EOwTissue::Vein } };
		const EOwTissue* T = M.Find(S);
		return T ? *T : EOwTissue::Muscle;
	}

	/** anatomy.txt and every fit_<body>.txt, read once. */
	struct FDb
	{
		bool bLoaded = false;
		TArray<FPartDef> Defs;
		TArray<FFit> Fits;
		void Load()
		{
			if (bLoaded) { return; }
			bLoaded = true;
			const FString Dir = FPaths::ProjectContentDir() / TEXT("Overwatch/Anatomy");
			TArray<FString> Lines;
			if (FFileHelper::LoadFileToStringArray(Lines, *(Dir / TEXT("anatomy.txt"))))
			{
				for (const FString& L : Lines)
				{
					if (L.IsEmpty() || L.StartsWith(TEXT("#"))) { continue; }
					TArray<FString> F;
					L.ParseIntoArray(F, TEXT("|"));
					if (F.Num() < 4) { continue; }
					Defs.Add({ FName(*F[0]), F[1], ParseTissue(F[2]), FName(*F[3]) });
				}
			}
			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *(Dir / TEXT("fit_*.txt")), true, false);
			for (const FString& File : Files)
			{
				TArray<FString> FL;
				if (!FFileHelper::LoadFileToStringArray(FL, *(Dir / File)) || FL.Num() < 2) { continue; }
				FFit Fit;
				for (const FString& L : FL)
				{
					TArray<FString> F;
					L.ParseIntoArrayWS(F);
					if (F.Num() == 2 && F[0] == TEXT("mesh")) { Fit.MeshPkg = F[1]; continue; }
					if (F.Num() < 11) { continue; }
					auto D = [&F](int32 I) { return FCString::Atod(*F[I]); };
					const FQuat Q = FQuat(D(4), D(5), D(6), D(7)).GetNormalized();
					Fit.Rel.Add(FName(*F[0]), FTransform(Q, FVector(D(1), D(2), D(3)), FVector(D(8), D(9), D(10))));
				}
				if (!Fit.MeshPkg.IsEmpty()) { Fits.Add(MoveTemp(Fit)); }
			}
			UE_LOG(LogTheRange, Display, TEXT("OW anatomy: %d parts, %d body fits in %s"), Defs.Num(), Fits.Num(), *Dir);
		}
		const FFit* FitFor(const USkeletalMeshComponent* Body)
		{
			Load();
			const USkeletalMesh* SM = Body ? Body->GetSkeletalMeshAsset() : nullptr;
			if (!SM) { return nullptr; }
			const FString Pkg = SM->GetPackage()->GetName();
			for (const FFit& F : Fits) { if (F.MeshPkg == Pkg) { return &F; } }
			return nullptr;
		}
	};
	FDb GDb;

	TArray<TWeakObjectPtr<UOverwatchAnatomyComponent>> GShown;

	/** Lit tissue: subsurface, two-sided, colour and roughness broken up by a local-space noise, a wet fresnel sheen, an emissive glow for the struck parts. */
	UMaterialInterface* TissueMaster()
	{
#if WITH_EDITOR
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwAnatomyTissue"), RF_Transient);
		M->MaterialDomain = MD_Surface;
		M->BlendMode = BLEND_Masked;   // the wound opens the surface where the channel runs
		M->SetShadingModel(MSM_Subsurface);
		M->TwoSided = true;
		TArray<UMaterialExpression*> All;
		auto Vec = [M, &All](const TCHAR* N, const FLinearColor& C) { auto* E = NewObject<UMaterialExpressionVectorParameter>(M); E->ParameterName = N; E->DefaultValue = C; All.Add(E); return E; };
		auto Sca = [M, &All](const TCHAR* N, float V) { auto* E = NewObject<UMaterialExpressionScalarParameter>(M); E->ParameterName = N; E->DefaultValue = V; All.Add(E); return E; };
		auto Mul = [M, &All](UMaterialExpression* A, UMaterialExpression* B) { auto* E = NewObject<UMaterialExpressionMultiply>(M); E->A.Connect(0, A); E->B.Connect(0, B); All.Add(E); return E; };
		auto MulC = [M, &All](UMaterialExpression* A, float B) { auto* E = NewObject<UMaterialExpressionMultiply>(M); E->A.Connect(0, A); E->ConstB = B; All.Add(E); return E; };
		auto Add = [M, &All](UMaterialExpression* A, UMaterialExpression* B) { auto* E = NewObject<UMaterialExpressionAdd>(M); E->A.Connect(0, A); E->B.Connect(0, B); All.Add(E); return E; };
		auto AddC = [M, &All](UMaterialExpression* A, float B) { auto* E = NewObject<UMaterialExpressionAdd>(M); E->A.Connect(0, A); E->ConstB = B; All.Add(E); return E; };

		auto* Col = Vec(TEXT("Color"), FLinearColor(0.8f, 0.75f, 0.62f));
		auto* Sub = Vec(TEXT("SubColor"), FLinearColor(0.8f, 0.3f, 0.2f));
		auto* Hi = Vec(TEXT("HiColor"), FLinearColor(1.f, 0.11f, 0.015f));   // struck tissue: a saturated red-orange (the old pale amber washed out behind the skin glass)
		auto* Rough = Sca(TEXT("Rough"), 0.5f);
		auto* Pores = Sca(TEXT("Pores"), 0.2f);
		auto* Sheen = Sca(TEXT("Sheen"), 0.2f);
		auto* Glow = Sca(TEXT("Glow"), 0.f);
		auto* Spec = Sca(TEXT("Spec"), 0.5f);
		auto* Lp = NewObject<UMaterialExpressionLocalPosition>(M); All.Add(Lp);
		auto* Nz = NewObject<UMaterialExpressionNoise>(M); All.Add(Nz);
		Nz->Position.Connect(0, Lp);
		Nz->Scale = 0.6f; Nz->Levels = 4; Nz->OutputMin = -1.f; Nz->OutputMax = 1.f; Nz->bTurbulence = false;
		auto* Fine = NewObject<UMaterialExpressionNoise>(M); All.Add(Fine);
		Fine->Position.Connect(0, Lp);
		Fine->Scale = 4.f; Fine->Levels = 2; Fine->OutputMin = -1.f; Fine->OutputMax = 1.f;
		auto* Mix = Add(Nz, MulC(Fine, 0.5f));
		auto* Tint = AddC(Mul(Mix, Pores), 1.f);                     // 1 +- pores
		auto* Base0 = Mul(Col, Tint);
		auto* Rough0 = Add(Rough, MulC(Mul(Mix, Pores), 0.6f));

		// the wound, in this part's local space (set per part when a round's track crosses it): distance to the track segment A-B
		auto Sub2 = [M, &All](UMaterialExpression* A, UMaterialExpression* B) { auto* E = NewObject<UMaterialExpressionSubtract>(M); E->A.Connect(0, A); E->B.Connect(0, B); All.Add(E); return E; };
		auto* WA = Vec(TEXT("WoundA"), FLinearColor(1e6f, 1e6f, 1e6f));
		auto* WB = Vec(TEXT("WoundB"), FLinearColor(1e6f, 1e6f, 1e6f + 1.f));
		auto* CutR = Sca(TEXT("CutR"), 0.f);      // the channel's lumen: the surface is open inside it
		auto* TearR = Sca(TEXT("TearR"), 0.f);    // torn, bruised, bloody tissue around it
		auto* Stretch = Sca(TEXT("Stretch"), 0.f);// temporary cavity: how far the tissue is pushed out right now
		auto* Fall = Sca(TEXT("StretchR"), 5.f);  // and how far from the track that push reaches
		auto* A3 = NewObject<UMaterialExpressionComponentMask>(M); A3->Input.Connect(0, WA); A3->R = A3->G = A3->B = 1; A3->A = 0; All.Add(A3);
		auto* B3 = NewObject<UMaterialExpressionComponentMask>(M); B3->Input.Connect(0, WB); B3->R = B3->G = B3->B = 1; B3->A = 0; All.Add(B3);
		auto* AB = Sub2(B3, A3);
		auto* AP = Sub2(Lp, A3);
		auto* Num = NewObject<UMaterialExpressionDotProduct>(M); Num->A.Connect(0, AP); Num->B.Connect(0, AB); All.Add(Num);
		auto* Den = NewObject<UMaterialExpressionDotProduct>(M); Den->A.Connect(0, AB); Den->B.Connect(0, AB); All.Add(Den);
		auto* DenM = NewObject<UMaterialExpressionMax>(M); DenM->A.Connect(0, Den); DenM->ConstB = 0.0001f; All.Add(DenM);
		auto* Tq = NewObject<UMaterialExpressionDivide>(M); Tq->A.Connect(0, Num); Tq->B.Connect(0, DenM); All.Add(Tq);
		auto* Ts = NewObject<UMaterialExpressionSaturate>(M); Ts->Input.Connect(0, Tq); All.Add(Ts);
		auto* Cl = Add(A3, Mul(AB, Ts));
		auto* Dst = NewObject<UMaterialExpressionDistance>(M); Dst->A.Connect(0, Lp); Dst->B.Connect(0, Cl); All.Add(Dst);
		auto* DstR = Add(Dst, MulC(Mix, 0.35f));                   // a ragged edge, not a drilled hole
		// open inside the lumen
		auto* Mask = NewObject<UMaterialExpressionSaturate>(M); Mask->Input.Connect(0, AddC(MulC(Sub2(DstR, CutR), 2.f), 0.5f)); All.Add(Mask);
		// torn tissue: dark, wet, blood-filled toward the track
		auto* TearDen = NewObject<UMaterialExpressionMax>(M); TearDen->A.Connect(0, TearR); TearDen->ConstB = 0.01f; All.Add(TearDen);
		auto* TearQ = NewObject<UMaterialExpressionDivide>(M); TearQ->A.Connect(0, Sub2(TearR, DstR)); TearQ->B.Connect(0, TearDen); All.Add(TearQ);
		auto* Tear = NewObject<UMaterialExpressionSaturate>(M); Tear->Input.Connect(0, MulC(TearQ, 1.6f)); All.Add(Tear);
		auto* Blood = Vec(TEXT("BloodColor"), FLinearColor(0.09f, 0.006f, 0.004f));
		auto* Base = NewObject<UMaterialExpressionLinearInterpolate>(M); Base->A.Connect(0, Base0); Base->B.Connect(0, Blood); Base->Alpha.Connect(0, MulC(Tear, 0.92f)); All.Add(Base);
		auto* RoughV = NewObject<UMaterialExpressionLinearInterpolate>(M); RoughV->A.Connect(0, Rough0); RoughV->ConstB = 0.08f; RoughV->Alpha.Connect(0, Tear); All.Add(RoughV);
		// temporary cavity stretch: push the surface away from the track (local space -> world), fading with distance
		auto* Away = NewObject<UMaterialExpressionNormalize>(M); Away->VectorInput.Connect(0, Sub2(Lp, Cl)); All.Add(Away);
		auto* FallQ = NewObject<UMaterialExpressionDivide>(M); FallQ->A.Connect(0, Dst); FallQ->B.Connect(0, Fall); All.Add(FallQ);
		auto* OneM = NewObject<UMaterialExpressionOneMinus>(M); OneM->Input.Connect(0, FallQ); All.Add(OneM);
		auto* Near = NewObject<UMaterialExpressionSaturate>(M); Near->Input.Connect(0, OneM); All.Add(Near);
		auto* Push = Mul(Mul(Away, Mul(Near, Near)), Stretch);
		auto* PushW = NewObject<UMaterialExpressionTransform>(M); PushW->Input.Connect(0, Push); PushW->TransformSourceType = TRANSFORMSOURCE_Local; PushW->TransformType = TRANSFORM_World; All.Add(PushW);

		auto* Fres = NewObject<UMaterialExpressionFresnel>(M); All.Add(Fres);
		Fres->Exponent = 4.f; Fres->BaseReflectFraction = 0.02f;
		auto* SheenE = Mul(Mul(Fres, Sheen), Col);
		auto* GlowE = Mul(Hi, Glow);
		// struck tissue goes dark under its glow, so the orange reads as orange: over a sunlit white bone it tonemapped to peach
		auto* GlowA = NewObject<UMaterialExpressionSaturate>(M); GlowA->Input.Connect(0, Glow); All.Add(GlowA);
		auto* BaseHot = NewObject<UMaterialExpressionLinearInterpolate>(M); BaseHot->A.Connect(0, Base); BaseHot->B.Connect(0, MulC(Base, 0.12f)); BaseHot->Alpha.Connect(0, GlowA); All.Add(BaseHot);
		auto* Emis = Add(SheenE, GlowE);
		auto* Scat = NewObject<UMaterialExpressionConstant>(M); Scat->R = 0.85f; All.Add(Scat);
		for (UMaterialExpression* E : All) { M->GetExpressionCollection().AddExpression(E); }
		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->BaseColor.Connect(0, BaseHot);
		Ed->Roughness.Connect(0, RoughV);
		Ed->Specular.Connect(0, Spec);
		Ed->EmissiveColor.Connect(0, Emis);
		Ed->SubsurfaceColor.Connect(0, Sub);
		Ed->Opacity.Connect(0, Scat);
		Ed->OpacityMask.Connect(0, Mask);
		Ed->WorldPositionOffset.Connect(0, PushW);		M->PostEditChange();
		Cached.Reset(M);
		return M;
#else
		return TheRangeBakedMaterial(TEXT("OwAnatomyTissue"));   // a game build: the asset -run=OverwatchBakeMaterials saved
#endif
	}

	struct FLook { FLinearColor Color, Sub; float Rough, Pores, Sheen, Spec; };
	FLook LookOf(EOwTissue T)
	{
		switch (T)
		{
		case EOwTissue::Bone:      return { FLinearColor(0.80f, 0.74f, 0.60f), FLinearColor(0.85f, 0.55f, 0.40f), 0.55f, 0.28f, 0.05f, 0.45f };
		case EOwTissue::Cartilage: return { FLinearColor(0.70f, 0.74f, 0.76f), FLinearColor(0.60f, 0.65f, 0.75f), 0.30f, 0.10f, 0.25f, 0.55f };
		case EOwTissue::Brain:     return { FLinearColor(0.72f, 0.52f, 0.50f), FLinearColor(0.80f, 0.30f, 0.30f), 0.32f, 0.22f, 0.35f, 0.5f };
		case EOwTissue::Cord:      return { FLinearColor(0.85f, 0.80f, 0.70f), FLinearColor(0.80f, 0.50f, 0.40f), 0.35f, 0.08f, 0.30f, 0.5f };
		case EOwTissue::Heart:     return { FLinearColor(0.42f, 0.06f, 0.05f), FLinearColor(0.70f, 0.08f, 0.05f), 0.28f, 0.18f, 0.55f, 0.6f };
		case EOwTissue::Lung:      return { FLinearColor(0.72f, 0.40f, 0.42f), FLinearColor(0.80f, 0.25f, 0.25f), 0.45f, 0.30f, 0.30f, 0.45f };
		case EOwTissue::Liver:     return { FLinearColor(0.30f, 0.07f, 0.05f), FLinearColor(0.55f, 0.08f, 0.04f), 0.25f, 0.12f, 0.60f, 0.6f };
		case EOwTissue::Spleen:    return { FLinearColor(0.28f, 0.06f, 0.10f), FLinearColor(0.50f, 0.07f, 0.12f), 0.28f, 0.12f, 0.55f, 0.6f };
		case EOwTissue::Kidney:    return { FLinearColor(0.36f, 0.10f, 0.06f), FLinearColor(0.60f, 0.12f, 0.06f), 0.28f, 0.12f, 0.55f, 0.6f };
		case EOwTissue::Pancreas:  return { FLinearColor(0.78f, 0.58f, 0.40f), FLinearColor(0.85f, 0.45f, 0.30f), 0.40f, 0.35f, 0.30f, 0.5f };
		case EOwTissue::Gut:       return { FLinearColor(0.70f, 0.40f, 0.34f), FLinearColor(0.80f, 0.30f, 0.22f), 0.30f, 0.18f, 0.50f, 0.55f };
		case EOwTissue::Bowel:     return { FLinearColor(0.76f, 0.52f, 0.42f), FLinearColor(0.85f, 0.35f, 0.25f), 0.28f, 0.15f, 0.55f, 0.55f };
		case EOwTissue::Bladder:   return { FLinearColor(0.82f, 0.66f, 0.52f), FLinearColor(0.85f, 0.45f, 0.30f), 0.30f, 0.10f, 0.45f, 0.55f };
		case EOwTissue::Muscle:    return { FLinearColor(0.48f, 0.10f, 0.08f), FLinearColor(0.70f, 0.10f, 0.06f), 0.40f, 0.25f, 0.40f, 0.5f };
		case EOwTissue::Airway:    return { FLinearColor(0.80f, 0.70f, 0.66f), FLinearColor(0.80f, 0.45f, 0.40f), 0.35f, 0.12f, 0.35f, 0.5f };
		case EOwTissue::Artery:    return { FLinearColor(0.60f, 0.04f, 0.03f), FLinearColor(0.80f, 0.05f, 0.03f), 0.22f, 0.06f, 0.65f, 0.6f };
		case EOwTissue::Vein:      return { FLinearColor(0.10f, 0.08f, 0.28f), FLinearColor(0.25f, 0.08f, 0.35f), 0.25f, 0.06f, 0.60f, 0.6f };
		}
		return { FLinearColor::Gray, FLinearColor::Gray, 0.5f, 0.1f, 0.2f, 0.5f };
	}

	bool IsGlassed(const USkeletalMeshComponent* M)
	{
		if (!M || M->GetNumMaterials() == 0) { return false; }
		const UMaterialInterface* Mat = M->GetMaterial(0);
		const UMaterialInstance* Mi = Cast<UMaterialInstance>(Mat);
		const FString N = Mi && Mi->Parent ? Mi->Parent->GetName() : (Mat ? Mat->GetName() : FString());
		return N.Contains(TEXT("Xray")) || N.Contains(TEXT("BulletCamGlass"));
	}

	bool IsBasicShape(const UStaticMeshComponent* C)
	{
		const UStaticMesh* S = C ? C->GetStaticMesh() : nullptr;
		if (!S) { return false; }
		const FString N = S->GetName();
		return N == TEXT("Sphere") || N == TEXT("Cube") || N == TEXT("Cylinder");
	}

}

UMaterialInterface* OverwatchTissueMaster() { return TissueMaster(); }

UOverwatchAnatomyComponent::UOverwatchAnatomyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

bool UOverwatchAnatomyComponent::HasFit(const USkeletalMeshComponent* Body) { return GDb.FitFor(Body) != nullptr; }

UOverwatchAnatomyComponent* UOverwatchAnatomyComponent::Find(const AActor* Owner)
{
	return Owner ? Owner->FindComponentByClass<UOverwatchAnatomyComponent>() : nullptr;
}

void UOverwatchAnatomyComponent::Preload()
{
	// stream every part mesh in the background once, so the first body that needs its anatomy does not load 139 meshes in one frame
	static bool bDone = false;
	if (bDone) { return; }
	bDone = true;
	GDb.Load();
	for (const FPartDef& D : GDb.Defs) { LoadPackageAsync(FString::Printf(TEXT("/Game/Overwatch/Anatomy/SM_OWA_%s"), *D.Name.ToString())); }
	TissueMaster();
	UE_LOG(LogTheRange, Display, TEXT("OW anatomy: streaming %d part meshes"), GDb.Defs.Num());
}

UOverwatchAnatomyComponent* UOverwatchAnatomyComponent::Ensure(AActor* Owner, USkeletalMeshComponent* InBody)
{
	if (!Owner || !InBody) { return nullptr; }
	UOverwatchAnatomyComponent* A = Find(Owner);
	if (A && A->Body.Get() == InBody && (A->bBuilt || A->bBuilding))
	{
		if (A->bBuilding) { A->StepBuild(MAX_int32); }   // a prewarm still under way: finish it now
		A->bUsed = true;
		return A->Parts.Num() > 0 ? A : nullptr;
	}
	if (!GDb.FitFor(InBody)) { return nullptr; }
	if (!A) { A = NewObject<UOverwatchAnatomyComponent>(Owner, TEXT("OwAnatomy")); A->RegisterComponent(); }
	A->bUsed = true;
	return A->Build(InBody) ? A : nullptr;
}

namespace { TWeakObjectPtr<UOverwatchAnatomyComponent> GSparePrewarm; }   // the one body built ahead of a shot that has not come

void UOverwatchAnatomyComponent::ReleasePrewarm()
{
	if (bUsed) { return; }
	for (FOwAnatomyPart& P : Parts) { if (P.Comp) { P.Comp->DestroyComponent(); } }
	Parts.Reset();
	bBuilt = false;
	bBuilding = false;
	BuildIdx = 0;
}

void UOverwatchAnatomyComponent::Prewarm(AActor* Owner, USkeletalMeshComponent* InBody)
{
	if (!Owner || !InBody || !GDb.FitFor(InBody)) { return; }
	UOverwatchAnatomyComponent* A = Find(Owner);
	if (A && A->Body.Get() == InBody && (A->bBuilt || A->bBuilding)) { return; }
	// One spare at a time: the glass moving from body to body used to leave a full HD anatomy on every one it crossed.
	if (UOverwatchAnatomyComponent* Old = GSparePrewarm.Get()) { if (Old != A) { Old->ReleasePrewarm(); } }
	if (!A) { A = NewObject<UOverwatchAnatomyComponent>(Owner, TEXT("OwAnatomy")); A->RegisterComponent(); }
	GSparePrewarm = A;
	A->BeginBuild(InBody);
	A->SetComponentTickEnabled(true);   // TickComponent builds a few parts a frame
}

void UOverwatchAnatomyComponent::BeginBuild(USkeletalMeshComponent* InBody)
{
	for (FOwAnatomyPart& P : Parts) { if (P.Comp) { P.Comp->DestroyComponent(); } }
	Parts.Reset();
	Body = InBody;
	BuildIdx = 0;
	BuildMs = 0.0;
	BuildMissing = 0;
	bBuilt = false;
	bBuilding = true;
}

bool UOverwatchAnatomyComponent::Build(USkeletalMeshComponent* InBody)
{
	BeginBuild(InBody);
	StepBuild(MAX_int32);
	return Parts.Num() > 0;
}

void UOverwatchAnatomyComponent::StepBuild(int32 Count)
{
	USkeletalMeshComponent* InBody = Body.Get();
	const FFit* Fit = GDb.FitFor(InBody);
	if (!bBuilding || !InBody || !Fit) { bBuilding = false; bBuilt = true; return; }
	UMaterialInterface* Master = TissueMaster();
	const double T0 = FPlatformTime::Seconds();
	int32 Made = 0;
	while (BuildIdx < GDb.Defs.Num() && Made < Count)
	{
		const FPartDef& D = GDb.Defs[BuildIdx++];
		const FTransform* Rel = Fit->Rel.Find(D.Name);
		if (!Rel || InBody->GetBoneIndex(D.Bone) == INDEX_NONE) { ++BuildMissing; continue; }
		const FString Path = FString::Printf(TEXT("/Game/Overwatch/Anatomy/SM_OWA_%s.SM_OWA_%s"), *D.Name.ToString(), *D.Name.ToString());
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh) { ++BuildMissing; continue; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetOwner(), *FString::Printf(TEXT("OwA_%s"), *D.Name.ToString()));
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCollisionResponseToAllChannels(ECR_Ignore);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->bReceivesDecals = false;
		C->SetCastShadow(true);
		C->SetupAttachment(InBody, D.Bone);
		C->SetRelativeTransform(*Rel);
		C->SetVisibility(bShown);
		FOwAnatomyPart P;
		P.Name = D.Name; P.Label = D.Label; P.Tissue = D.Tissue; P.Bone = D.Bone; P.Comp = C;
		if (Master)
		{
			const FLook L = LookOf(D.Tissue);
			UMaterialInstanceDynamic* Mi = UMaterialInstanceDynamic::Create(Master, C);
			Mi->SetVectorParameterValue(TEXT("Color"), L.Color);
			Mi->SetVectorParameterValue(TEXT("SubColor"), L.Sub);
			Mi->SetScalarParameterValue(TEXT("Rough"), L.Rough);
			Mi->SetScalarParameterValue(TEXT("Pores"), L.Pores);
			Mi->SetScalarParameterValue(TEXT("Sheen"), L.Sheen);
			Mi->SetScalarParameterValue(TEXT("Spec"), L.Spec);
			Mi->SetScalarParameterValue(TEXT("Glow"), 0.f);
			C->SetMaterial(0, Mi);
			P.Paint = Mi;
		}
		C->RegisterComponent();
		Parts.Add(P);
		++Made;
	}
	BuildMs += (FPlatformTime::Seconds() - T0) * 1000.0;
	if (BuildIdx >= GDb.Defs.Num())
	{
		bBuilding = false;
		bBuilt = true;
		UE_LOG(LogTheRange, Display, TEXT("OW anatomy: built %d parts on %s (%s), %d missing, %.1f ms total"), Parts.Num(), *GetNameSafe(GetOwner()),
			*GetNameSafe(InBody->GetSkeletalMeshAsset()), BuildMissing, BuildMs);
	}
}
void UOverwatchAnatomyComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	for (FOwAnatomyPart& P : Parts) { if (P.Comp) { P.Comp->DestroyComponent(); } }
	Parts.Reset();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

void UOverwatchAnatomyComponent::SetShown(bool bShow)
{
	bShown = bShow;
	for (FOwAnatomyPart& P : Parts) { if (P.Comp) { P.Comp->SetVisibility(bShow); } }
	if (!bShow) { ClearLight(); bTrack = false; TrackHits.Reset(); }
}

namespace
{
	/** A part mesh's LOD0 triangles, kept on the CPU (the meshes are imported with CPU access) for the path query. */
	struct FTriCache { TArray<FVector3f> V; TArray<uint32> I; };
	const FTriCache* TrisOf(UStaticMesh* Mesh)
	{
		static TMap<TWeakObjectPtr<UStaticMesh>, FTriCache> Cache;
		if (FTriCache* C = Cache.Find(Mesh)) { return C; }
		const FStaticMeshRenderData* RD = Mesh ? Mesh->GetRenderData() : nullptr;
		if (!RD || RD->LODResources.Num() == 0) { return nullptr; }
		const FStaticMeshLODResources& L = RD->LODResources[0];
		FTriCache& C = Cache.Add(Mesh);
		const int32 NV = L.VertexBuffers.PositionVertexBuffer.GetNumVertices();
		C.V.SetNum(NV);
		for (int32 V = 0; V < NV; ++V) { C.V[V] = L.VertexBuffers.PositionVertexBuffer.VertexPosition(V); }
		L.IndexBuffer.GetCopy(C.I);
		return &C;
	}

	/** Every crossing of a local-space segment with the mesh's surface, as fractions along it (two-sided). */
	void Crossings(const FTriCache& C, const FVector3f& A, const FVector3f& B, TArray<float>& Ts)
	{
		const FVector3f D = B - A;
		for (int32 K = 0; K + 2 < C.I.Num(); K += 3)
		{
			const FVector3f& P0 = C.V[C.I[K]]; const FVector3f& P1 = C.V[C.I[K + 1]]; const FVector3f& P2 = C.V[C.I[K + 2]];
			const FVector3f E1 = P1 - P0, E2 = P2 - P0;
			const FVector3f Pv = FVector3f::CrossProduct(D, E2);
			const float Det = FVector3f::DotProduct(E1, Pv);
			if (FMath::Abs(Det) < 1e-9f) { continue; }
			const float Inv = 1.f / Det;
			const FVector3f Tv = A - P0;
			const float U = FVector3f::DotProduct(Tv, Pv) * Inv;
			if (U < 0.f || U > 1.f) { continue; }
			const FVector3f Qv = FVector3f::CrossProduct(Tv, E1);
			const float W = FVector3f::DotProduct(D, Qv) * Inv;
			if (W < 0.f || U + W > 1.f) { continue; }
			const float T = FVector3f::DotProduct(E2, Qv) * Inv;
			if (T >= 0.f && T <= 1.f) { Ts.Add(T); }
		}
	}
}

int32 UOverwatchAnatomyComponent::Trace(const FVector& Start, const FVector& InDir, float LenCm, TArray<FOwStructureHit>& Out) const
{
	Out.Reset();
	const FVector Dir = InDir.GetSafeNormal();
	const FVector End = Start + Dir * LenCm;
	for (int32 I = 0; I < Parts.Num(); ++I)
	{
		UStaticMeshComponent* C = Parts[I].Comp;
		if (!C || !C->GetStaticMesh()) { continue; }
		C->UpdateComponentToWorld();
		const FBox B = C->CalcBounds(C->GetComponentTransform()).GetBox().ExpandBy(2.f);
		FVector HitP, HitN; float HitT;
		if (!FMath::LineExtentBoxIntersection(B, Start, End, FVector::ZeroVector, HitP, HitN, HitT) && !B.IsInside(Start)) { continue; }
		const FTriCache* Tris = TrisOf(C->GetStaticMesh());
		if (!Tris) { continue; }
		const FTransform& X = C->GetComponentTransform();
		TArray<float> Ts;
		Crossings(*Tris, FVector3f(X.InverseTransformPosition(Start)), FVector3f(X.InverseTransformPosition(End)), Ts);
		if (Ts.Num() == 0) { continue; }
		Ts.Sort();
		FOwStructureHit Hit;
		Hit.Part = I;
		Hit.Label = Parts[I].Label;
		Hit.Tissue = Parts[I].Tissue;
		Hit.InCm = Ts[0] * LenCm;
		Hit.bThrough = Ts.Num() >= 2;
		Hit.OutCm = Hit.bThrough ? Ts.Last() * LenCm : LenCm;
		Hit.In = Start + Dir * Hit.InCm;
		Hit.Out = Start + Dir * Hit.OutCm;
		Out.Add(Hit);
	}
	Out.Sort([](const FOwStructureHit& A, const FOwStructureHit& B) { return A.InCm < B.InCm; });
	return Out.Num();
}
void UOverwatchAnatomyComponent::Light(int32 Part, float Strength)
{
	if (!Parts.IsValidIndex(Part)) { return; }
	Parts[Part].Glow = FMath::Max(Parts[Part].Glow, Strength);
	SetComponentTickEnabled(true);
}

void UOverwatchAnatomyComponent::ClearLight()
{
	for (FOwAnatomyPart& P : Parts)
	{
		P.Glow = 0.f;
		if (P.Paint) { P.Paint->SetScalarParameterValue(TEXT("Glow"), 0.f); }
	}
	SetComponentTickEnabled(false);
}

void UOverwatchAnatomyComponent::SetWound(const FVector& Entry, const FVector& Exit, float CutRcm, const TMap<int32, float>& TearRcm, float StretchRcm)
{
	for (int32 I = 0; I < Parts.Num(); ++I)
	{
		FOwAnatomyPart& P = Parts[I];
		if (!P.Comp || !P.Paint) { continue; }
		const FTransform& X = P.Comp->GetComponentTransform();
		const FVector A = X.InverseTransformPosition(Entry), B = X.InverseTransformPosition(Exit);
		const float S = FMath::Max(X.GetScale3D().GetAbsMax(), 0.01f);   // the material measures in the mesh's own units
		const float* Tear = TearRcm.Find(I);
		P.Paint->SetVectorParameterValue(TEXT("WoundA"), FLinearColor(A.X, A.Y, A.Z));
		P.Paint->SetVectorParameterValue(TEXT("WoundB"), FLinearColor(B.X, B.Y, B.Z));
		P.Paint->SetScalarParameterValue(TEXT("CutR"), CutRcm / S);
		P.Paint->SetScalarParameterValue(TEXT("TearR"), (Tear ? FMath::Max(*Tear, CutRcm) : CutRcm * 1.8f) / S);
		P.Paint->SetScalarParameterValue(TEXT("StretchR"), FMath::Max(StretchRcm, 0.5f) / S);
		P.Paint->SetScalarParameterValue(TEXT("Stretch"), 0.f);
	}
}

void UOverwatchAnatomyComponent::SetStretch(float Cm)
{
	for (FOwAnatomyPart& P : Parts) { if (P.Paint && P.Comp) { P.Paint->SetScalarParameterValue(TEXT("Stretch"), Cm / FMath::Max(P.Comp->GetComponentScale().GetAbsMax(), 0.01f)); } }
}

void UOverwatchAnatomyComponent::ClearWound()
{
	for (FOwAnatomyPart& P : Parts)
	{
		if (!P.Paint) { continue; }
		P.Paint->SetVectorParameterValue(TEXT("WoundA"), FLinearColor(1e6f, 1e6f, 1e6f));
		P.Paint->SetVectorParameterValue(TEXT("WoundB"), FLinearColor(1e6f, 1e6f, 1e6f + 1.f));
		P.Paint->SetScalarParameterValue(TEXT("CutR"), 0.f);
		P.Paint->SetScalarParameterValue(TEXT("TearR"), 0.f);
		P.Paint->SetScalarParameterValue(TEXT("Stretch"), 0.f);
	}
}

void UOverwatchAnatomyComponent::SetTrack(const FVector& Start, const FVector& Dir, float LenCm)
{
	TrackStart = Start;
	TrackDir = Dir.GetSafeNormal();
	Trace(Start, TrackDir, LenCm, TrackHits);
	bTrack = true;
	if (CvHdAnatomyLog.GetValueOnGameThread() != 0)
	{
		FString S;
		for (const FOwStructureHit& H : TrackHits) { S += FString::Printf(TEXT("%s%s %.1f-%.1f"), S.IsEmpty() ? TEXT("") : TEXT(", "), *H.Label, H.InCm, H.OutCm); }
		UE_LOG(LogTheRange, Display, TEXT("OW anatomy: track on %s crosses %d: %s"), *GetNameSafe(GetOwner()), TrackHits.Num(), *S);
	}
}

void UOverwatchAnatomyComponent::FeedRound(const FVector& RoundPos)
{
	if (!bTrack) { return; }
	const float D = FVector::DotProduct(RoundPos - TrackStart, TrackDir);
	for (FOwStructureHit& H : TrackHits)
	{
		if (H.Part != INDEX_NONE && D >= H.InCm) { Light(H.Part, 1.f); H.Part = INDEX_NONE; }
	}
}

void UOverwatchAnatomyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const float Dt = FMath::Min(float(FApp::GetDeltaTime()), 0.1f);   // real time: the cams crawl the world
	if (bBuilding) { StepBuild(10); }
	bool bAny = bBuilding;
	for (FOwAnatomyPart& P : Parts)
	{
		if (P.Glow <= 0.f) { continue; }
		bAny = true;
		// struck: a bright beat that settles to a held glow, so the track stays readable through the fall
		P.Glow = FMath::Max(P.Glow - Dt * 1.2f, 0.6f);
		if (P.Paint) { P.Paint->SetScalarParameterValue(TEXT("Glow"), P.Glow * CvHdStruckGlow.GetValueOnGameThread()); }
	}
	if (!bAny) { SetComponentTickEnabled(false); }
}

FString UOverwatchAnatomyComponent::TissueName(EOwTissue T)
{
	switch (T)
	{
	case EOwTissue::Bone: return TEXT("bone");
	case EOwTissue::Cartilage: return TEXT("cartilage");
	case EOwTissue::Brain: return TEXT("brain");
	case EOwTissue::Cord: return TEXT("cord");
	case EOwTissue::Heart: return TEXT("heart");
	case EOwTissue::Lung: return TEXT("lung");
	case EOwTissue::Liver: return TEXT("liver");
	case EOwTissue::Spleen: return TEXT("spleen");
	case EOwTissue::Kidney: return TEXT("kidney");
	case EOwTissue::Pancreas: return TEXT("pancreas");
	case EOwTissue::Gut: return TEXT("gut");
	case EOwTissue::Bowel: return TEXT("bowel");
	case EOwTissue::Bladder: return TEXT("bladder");
	case EOwTissue::Muscle: return TEXT("muscle");
	case EOwTissue::Airway: return TEXT("airway");
	case EOwTissue::Artery: return TEXT("artery");
	case EOwTissue::Vein: return TEXT("vein");
	}
	return TEXT("tissue");
}

void OverwatchAnatomyTickCam(UWorld* World)
{
	if (!World) { return; }
	static bool bWarm = false;
	if (!bWarm) { bWarm = true; TissueMaster(); }   // build (and start compiling) the tissue shader long before the first cam needs it
	const bool bRoll = ARollKillCam::IsRunning(World);
	const bool bBullet = AOverwatchBulletCam::IsRunning(World);
	// the bullet-cam drives the anatomy itself through the component API (Ensure, SetShown, SetTrack, FeedRound); this covers ROLL's kill-cam
	const bool bOn = CvHdAnatomy.GetValueOnGameThread() != 0 && bRoll && !bBullet;
	TSet<UOverwatchAnatomyComponent*> Keep;
	if (bOn)
	{
		// the round as ROLL's kill-cam draws it (Bullet<n>); its up axis is the path
		FVector RoundPos = FVector::ZeroVector, RoundDir = FVector::ZeroVector;
		bool bRound = false;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (!It->IsA<ARollKillCam>()) { continue; }
			TInlineComponentArray<UStaticMeshComponent*> Comps(*It);
			for (UStaticMeshComponent* C : Comps)
			{
				if (!C || !C->IsVisible() || !C->GetStaticMesh()) { continue; }
				const bool bSlug = C->GetName().StartsWith(TEXT("Bullet"));
				if (bSlug && !bRound) { RoundPos = C->GetComponentLocation(); RoundDir = C->GetUpVector(); bRound = true; }
			}
		}
		for (TActorIterator<ARollOpp> It(World); It; ++It)
		{
			USkeletalMeshComponent* M = It->GetMesh();
			if (!IsGlassed(M)) { continue; }
			UOverwatchAnatomyComponent* A = UOverwatchAnatomyComponent::Ensure(*It, M);
			if (!A) { continue; }
			Keep.Add(A);
			if (!A->IsShown())
			{
				A->SetShown(true);
				GShown.AddUnique(A);
				if (CvHdAnatomyLog.GetValueOnGameThread() != 0) { UE_LOG(LogTheRange, Display, TEXT("OW anatomy: shown on %s (ROLL kill-cam)"), *It->GetName()); }
			}
			// ROLL's primitive pieces (on the body's bones) go
			for (TActorIterator<AActor> Ct(World); Ct; ++Ct)
			{
				if (!Ct->IsA<ARollKillCam>()) { continue; }
				TInlineComponentArray<UStaticMeshComponent*> Comps(*Ct);
				for (UStaticMeshComponent* C : Comps)
				{
					if (!C || !C->IsVisible() || !IsBasicShape(C)) { continue; }
					if (C->GetAttachParent() != M) { continue; }
					C->SetVisibility(false);
				}
			}
			if (bRound)
			{
				if (!A->HasTrack())
				{
					// the path through this body: from where the round's line passes the body's middle, 90 cm either side
					const FVector Mid = M->Bounds.Origin;
					const FVector D = RoundDir.GetSafeNormal();
					const FVector Near = RoundPos + D * FVector::DotProduct(Mid - RoundPos, D);
					A->SetTrack(Near - D * 90.f, D, 180.f);
				}
				A->FeedRound(RoundPos);
			}
		}
	}
	for (int32 I = GShown.Num() - 1; I >= 0; --I)
	{
		UOverwatchAnatomyComponent* A = GShown[I].Get();
		if (!A) { GShown.RemoveAt(I); continue; }
		if (Keep.Contains(A)) { continue; }
		A->SetShown(false);
		GShown.RemoveAt(I);
	}
}

// the editor bake (TheRangeBake.cpp) reaches the builder here
UMaterialInterface* TheRangeBake_OwAnatomyTissue() { return TissueMaster(); }
