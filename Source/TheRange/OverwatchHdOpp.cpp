#include "OverwatchHdOpp.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "OverwatchAnatomy.h"
#include "GameFramework/PlayerController.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "OverwatchBulletCam.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "RollCam.h"
#include "RollGore.h"
#include "RollOpp.h"
#include "RollWardrobe.h"
#include "TheRange.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAbs.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionArctangent2.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionNoise.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionSquareRoot.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

namespace
{
	TAutoConsoleVariable<int32> CvHdOpps(TEXT("ow.HdOpps"), 1, TEXT("1 = OVERWATCH's bodies are the MetaHuman GUY (face, grooms, outfits, wound skin at true size) instead of ROLL's dressed mannequin."));
	TAutoConsoleVariable<int32> CvHdGrooms(TEXT("ow.HdGrooms"), 1, TEXT("HD opps: 1 = GUY's grooms (cards far off, strands while a cam is on the body)."));
	TAutoConsoleVariable<int32> CvHdPose(TEXT("ow.HdPose"), 1, TEXT("HD opps: 1 = arms-down breathing stance; 0 = the MetaHuman reference A-pose."));
	TAutoConsoleVariable<float> CvHdView(TEXT("ow.HdView"), 0.f, TEXT("Test: > 0 = from the hide, look at the HD opp nearest this range (m) through a fixed lens (ow.HdViewFov), for scope checks."));
	TAutoConsoleVariable<float> CvHdViewFov(TEXT("ow.HdViewFov"), 3.6f, TEXT("Test: the ow.HdView lens, horizontal degrees (3.6 = a 25x scope on a 90-degree view)."));
	TAutoConsoleVariable<int32> CvHdPrewarm(TEXT("ow.HdPrewarm"), 1, TEXT("HD opps: 1 = build a body's anatomy in the background while a scope or spotting glass is on him, so the shot does not hitch."));
	TAutoConsoleVariable<int32> CvMarkCam(TEXT("ow.MarkCam"), 0, TEXT("Test: with no cam running, 1 = look at the newest entry mark on an HD opp from 70 cm, 2 = the newest exit mark."));
	TAutoConsoleVariable<int32> CvHdShell(TEXT("ow.HdShell"), 1, TEXT("HD opps: 1 = under x-ray GUY's glass is a full MetaHuman body leader-posed on him (his own body mesh has no torso under the outfit)."));
	TAutoConsoleVariable<int32> CvHdMarks(TEXT("ow.HdMarks"), 1, TEXT("HD opps: 1 = entry/exit wound decals on the skin."));

	const TCHAR* const GuyBody = TEXT("/Game/MetaHumans/GUY/Body/SKM_GUY_BodyMesh.SKM_GUY_BodyMesh");
	const TCHAR* const GuyFace = TEXT("/Game/MetaHumans/GUY/Face/SKM_GUY_FaceMesh.SKM_GUY_FaceMesh");
	const TCHAR* const ShellBody = TEXT("/Game/Fab/MetaHuman/Casual_M_Outfit/Common/SourceBodies/SK_Metahuman_Tall_Normal_Male.SK_Metahuman_Tall_Normal_Male");
	const TCHAR* const GuyPhys = TEXT("/Game/MetaHumans/GUY/Body/PHYS_GUY.PHYS_GUY");
	const TCHAR* const GuyGroomDir = TEXT("/Game/MetaHumans/GUY/Grooms");
	const TCHAR* const GuyGroomNames[] = { TEXT("Hair_M_TwistedBraids"), TEXT("Beard_S_PencilThin"), TEXT("Mustache_S_Curly"), TEXT("Eyebrows_M_Wide"), TEXT("Eyelashes_S_Sparse") };

	/** Entry/exit mark: deferred decal, a dark core in a ring, the edge ragged by noise and pulled into a star by "Stellate". */
	UMaterialInterface* MarkMaster()
	{
#if WITH_EDITOR
		static TStrongObjectPtr<UMaterial> Cached;
		if (Cached.IsValid()) { return Cached.Get(); }
		UMaterial* M = NewObject<UMaterial>(GetTransientPackage(), TEXT("OwWoundMark"), RF_Transient);
		M->MaterialDomain = MD_DeferredDecal;
		M->BlendMode = BLEND_Translucent;
		TArray<UMaterialExpression*> All;
		auto Sca = [M, &All](const TCHAR* N, float V) { auto* E = NewObject<UMaterialExpressionScalarParameter>(M); E->ParameterName = N; E->DefaultValue = V; All.Add(E); return E; };
		auto Vec = [M, &All](const TCHAR* N, const FLinearColor& C) { auto* E = NewObject<UMaterialExpressionVectorParameter>(M); E->ParameterName = N; E->DefaultValue = C; All.Add(E); return E; };
		auto Bin = [&All](auto* E, UMaterialExpression* A, UMaterialExpression* B) { E->A.Connect(0, A); E->B.Connect(0, B); All.Add(E); return E; };
		auto Sat = [M, &All](UMaterialExpression* A) { auto* E = NewObject<UMaterialExpressionSaturate>(M); E->Input.Connect(0, A); All.Add(E); return E; };
		auto MulC = [M, &All](UMaterialExpression* A, float B) { auto* E = NewObject<UMaterialExpressionMultiply>(M); E->A.Connect(0, A); E->ConstB = B; All.Add(E); return E; };

		auto* Core = Sca(TEXT("CoreR"), 0.35f);
		auto* Ring = Sca(TEXT("RingR"), 0.65f);
		auto* Star = Sca(TEXT("Stellate"), 0.f);
		auto* Seed = Sca(TEXT("Seed"), 1.f);
		auto* CoreCol = Vec(TEXT("CoreColor"), FLinearColor(0.035f, 0.004f, 0.003f));
		auto* RingCol = Vec(TEXT("RingColor"), FLinearColor(0.15f, 0.04f, 0.03f));
		auto* Uv = NewObject<UMaterialExpressionTextureCoordinate>(M); All.Add(Uv);
		auto* Uvc = NewObject<UMaterialExpressionSubtract>(M); Uvc->A.Connect(0, Uv); Uvc->ConstB = 0.5f; All.Add(Uvc);
		auto* Dot = Bin(NewObject<UMaterialExpressionDotProduct>(M), Uvc, Uvc);
		auto* Len = NewObject<UMaterialExpressionSquareRoot>(M); Len->Input.Connect(0, Dot); All.Add(Len);
		auto* R = MulC(Len, 2.f);                                                         // 0 centre, 1 at the card's edge
		auto* Mx = NewObject<UMaterialExpressionComponentMask>(M); Mx->Input.Connect(0, Uvc); Mx->R = 1; Mx->G = 0; Mx->B = 0; Mx->A = 0; All.Add(Mx);
		auto* My = NewObject<UMaterialExpressionComponentMask>(M); My->Input.Connect(0, Uvc); My->R = 0; My->G = 1; My->B = 0; My->A = 0; All.Add(My);
		auto* Ang = NewObject<UMaterialExpressionArctangent2>(M); Ang->Y.Connect(0, My); Ang->X.Connect(0, Mx); All.Add(Ang);
		auto* P3 = NewObject<UMaterialExpressionAppendVector>(M); P3->A.Connect(0, MulC(Uvc, 7.f)); P3->B.Connect(0, Seed); All.Add(P3);
		auto* Nz = NewObject<UMaterialExpressionNoise>(M); Nz->Position.Connect(0, P3); Nz->Scale = 1.f; Nz->Levels = 3; Nz->OutputMin = -1.f; Nz->OutputMax = 1.f; All.Add(Nz);
		auto* Arm = NewObject<UMaterialExpressionAdd>(M); Arm->A.Connect(0, MulC(Ang, 5.f)); Arm->B.Connect(0, MulC(Nz, 1.4f)); All.Add(Arm);
		auto* Sn = NewObject<UMaterialExpressionSine>(M); Sn->Input.Connect(0, Arm); Sn->Period = 6.2831853f; All.Add(Sn);
		auto* Ab = NewObject<UMaterialExpressionAbs>(M); Ab->Input.Connect(0, Sn); All.Add(Ab);
		auto* StarR = Bin(NewObject<UMaterialExpressionMultiply>(M), Ab, Star);           // the tears out from the core
		auto* Rag = MulC(Nz, 0.05f);
		auto* CoreEdge = Bin(NewObject<UMaterialExpressionAdd>(M), Bin(NewObject<UMaterialExpressionAdd>(M), Core, StarR), Rag);
		auto* RingEdge = Bin(NewObject<UMaterialExpressionAdd>(M), Bin(NewObject<UMaterialExpressionAdd>(M), Ring, MulC(StarR, 0.6f)), Rag);
		auto* InCore = Sat(MulC(Bin(NewObject<UMaterialExpressionSubtract>(M), CoreEdge, R), 30.f));
		auto* InRing = Sat(MulC(Bin(NewObject<UMaterialExpressionSubtract>(M), RingEdge, R), 14.f));
		auto* Col = NewObject<UMaterialExpressionLinearInterpolate>(M); Col->A.Connect(0, RingCol); Col->B.Connect(0, CoreCol); Col->Alpha.Connect(0, InCore); All.Add(Col);
		auto* Rough = NewObject<UMaterialExpressionLinearInterpolate>(M); Rough->ConstA = 0.55f; Rough->ConstB = 0.12f; Rough->Alpha.Connect(0, InCore); All.Add(Rough);
		for (UMaterialExpression* E : All) { M->GetExpressionCollection().AddExpression(E); }
		UMaterialEditorOnlyData* Ed = M->GetEditorOnlyData();
		Ed->BaseColor.Connect(0, Col);
		Ed->Roughness.Connect(0, Rough);
		Ed->Opacity.Connect(0, InRing);
		M->PostEditChange();
		Cached.Reset(M);
		return M;
#else
		return TheRangeBakedMaterial(TEXT("OwWoundMark"));   // a game build: the asset -run=OverwatchBakeMaterials saved
#endif
	}
}

// ------------------------------------------------------------------------------------------------------------------- stance

void FOwHdPoseProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	Time += DeltaSeconds * Rate;
	if (bInit) { return; }
	bInit = true;
	const USkeletalMeshComponent* C = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	const USkeletalMesh* SM = C ? C->GetSkeletalMeshAsset() : nullptr;
	if (!SM) { return; }
	const FReferenceSkeleton& Ref = SM->GetRefSkeleton();
	const TArray<FTransform>& Local = Ref.GetRefBonePose();
	TArray<FTransform> Comp;
	Comp.SetNum(Local.Num());
	for (int32 I = 0; I < Local.Num(); ++I) { const int32 P = Ref.GetParentIndex(I); Comp[I] = P == INDEX_NONE ? Local[I] : Local[I] * Comp[P]; }
	const uint32 H = GetTypeHash(C->GetOwner() ? C->GetOwner()->GetName() : FString());
	Rate = 0.85f + float(H % 100) * 0.003f;
	Phase = float((H / 100) % 628) * 0.01f;
	auto Add = [&](int32 Idx, const FQuat& LocalRot, const FVector& Axis, float Amp) { MeshIdx.Add(Idx); Rest.Add(LocalRot); BreathAxis.Add(Axis); BreathAmp.Add(Amp); };
	for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
	{
		const int32 Up = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("upperarm_%s"), Side)));
		const int32 Lo = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("lowerarm_%s"), Side)));
		const int32 Ha = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("hand_%s"), Side)));
		if (Up == INDEX_NONE || Lo == INDEX_NONE || Ha == INDEX_NONE) { continue; }
		const float Sx = FCString::Strcmp(Side, TEXT("l")) == 0 ? 1.f : -1.f;   // the body's left is +X in the mesh
		// upper arm: hang it down and a little out and forward
		const FVector D0 = (Comp[Lo].GetLocation() - Comp[Up].GetLocation()).GetSafeNormal();
		const FVector D1 = FVector(Sx * 0.16f, 0.07f, -1.f).GetSafeNormal();
		const FQuat UpComp = FQuat::FindBetweenNormals(D0, D1) * Comp[Up].GetRotation();
		const FQuat ParentComp = Comp[Ref.GetParentIndex(Up)].GetRotation();
		Add(Up, ParentComp.Inverse() * UpComp, FVector::ZeroVector, 0.f);
		// forearm: carried by the new upper arm, then the elbow bent ~14 degrees forward
		const FQuat LoComp0 = UpComp * Local[Lo].GetRotation();
		const FVector Fd = LoComp0.RotateVector(Local[Ha].GetLocation().GetSafeNormal());   // forearm line after the upper arm moved
		const FVector Hinge = FVector::CrossProduct(Fd, FVector(0.f, 1.f, 0.f)).GetSafeNormal();
		const FQuat Flex = Hinge.IsNearlyZero() ? FQuat::Identity : FQuat(Hinge, -FMath::DegreesToRadians(14.f));
		Add(Lo, UpComp.Inverse() * (Flex * LoComp0), FVector::ZeroVector, 0.f);
	}
	// breathing: the upper spine bends about the body's left-right axis, a fraction of a degree
	for (const TCHAR* B : { TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") })
	{
		const int32 I = Ref.FindBoneIndex(FName(B));
		if (I == INDEX_NONE) { continue; }
		Add(I, Local[I].GetRotation(), Comp[I].GetRotation().Inverse().RotateVector(FVector(1.f, 0.f, 0.f)), FMath::DegreesToRadians(0.5f));
	}
}

bool FOwHdPoseProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();
	if (CvHdPose.GetValueOnAnyThread() == 0) { return true; }
	const FBoneContainer& BC = Output.Pose.GetBoneContainer();
	const float Breath = FMath::Sin(Time * 2.f * PI / 4.2f + Phase);   // ~14 breaths a minute
	for (int32 I = 0; I < MeshIdx.Num(); ++I)
	{
		const FCompactPoseBoneIndex Ci = BC.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIdx[I]));
		if (!Ci.IsValid()) { continue; }
		FQuat Q = Rest[I];
		if (BreathAmp[I] > 0.f) { Q = Q * FQuat(BreathAxis[I], BreathAmp[I] * Breath); }
		Output.Pose[Ci].SetRotation(Q);
	}
	return true;
}

// ------------------------------------------------------------------------------------------------------------------- the opp

UOverwatchHdOppComponent::UOverwatchHdOppComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	PrimaryComponentTick.TickInterval = 0.f;
}

bool UOverwatchHdOppComponent::Enabled() { return CvHdOpps.GetValueOnGameThread() != 0; }

bool UOverwatchHdOppComponent::IsHd(const AActor* Actor) { return Actor && Actor->ActorHasTag(TEXT("OwHd")); }

bool UOverwatchHdOppComponent::Upgrade(ARollOpp* Opp, int32 Seed, int32 Slot)
{
	USkeletalMeshComponent* M = Opp ? Opp->GetMesh() : nullptr;
	USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, GuyBody, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!M || !Body)
	{
		TheRangeMissingOnce(TEXT("the GUY MetaHuman body (hd opp)"), TEXT("the mannequin"));
		return false;
	}
	// ROLL's box wear goes (destroyed, not hidden: ROLL's x-ray restores its Wear list), the way ROLL's range does it
	{
		TInlineComponentArray<UStaticMeshComponent*> Statics(Opp);
		for (UStaticMeshComponent* C : Statics) { if (C && C->GetAttachParent() == M) { C->DestroyComponent(); } }
	}
	M->SetSkeletalMesh(Body);
	M->SetVisibility(true, false);
	M->SetHiddenInGame(false);
	M->EmptyOverrideMaterials();
	if (UPhysicsAsset* Phys = LoadObject<UPhysicsAsset>(nullptr, GuyPhys, nullptr, LOAD_NoWarn | LOAD_Quiet)) { M->SetPhysicsAsset(Phys, true); }
	M->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	M->SetAnimInstanceClass(UOwHdPoseAnimInstance::StaticClass());
	if (UClass* PP = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/MetaHumans/Common/Body/ABP_Body_PostProcess.ABP_Body_PostProcess_C"))) { M->SetOverridePostProcessAnimBP(PP); }
	M->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	M->bEnableUpdateRateOptimizations = true;   // a body 450 m+ out updates its pose less often (measured: HD bodies cost the game thread ~1.3 ms)
	// kinematic bodies that take the hits and an 80 kg man, as ROLL sets its own
	M->SetCollisionProfileName(TEXT("Ragdoll"));
	M->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	M->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	M->SetGenerateOverlapEvents(false);
	M->SetAllBodiesSimulatePhysics(false);
	M->SetAllBodiesPhysicsBlendWeight(0.f);
	const float Mass = M->GetMass();
	const FVector S = M->GetRelativeScale3D();
	if (Mass > 1.f) { M->SetAllMassScale(80.f * S.X * S.Y * S.Z / Mass); }
	for (FBodyInstance* B : M->Bodies)
	{
		if (!B) { continue; }
		B->LinearDamping = 0.7f;
		B->AngularDamping = 4.f;
		B->UpdateDampingProperties();
		B->PositionSolverIterationCount = 12;
		B->VelocitySolverIterationCount = 4;
	}
	UOverwatchHdOppComponent* Hd = NewObject<UOverwatchHdOppComponent>(Opp, TEXT("OwHdOpp"));
	Hd->RegisterComponent();
	UOverwatchAnatomyComponent::Preload();
	if (USkeletalMesh* ShellMesh = CvHdShell.GetValueOnGameThread() ? LoadObject<USkeletalMesh>(nullptr, ShellBody, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr)
	{
		USkeletalMeshComponent* Sh = NewObject<USkeletalMeshComponent>(Opp, TEXT("OwHdShell"));
		Sh->SetSkeletalMesh(ShellMesh);
		Sh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Sh->SetGenerateOverlapEvents(false);
		Sh->SetCastShadow(false);
		Sh->SetupAttachment(M);
		Sh->RegisterComponent();
		Sh->SetLeaderPoseComponent(M);
		Sh->SetVisibility(false);
		Hd->Shell = Sh;
	}

	// face on the body's head, following its pose by bone name; grooms on the face
	USkeletalMeshComponent* Face = nullptr;
	if (USkeletalMesh* FaceMesh = LoadObject<USkeletalMesh>(nullptr, GuyFace, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Face = NewObject<USkeletalMeshComponent>(Opp, TEXT("OwHdFace"));
		Face->SetSkeletalMesh(FaceMesh);
		if (UPhysicsAsset* Fp = LoadObject<UPhysicsAsset>(nullptr, TEXT("/Game/MetaHumans/Common/Face/PHYS_Face.PHYS_Face"), nullptr, LOAD_NoWarn | LOAD_Quiet)) { Face->SetPhysicsAsset(Fp, true); }
		Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Face->SetGenerateOverlapEvents(false);
		Face->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		if (UClass* PP = LoadClass<UAnimInstance>(nullptr, TEXT("/Game/MetaHumans/Common/Face/ABP_Face_PostProcess.ABP_Face_PostProcess_C"))) { Face->SetOverridePostProcessAnimBP(PP); }
		const bool bBodySpace = FaceMesh->GetBounds().Origin.Z > 80.0;
		Face->SetupAttachment(M, bBodySpace ? NAME_None : FName(TEXT("head")));
		Face->SetRelativeTransform(FTransform::Identity);
		Face->RegisterComponent();
		Face->SetLeaderPoseComponent(M);
		if (CvHdGrooms.GetValueOnGameThread() != 0)
		{
			for (const TCHAR* G : GuyGroomNames)
			{
				UObject* Loaded = LoadObject<UObject>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), GuyGroomDir, G, G), nullptr, LOAD_NoWarn | LOAD_Quiet);
				UGroomAsset* GA = Cast<UGroomAsset>(Loaded);
				const FString BindingPkg = FString::Printf(TEXT("%s/%s_Binding"), GuyGroomDir, G);
				UGroomBindingAsset* GB = FPackageName::DoesPackageExist(BindingPkg) ? LoadObject<UGroomBindingAsset>(nullptr, *(BindingPkg + TEXT(".") + FPackageName::GetShortName(BindingPkg))) : nullptr;
				if (!GA) { GB = Cast<UGroomBindingAsset>(Loaded); GA = GB ? GB->GetGroom() : nullptr; }
				if (!GA) { continue; }
				UGroomComponent* GC = NewObject<UGroomComponent>(Opp, *FString::Printf(TEXT("OwHdGroom_%s"), G));
				GC->SetGroomAsset(GA, GB);
				GC->SetupAttachment(Face);
				GC->RegisterComponent();
				GC->SimulationSettings.bOverrideSettings = true;
				GC->SetEnableSimulation(false);
				// a body 450 m+ out is a few pixels and hair is sub-pixel there (a 25x lens at 1000 m resolves ~2.5 cm a pixel): off,
				// strands come on while a cam is on him (measured: cards on 13 bodies were part of a 1.9 ms GPU cost)
				GC->SetVisibility(false);
				Hd->Grooms.Add(GC);
			}
		}
	}
	// ROLL's wound skin on the MetaHuman (true size: SizeScale 1) and on the face
	const bool bWound = RollGore::SkinMetaHuman(Opp);
	if (bWound && Face) { RollGore::SkinFace(Opp, Face); }
	// Epic's free MetaHuman outfits from ROLL's wardrobe list, leader-posed on the body
	const int32 Garments = RollWardrobe::Dress(Opp, M, Seed, Slot, 0);
	Opp->Tags.AddUnique(TEXT("OwHd"));
	UE_LOG(LogTheRange, Display, TEXT("OW hd opp: %s is GUY (face %s, grooms %d, garments %d, wound skin %s, pose %s)"), *Opp->GetName(),
		Face ? TEXT("ok") : TEXT("missing"), Hd->Grooms.Num(), Garments, bWound ? TEXT("true size") : TEXT("off"), CvHdPose.GetValueOnGameThread() ? TEXT("arms down") : TEXT("A"));
	return true;
}

void UOverwatchHdOppComponent::MarkWound(ARollOpp* Opp, const FHitResult& Hit, const FVector& InDir, bool bExited, float WoundCm, bool bYawed, float CaliberMm)
{
	if (!Opp || !IsHd(Opp) || CvHdMarks.GetValueOnGameThread() == 0) { return; }
	UOverwatchHdOppComponent* Hd = Opp->FindComponentByClass<UOverwatchHdOppComponent>();
	USkeletalMeshComponent* M = Opp->GetMesh();
	if (!Hd || !M) { return; }
	const FVector Dir = InDir.GetSafeNormal();
	// entry: a hole about the bullet's diameter (skin closes in a little, the abrasion collar widens it) [VERIFY against forensic references]
	const float CoreR = CaliberMm * 0.05f;   // cm: 0.43 cm for 8.6 mm
	const FVector InN = Hit.ImpactNormal.IsNearlyZero() ? -Dir : FVector(Hit.ImpactNormal);
	Hd->AddMark(M, Hit.ImpactPoint, InN, false, CoreR, 0.f);
	if (!bExited) { return; }
	// exit: where the path leaves the body's hull, found by tracing it back from beyond the wound
	FHitResult Out;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(OwHdExit), false);
	const FVector Far = Hit.ImpactPoint + Dir * FMath::Max(WoundCm + 40.f, 80.f);
	if (M->LineTraceComponent(Out, Far, Hit.ImpactPoint + Dir * 2.f, Q))
	{
		// a stable round leaves a slit about its own size; a yawing one tears a larger, star-shaped hole [VERIFY]
		Hd->AddMark(M, Out.ImpactPoint, Out.ImpactNormal.IsNearlyZero() ? Dir : FVector(Out.ImpactNormal), true, bYawed ? CoreR * 3.2f : CoreR * 1.6f, bYawed ? 0.32f : 0.08f);
	}
}

void UOverwatchHdOppComponent::AddMark(USkeletalMeshComponent* Body, const FVector& At, const FVector& Normal, bool bExit, float RadiusCm, float Stellate)
{
	UMaterialInterface* Master = MarkMaster();
	ARollOpp* Opp = Cast<ARollOpp>(GetOwner());
	if (!Master || !Opp) { return; }
	const FName Bone = Body->FindClosestBone(At);
	UDecalComponent* D = NewObject<UDecalComponent>(Opp);
	UMaterialInstanceDynamic* Mi = UMaterialInstanceDynamic::Create(Master, D);
	const float CoreFrac = bExit ? 0.32f : 0.35f;
	const float Half = RadiusCm / CoreFrac;   // the card's half-size, so the core lands at RadiusCm
	Mi->SetScalarParameterValue(TEXT("CoreR"), CoreFrac);
	Mi->SetScalarParameterValue(TEXT("RingR"), bExit ? 0.48f : 0.66f);
	Mi->SetScalarParameterValue(TEXT("Stellate"), Stellate);
	Mi->SetScalarParameterValue(TEXT("Seed"), FMath::FRandRange(1.f, 90.f));
	if (bExit)
	{
		Mi->SetVectorParameterValue(TEXT("CoreColor"), FLinearColor(0.045f, 0.004f, 0.003f));
		Mi->SetVectorParameterValue(TEXT("RingColor"), FLinearColor(0.13f, 0.018f, 0.012f));   // everted, torn edge, wet and dark
	}
	D->SetDecalMaterial(Mi);
	D->DecalSize = FVector(8.f, Half, Half);   // X is the projection depth: the hull the mark is placed on can sit a few cm off the skin or cloth
	D->SetFadeScreenSize(0.f);
	D->SortOrder = bExit ? 2 : 1;
	D->SetupAttachment(Body, Bone);
	D->RegisterComponent();
	D->SetWorldLocationAndRotation(At, (-Normal).Rotation() + FRotator(0.f, 0.f, FMath::FRandRange(0.f, 360.f)));
	D->SetVisibility(false);
	Marks.Add({ D, Opp->GetHealth(), bExit, Normal });
	UE_LOG(LogTheRange, Display, TEXT("OW hd opp: %s mark on %s, %.2f cm %s"), bExit ? TEXT("exit") : TEXT("entry"), *Bone.ToString(), RadiusCm, Stellate > 0.2f ? TEXT("stellate") : TEXT("round"));
}

void UOverwatchHdOppComponent::TickGlass(ARollOpp* Opp)
{
	// while a cam has the body in glass the garments and grooms go (the bullet-cam glasses them, ROLL's kill-cam does not; either way
	// the anatomy reads better without them) and come back after; the face keeps whatever paint the cam gives it
	USkeletalMeshComponent* M = Opp->GetMesh();
	const UMaterialInterface* Mat = M && M->GetNumMaterials() > 0 ? M->GetMaterial(0) : nullptr;
	const UMaterialInstance* Mi = Cast<UMaterialInstance>(Mat);
	const FString N = Mi && Mi->Parent ? Mi->Parent->GetName() : (Mat ? Mat->GetName() : FString());
	const bool bNow = N.Contains(TEXT("Xray")) || N.Contains(TEXT("BulletCamGlass"));
	if (bNow == bGlass) { return; }
	bGlass = bNow;
	USkeletalMeshComponent* Face = Cast<USkeletalMeshComponent>(Opp->GetDefaultSubobjectByName(TEXT("OwHdFace")));
	if (!Face) { TInlineComponentArray<USkeletalMeshComponent*> Sk(Opp); for (USkeletalMeshComponent* S : Sk) { if (S && S->GetName() == TEXT("OwHdFace")) { Face = S; } } }
	if (bGlass)
	{
		GlassHidden.Reset();
		TInlineComponentArray<USceneComponent*> All(Opp);
		for (USceneComponent* C : All)
		{
			if (!C || C == M || C == Face || C == Shell || !C->IsVisible()) { continue; }
			if (C->IsA<USkinnedMeshComponent>() || C->IsA<UGroomComponent>()) { C->SetVisibility(false); GlassHidden.Add(C); }
		}
		if (Shell)
		{
			// the shell takes the body's glass; the body itself steps out (its bones still carry the anatomy)
			for (int32 S = 0; S < Shell->GetNumMaterials(); ++S) { Shell->SetMaterial(S, const_cast<UMaterialInterface*>(Mat)); }
			Shell->SetVisibility(true);
			M->SetVisibility(false, false);
			bShellOn = true;
		}
	}
	else
	{
		for (TWeakObjectPtr<USceneComponent>& C : GlassHidden) { if (C.IsValid()) { C->SetVisibility(true); } }
		GlassHidden.Reset();
		if (bShellOn && Shell) { Shell->SetVisibility(false); M->SetVisibility(true, false); bShellOn = false; }
		bStrands = !bStrands;   // re-apply the groom state on the next check
		NextCheck = 0.f;
	}
}

void UOverwatchHdOppComponent::TickView(ARollOpp* Opp)
{
	UWorld* W = GetWorld();
	APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager || Opp->IsDead()) { return; }
	const double Now = FPlatformTime::Seconds();
	if (Now < NextView) { return; }
	NextView = Now + 0.25;
	const FVector Eye = PC->PlayerCameraManager->GetCameraLocation();
	const FVector At = Opp->GetMesh() ? Opp->GetMesh()->GetBoneLocation(TEXT("spine_04")) : Opp->GetActorLocation();
	// a glass on him (narrow view, within a degree and a half): build his anatomy in the background
	if (CvHdPrewarm.GetValueOnGameThread() != 0 && PC->PlayerCameraManager->GetFOVAngle() < 12.f)
	{
		const FVector To = (At - Eye).GetSafeNormal();
		if (FVector::DotProduct(To, PC->PlayerCameraManager->GetCameraRotation().Vector()) > FMath::Cos(FMath::DegreesToRadians(1.5f)))
		{
			UOverwatchAnatomyComponent::Prewarm(Opp, Opp->GetMesh());
		}
	}
	// test lens: the HD opp nearest ow.HdView metres from the hide
	const float WantM = CvHdView.GetValueOnGameThread();
	if (WantM <= 0.f || AOverwatchBulletCam::IsRunning(W) || ARollKillCam::IsRunning(W)) { return; }
	APawn* P = PC->GetPawn();
	if (!P) { return; }
	const FVector Hide = P->GetActorLocation() + FVector(0.f, 0.f, 60.f);
	float Best = 1e12f; ARollOpp* Pick = nullptr;
	for (TActorIterator<ARollOpp> It(W); It; ++It)
	{
		if (!IsHd(*It) || It->IsDead()) { continue; }
		const float D = FMath::Abs(FVector::Dist(It->GetActorLocation(), Hide) * 0.01f - WantM);
		if (D < Best) { Best = D; Pick = *It; }
	}
	if (Pick != Opp) { return; }
	static TWeakObjectPtr<ACameraActor> Cam;
	if (!Cam.IsValid()) { Cam = W->SpawnActor<ACameraActor>(); if (Cam.IsValid()) { Cam->GetCameraComponent()->bConstrainAspectRatio = false; } }
	if (!Cam.IsValid()) { return; }
	Cam->GetCameraComponent()->SetFieldOfView(CvHdViewFov.GetValueOnGameThread());
	Cam->SetActorLocationAndRotation(Hide, (At - Hide).Rotation());
	if (PC->GetViewTarget() != Cam.Get())
	{
		PC->SetViewTargetWithBlend(Cam.Get(), 0.f);
		UE_LOG(LogTheRange, Display, TEXT("OW hd opp: test lens on %s at %.0f m, %.1f deg"), *Opp->GetName(), FVector::Dist(At, Hide) * 0.01f, CvHdViewFov.GetValueOnGameThread());
	}
}

void UOverwatchHdOppComponent::TickMarkCam(ARollOpp* Opp)
{
	const int32 Mode = CvMarkCam.GetValueOnGameThread();
	UWorld* W = GetWorld();
	if (Mode <= 0 || !W || AOverwatchBulletCam::IsRunning(W) || ARollKillCam::IsRunning(W)) { return; }
	const FMark* Pick = nullptr;
	for (const FMark& Mk : Marks) { if (Mk.Decal.IsValid() && Mk.Decal->IsVisible() && Mk.bExit == (Mode == 2)) { Pick = &Mk; } }
	APlayerController* PC = W->GetFirstPlayerController();
	if (!Pick || !PC) { return; }
	static TWeakObjectPtr<ACameraActor> Cam;
	if (!Cam.IsValid()) { Cam = W->SpawnActor<ACameraActor>(); if (Cam.IsValid()) { Cam->GetCameraComponent()->SetFieldOfView(40.f); Cam->GetCameraComponent()->bConstrainAspectRatio = false; } }
	if (!Cam.IsValid()) { return; }
	static TWeakObjectPtr<UPointLightComponent> Fill;   // a test view: a soft fill so a mark on the shaded (or ground-side) of a body reads
	if (!Fill.IsValid()) { UPointLightComponent* L = NewObject<UPointLightComponent>(Cam.Get()); L->SetupAttachment(Cam->GetRootComponent()); L->SetIntensity(1500.f); L->SetAttenuationRadius(250.f); L->SetCastShadows(false); L->RegisterComponent(); Fill = L; }
	// the pool under a body lying on its front would hide a chest mark from below: off for this view
	TInlineComponentArray<UStaticMeshComponent*> Sm(Opp);
	for (UStaticMeshComponent* C : Sm)
	{
		const UMaterialInterface* Pm = C ? C->GetMaterial(0) : nullptr;
		const UMaterialInstance* Pi = Cast<UMaterialInstance>(Pm);
		const FString Pn = Pi && Pi->Parent ? Pi->Parent->GetName() : (Pm ? Pm->GetName() : FString());
		if (Pn.Contains(TEXT("Pool")) && C->IsVisible()) { C->SetVisibility(false); }
	}
	// 70 cm out along the skin's normal, a little above, looking at the mark (the decal projects along -normal)
	const FVector At = Pick->Decal->GetComponentLocation();
	const FVector N = -Pick->Decal->GetForwardVector();
	const FVector Eye = At + N * 70.f + FVector(0.f, 0.f, 10.f);
	Cam->SetActorLocationAndRotation(Eye, (At - Eye).Rotation());
	if (PC->GetViewTarget() != Cam.Get()) { PC->SetViewTargetWithBlend(Cam.Get(), 0.f); UE_LOG(LogTheRange, Display, TEXT("OW hd opp: mark cam on the %s mark of %s"), Mode == 2 ? TEXT("exit") : TEXT("entry"), *Opp->GetName()); }
}

void UOverwatchHdOppComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ARollOpp* Opp = Cast<ARollOpp>(GetOwner());
	if (!Opp) { return; }
	TickGlass(Opp);
	TickMarkCam(Opp);
	TickView(Opp);
	// marks show when the hit has landed (the bullet-cam holds it to the impact beat)
	for (FMark& Mk : Marks)
	{
		UDecalComponent* D = Mk.Decal.Get();
		if (D && !D->IsVisible() && (Opp->IsDead() || Opp->GetHealth() < Mk.Health - 0.01f)) { D->SetVisibility(true); }
	}
	// grooms: strands while a cam is within 15 m of him, cards (or hidden) otherwise
	const float Now = float(FApp::GetCurrentTime());
	if (Grooms.Num() == 0 || Now < NextCheck) { return; }
	NextCheck = Now + 0.1f;
	bool bNear = false;
	UWorld* W = GetWorld();
	if (W && (AOverwatchBulletCam::IsRunning(W) || ARollKillCam::IsRunning(W)))
	{
		if (APlayerController* PC = W->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager) { bNear = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), Opp->GetActorLocation()) < 1500.f; }
		}
	}
	if (bNear == bStrands) { return; }
	bStrands = bNear;
	for (UGroomComponent* G : Grooms)
	{
		if (!G || !G->GroomAsset) { continue; }
		// strands near a cam; off otherwise (sub-pixel at the range, and the cards cost GPU time)
		if (bNear) { G->SetUseCards(false); G->SetVisibility(true); }
		else { G->SetVisibility(false); }
	}
}

// the editor bake (TheRangeBake.cpp) reaches the builder here
UMaterialInterface* TheRangeBake_OwWoundMark() { return MarkMaster(); }
