#include "OverwatchDummy.h"

#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"
#include "TheRange.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "Animation/Skeleton.h"
#include "BoneWeights.h"
#include "Engine/SkinnedAssetCommon.h"
#include "MeshDescription.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "SkeletalMeshAttributes.h"
#include "SkinnedAssetCompiler.h"
#endif

namespace
{
	TAutoConsoleVariable<int32> CvDummyBody(TEXT("ow.DummyBody"), 1, TEXT("1 = when the UE mannequin is missing, the human targets are the code-built range dummy. 0 = no fallback (no bodies without the mannequin). Read at spawn."));

#if WITH_EDITOR

	// Mesh space: cm, Z up, the body faces +Y (as the UE5 mannequin does, so ARollOpp's -90 yaw holds), its left side is +X.
	// Every bone's rotation is identity: bone space is mesh space moved to the joint.
	struct FBoneDef { const TCHAR* Name; int32 Parent; FVector At; };
	const FBoneDef Bones[] =
	{
		{ TEXT("root"),        -1, FVector(0.f, 0.f, 0.f) },        // 0
		{ TEXT("pelvis"),       0, FVector(0.f, 0.f, 96.f) },       // 1
		{ TEXT("spine_01"),     1, FVector(0.f, -1.f, 103.f) },     // 2
		{ TEXT("spine_02"),     2, FVector(0.f, -1.5f, 111.f) },    // 3
		{ TEXT("spine_03"),     3, FVector(0.f, -1.5f, 120.f) },    // 4
		{ TEXT("spine_04"),     4, FVector(0.f, -1.f, 130.f) },     // 5
		{ TEXT("spine_05"),     5, FVector(0.f, -0.5f, 140.f) },    // 6
		{ TEXT("neck_01"),      6, FVector(0.f, 0.5f, 150.f) },     // 7
		{ TEXT("neck_02"),      7, FVector(0.f, 1.5f, 155.f) },     // 8
		{ TEXT("head"),         8, FVector(0.f, 2.5f, 160.f) },     // 9
		{ TEXT("clavicle_l"),   6, FVector(3.f, 2.f, 146.f) },      // 10
		{ TEXT("upperarm_l"),  10, FVector(18.f, -1.f, 144.f) },    // 11
		{ TEXT("lowerarm_l"),  11, FVector(22.f, -1.f, 116.f) },    // 12
		{ TEXT("hand_l"),      12, FVector(24.f, 1.f, 90.f) },      // 13
		{ TEXT("clavicle_r"),   6, FVector(-3.f, 2.f, 146.f) },     // 14
		{ TEXT("upperarm_r"),  14, FVector(-18.f, -1.f, 144.f) },   // 15
		{ TEXT("lowerarm_r"),  15, FVector(-22.f, -1.f, 116.f) },   // 16
		{ TEXT("hand_r"),      16, FVector(-24.f, 1.f, 90.f) },     // 17
		{ TEXT("thigh_l"),      1, FVector(9.5f, 0.f, 92.f) },      // 18
		{ TEXT("calf_l"),      18, FVector(10.5f, 1.5f, 50.f) },    // 19
		{ TEXT("foot_l"),      19, FVector(10.5f, -3.f, 9.f) },     // 20
		{ TEXT("ball_l"),      20, FVector(10.5f, 10.f, 2.f) },     // 21
		{ TEXT("thigh_r"),      1, FVector(-9.5f, 0.f, 92.f) },     // 22
		{ TEXT("calf_r"),      22, FVector(-10.5f, 1.5f, 50.f) },   // 23
		{ TEXT("foot_r"),      23, FVector(-10.5f, -3.f, 9.f) },    // 24
		{ TEXT("ball_r"),      24, FVector(-10.5f, 10.f, 2.f) },    // 25
	};
	constexpr int32 NumBones = UE_ARRAY_COUNT(Bones);

	int32 BoneIndex(const TCHAR* Name)
	{
		for (int32 I = 0; I < NumBones; ++I) { if (FCString::Strcmp(Bones[I].Name, Name) == 0) { return I; } }
		return INDEX_NONE;
	}
	FVector BoneAt(const TCHAR* Name) { const int32 I = BoneIndex(Name); return I == INDEX_NONE ? FVector::ZeroVector : Bones[I].At; }

	// One piece of the skin: a capsule from A (radius RA) to B (radius RB), its cross-section squashed front to back by Squash.
	// Rigid on Bone; the first Blend of its length (0..1) leans half onto BlendBone so knees and elbows don't crack.
	struct FPiece { const TCHAR* Bone; int32 Slot; FVector A; FVector B; float RA; float RB; float Squash; const TCHAR* BlendBone; float Blend; };

	TArray<FPiece> Pieces()
	{
		TArray<FPiece> P;
		auto Limb = [&P](const TCHAR* Bone, const TCHAR* To, int32 Slot, float RA, float RB, const TCHAR* BlendBone, float Over = 2.f)
		{
			const FVector A = BoneAt(Bone), B = BoneAt(To);
			const FVector D = (B - A).GetSafeNormal();
			P.Add({ Bone, Slot, A - D * Over, B + D * Over, RA, RB, 1.f, BlendBone, BlendBone ? 0.15f : 0.f });
		};
		// Slot 0 is the lower body (ARollOpp paints it the pants colour), slot 1 everything above the belt.
		P.Add({ TEXT("pelvis"), 0, FVector(0.f, -1.f, 90.f), FVector(0.f, -1.f, 100.f), 15.5f, 15.f, 0.72f, nullptr, 0.f });
		P.Add({ TEXT("spine_02"), 1, FVector(0.f, -1.f, 104.f), FVector(0.f, -1.5f, 116.f), 14.5f, 15.f, 0.7f, TEXT("pelvis"), 0.2f });
		P.Add({ TEXT("spine_04"), 1, FVector(0.f, -1.f, 121.f), FVector(0.f, -0.5f, 134.f), 15.5f, 17.f, 0.66f, TEXT("spine_02"), 0.2f });
		P.Add({ TEXT("spine_05"), 1, FVector(0.f, -0.5f, 138.f), FVector(0.f, 0.f, 143.f), 17.f, 13.f, 0.62f, TEXT("spine_04"), 0.3f });
		P.Add({ TEXT("neck_01"), 1, FVector(0.f, 0.5f, 146.f), FVector(0.f, 2.f, 160.f), 5.8f, 5.5f, 1.f, TEXT("spine_05"), 0.2f });
		P.Add({ TEXT("head"), 1, FVector(0.f, 3.5f, 164.f), FVector(0.f, 2.f, 174.f), 9.f, 9.5f, 1.08f, nullptr, 0.f });
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const bool L = Side == 0;
			Limb(L ? TEXT("clavicle_l") : TEXT("clavicle_r"), L ? TEXT("upperarm_l") : TEXT("upperarm_r"), 1, 6.f, 6.5f, TEXT("spine_05"), 0.f);
			Limb(L ? TEXT("upperarm_l") : TEXT("upperarm_r"), L ? TEXT("lowerarm_l") : TEXT("lowerarm_r"), 1, 6.2f, 4.8f, L ? TEXT("clavicle_l") : TEXT("clavicle_r"));
			Limb(L ? TEXT("lowerarm_l") : TEXT("lowerarm_r"), L ? TEXT("hand_l") : TEXT("hand_r"), 1, 4.6f, 3.6f, L ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const FVector H = BoneAt(L ? TEXT("hand_l") : TEXT("hand_r"));
			P.Add({ L ? TEXT("hand_l") : TEXT("hand_r"), 1, H + FVector(0.f, 0.5f, -2.f), H + FVector(0.f, 1.5f, -12.f), 3.6f, 3.f, 1.6f, nullptr, 0.f });
			Limb(L ? TEXT("thigh_l") : TEXT("thigh_r"), L ? TEXT("calf_l") : TEXT("calf_r"), 0, 9.f, 6.8f, TEXT("pelvis"));
			Limb(L ? TEXT("calf_l") : TEXT("calf_r"), L ? TEXT("foot_l") : TEXT("foot_r"), 0, 6.6f, 4.6f, L ? TEXT("thigh_l") : TEXT("thigh_r"));
			const FVector F = BoneAt(L ? TEXT("foot_l") : TEXT("foot_r")), Ball = BoneAt(L ? TEXT("ball_l") : TEXT("ball_r"));
			P.Add({ L ? TEXT("foot_l") : TEXT("foot_r"), 0, F + FVector(0.f, -6.f, -4.f), Ball + FVector(0.f, 5.f, 0.f), 4.6f, 4.2f, 1.f, nullptr, 0.f });
		}
		return P;
	}

	// Physics: one capsule per body bone, from its joint toward the next joint down the chain.
	struct FBodyDef { const TCHAR* Bone; const TCHAR* To; float Radius; float Swing; float Twist; };
	const FBodyDef BodyDefs[] =
	{
		{ TEXT("pelvis"),     TEXT("spine_02"),   14.f, 0.f,  0.f },
		{ TEXT("spine_02"),   TEXT("spine_04"),   13.f, 15.f, 10.f },
		{ TEXT("spine_04"),   TEXT("neck_01"),    14.f, 15.f, 10.f },
		{ TEXT("neck_01"),    TEXT("head"),       5.5f, 20.f, 20.f },
		{ TEXT("head"),       nullptr,            10.f, 25.f, 30.f },
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), 6.f,  60.f, 40.f },
		{ TEXT("lowerarm_l"), TEXT("hand_l"),     4.6f, 70.f, 20.f },
		{ TEXT("hand_l"),     nullptr,            3.6f, 30.f, 20.f },
		{ TEXT("upperarm_r"), TEXT("lowerarm_r"), 6.f,  60.f, 40.f },
		{ TEXT("lowerarm_r"), TEXT("hand_r"),     4.6f, 70.f, 20.f },
		{ TEXT("hand_r"),     nullptr,            3.6f, 30.f, 20.f },
		{ TEXT("thigh_l"),    TEXT("calf_l"),     8.5f, 45.f, 15.f },
		{ TEXT("calf_l"),     TEXT("foot_l"),     6.f,  60.f, 5.f },
		{ TEXT("foot_l"),     TEXT("ball_l"),     4.5f, 25.f, 5.f },
		{ TEXT("thigh_r"),    TEXT("calf_r"),     8.5f, 45.f, 15.f },
		{ TEXT("calf_r"),     TEXT("foot_r"),     6.f,  60.f, 5.f },
		{ TEXT("foot_r"),     TEXT("ball_r"),     4.5f, 25.f, 5.f },
	};

	UMaterialInterface* DefaultMaterial()
	{
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}

	USkeletalMesh* BuildBody()
	{
		FReferenceSkeleton Ref;
		{
			FReferenceSkeletonModifier Mod(Ref, nullptr);
			for (int32 I = 0; I < NumBones; ++I)
			{
				const FBoneDef& B = Bones[I];
				const FVector Local = B.Parent == INDEX_NONE ? B.At : B.At - Bones[B.Parent].At;
				Mod.Add(FMeshBoneInfo(FName(B.Name), FString(B.Name), B.Parent), FTransform(Local));
			}
		}

		FMeshDescription MD;
		FSkeletalMeshAttributes Attr(MD);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(1);
		const FName SlotNames[2] = { FName(TEXT("Lower")), FName(TEXT("Upper")) };
		FPolygonGroupID Groups[2];
		for (int32 S = 0; S < 2; ++S)
		{
			Groups[S] = MD.CreatePolygonGroup();
			Attr.GetPolygonGroupMaterialSlotNames()[Groups[S]] = SlotNames[S];
		}
		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		FSkinWeightsVertexAttributesRef Skin = Attr.GetVertexSkinWeights();
		FBox Bounds(ForceInit);

		constexpr int32 Seg = 16, CapRings = 5;
		for (const FPiece& P : Pieces())
		{
			const int32 BoneI = BoneIndex(P.Bone);
			const int32 BlendI = P.BlendBone ? BoneIndex(P.BlendBone) : INDEX_NONE;
			FVector W = P.B - P.A;
			const float Len = W.Size();
			W = Len > 0.01f ? W / Len : FVector::UpVector;
			FVector U = FVector(1.f, 0.f, 0.f) - W * FVector::DotProduct(FVector(1.f, 0.f, 0.f), W);   // side axis: the body's width
			U = U.SizeSquared() < 1e-4f ? FVector(0.f, 1.f, 0.f) : U.GetSafeNormal();
			const FVector V = FVector::CrossProduct(W, U).GetSafeNormal();                         // front-back: squashed
			// Profile along the axis: a hemisphere at A, a hemisphere at B. (offset along W, radius scale, normal's W part)
			struct FRing { FVector C; float R; float NW; float T; };
			TArray<FRing> Rings;
			for (int32 I = 0; I <= CapRings; ++I)
			{
				const float Th = FMath::DegreesToRadians(-90.f + 90.f * float(I) / float(CapRings));
				Rings.Add({ P.A + W * (P.RA * FMath::Sin(Th)), P.RA * FMath::Cos(Th), FMath::Sin(Th), 0.f });
			}
			for (int32 I = 0; I <= CapRings; ++I)
			{
				const float Th = FMath::DegreesToRadians(90.f * float(I) / float(CapRings));
				Rings.Add({ P.B + W * (P.RB * FMath::Sin(Th)), P.RB * FMath::Cos(Th), FMath::Sin(Th), 1.f });
			}
			TArray<FVertexInstanceID> Inst;
			TArray<FVector3f> Nrm;
			for (int32 RI = 0; RI < Rings.Num(); ++RI)
			{
				const FRing& R = Rings[RI];
				for (int32 S = 0; S < Seg; ++S)
				{
					const float A = 2.f * UE_PI * float(S) / float(Seg);
					const float Ca = FMath::Cos(A), Sa = FMath::Sin(A);
					const FVector Pos = R.C + U * (R.R * Ca) + V * (R.R * Sa * P.Squash);
					const float Cw = FMath::Sqrt(FMath::Max(0.f, 1.f - R.NW * R.NW));
					const FVector N = (U * Ca + V * (Sa / FMath::Max(P.Squash, 0.1f))).GetSafeNormal() * Cw + W * R.NW;
					const FVertexID Vid = MD.CreateVertex();
					Positions[Vid] = FVector3f(Pos);
					Bounds += Pos;
					// Rigid on the bone, leaning onto the blend bone over the first stretch of the piece.
					const float T = Len > 0.01f ? FVector::DotProduct(Pos - P.A, W) / Len : 1.f;
					const float Lean = (BlendI != INDEX_NONE && P.Blend > 0.f) ? 0.5f * FMath::Clamp(1.f - T / P.Blend, 0.f, 1.f) : 0.f;
					TArray<UE::AnimationCore::FBoneWeight> Wt;
					Wt.Add(UE::AnimationCore::FBoneWeight(FBoneIndexType(BoneI), 1.f - Lean));
					if (Lean > 0.01f) { Wt.Add(UE::AnimationCore::FBoneWeight(FBoneIndexType(BlendI), Lean)); }
					Skin.Set(Vid, Wt);
					const FVertexInstanceID In = MD.CreateVertexInstance(Vid);
					Attr.GetVertexInstanceNormals()[In] = FVector3f(N.GetSafeNormal());
					Attr.GetVertexInstanceTangents()[In] = FVector3f((V * Ca - U * Sa).GetSafeNormal());
					Attr.GetVertexInstanceBinormalSigns()[In] = 1.f;
					Attr.GetVertexInstanceUVs().Set(In, 0, FVector2f(float(S) / float(Seg), float(RI) / float(Rings.Num() - 1)));
					Inst.Add(In);
					Nrm.Add(FVector3f(N));
				}
			}
			auto Tri = [&](int32 IA, int32 IB, int32 IC)
			{
				const FVector3f PA = Positions[MD.GetVertexInstanceVertex(Inst[IA])], PB = Positions[MD.GetVertexInstanceVertex(Inst[IB])], PC = Positions[MD.GetVertexInstanceVertex(Inst[IC])];
				const FVector3f Fn = FVector3f::CrossProduct(PC - PA, PB - PA);   // UE: Cross(C - A, B - A) is the front normal
				if (Fn.SizeSquared() < 1e-6f) { return; }                          // the pole rings collapse to a point
				const FVector3f Out = Nrm[IA] + Nrm[IB] + Nrm[IC];
				FVertexInstanceID Corners[3] = { Inst[IA], Inst[IB], Inst[IC] };
				if (FVector3f::DotProduct(Fn, Out) < 0.f) { Swap(Corners[1], Corners[2]); }
				MD.CreateTriangle(Groups[P.Slot], MakeArrayView(Corners, 3));
			};
			for (int32 RI = 0; RI + 1 < Rings.Num(); ++RI)
			{
				for (int32 S = 0; S < Seg; ++S)
				{
					const int32 S2 = (S + 1) % Seg;
					Tri(RI * Seg + S, RI * Seg + S2, (RI + 1) * Seg + S2);
					Tri(RI * Seg + S, (RI + 1) * Seg + S2, (RI + 1) * Seg + S);
				}
			}
		}

		USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage(), TEXT("SKM_OW_Dummy"), RF_Transient);
		Mesh->PreEditChange(nullptr);
		Mesh->SetRefSkeleton(Ref);
		Mesh->CalculateInvRefMatrices();
		TArray<FSkeletalMaterial> Mats;
		for (int32 S = 0; S < 2; ++S)
		{
			FSkeletalMaterial M;
			M.MaterialInterface = DefaultMaterial();
			M.MaterialSlotName = SlotNames[S];
			M.ImportedMaterialSlotName = SlotNames[S];
			Mats.Add(M);
		}
		Mesh->SetMaterials(Mats);
		Mesh->GetImportedModel()->LODModels.Empty();
		Mesh->GetImportedModel()->LODModels.Add(new FSkeletalMeshLODModel());
		Mesh->ResetLODInfo();
		FSkeletalMeshLODInfo& Lod = Mesh->AddLODInfo();
		Lod.BuildSettings.bRecomputeNormals = false;
		Lod.BuildSettings.bRecomputeTangents = true;
		Mesh->CreateMeshDescription(0, MoveTemp(MD));
		Mesh->CommitMeshDescription(0);
		Mesh->SetImportedBounds(FBoxSphereBounds(Bounds));

		USkeleton* Skel = NewObject<USkeleton>(GetTransientPackage(), TEXT("SK_OW_Dummy"), RF_Transient);
		Skel->MergeAllBonesToBoneTree(Mesh);
		Mesh->SetSkeleton(Skel);
		Mesh->PostEditChange();   // builds the render data from the committed description
		TArray<USkinnedAsset*> Pending;
		Pending.Add(Mesh);
		FSkinnedAssetCompilingManager::Get().FinishCompilation(Pending);   // the build may be async: the opps need it now
		return Mesh;
	}

	UPhysicsAsset* BuildPhysics(USkeletalMesh* Mesh)
	{
		UPhysicsAsset* PA = NewObject<UPhysicsAsset>(GetTransientPackage(), TEXT("PA_OW_Dummy"), RF_Transient);
		TArray<int32> WithBody;
		for (const FBodyDef& D : BodyDefs)
		{
			const FVector From = BoneAt(D.Bone);
			const FVector To = D.To ? BoneAt(D.To) : From + (FCString::Strcmp(D.Bone, TEXT("head")) == 0 ? FVector(0.f, 1.f, 18.f) : FVector(0.f, 1.f, -13.f));   // head up, hands down: a short capsule past the joint
			USkeletalBodySetup* BS = NewObject<USkeletalBodySetup>(PA, NAME_None, RF_Transient);
			BS->BoneName = FName(D.Bone);
			BS->PhysicsType = PhysType_Default;
			BS->CollisionTraceFlag = CTF_UseSimpleAsComplex;   // traces hit the capsules: no render-mesh collision on a skinned body
			const FVector Axis = To - From;
			const float Len = FMath::Max(Axis.Size() - 2.f * D.Radius, 1.f);
			FKSphylElem E(D.Radius, Len);
			E.Center = Axis * 0.5f;                                  // bone space = mesh space at the joint (identity bone rotations)
			E.Rotation = FRotationMatrix::MakeFromZ(Axis.GetSafeNormal()).Rotator();
			BS->AggGeom.SphylElems.Add(E);
			PA->SkeletalBodySetups.Add(BS);
			WithBody.Add(BoneIndex(D.Bone));
		}
		// Joints: each body hangs off the nearest ancestor that has one.
		for (const FBodyDef& D : BodyDefs)
		{
			int32 Parent = Bones[BoneIndex(D.Bone)].Parent;
			while (Parent != INDEX_NONE && !WithBody.Contains(Parent)) { Parent = Bones[Parent].Parent; }
			if (Parent == INDEX_NONE) { continue; }
			UPhysicsConstraintTemplate* C = NewObject<UPhysicsConstraintTemplate>(PA, NAME_None, RF_Transient);
			FConstraintInstance& CI = C->DefaultInstance;
			CI.JointName = FName(D.Bone);
			CI.ConstraintBone1 = FName(D.Bone);
			CI.ConstraintBone2 = FName(Bones[Parent].Name);
			CI.SetRefFrame(EConstraintFrame::Frame1, FTransform::Identity);
			CI.SetRefFrame(EConstraintFrame::Frame2, FTransform(BoneAt(D.Bone) - Bones[Parent].At));
			CI.SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Limited, D.Swing);
			CI.SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Limited, D.Swing);
			CI.SetAngularTwistLimit(EAngularConstraintMotion::ACM_Limited, D.Twist);
			C->UpdateProfileInstance();
			PA->ConstraintSetup.Add(C);
		}
		PA->UpdateBodySetupIndexMap();
		PA->UpdateBoundsBodiesArray();
		PA->SetPreviewMesh(Mesh);
		return PA;
	}
#endif

	TStrongObjectPtr<USkeletalMesh> GBody;
	TStrongObjectPtr<UPhysicsAsset> GPhys;
	bool GTried = false;

	void Ensure()
	{
		if (GTried) { return; }
		GTried = true;
#if WITH_EDITOR
		const double T0 = FPlatformTime::Seconds();
		USkeletalMesh* Mesh = BuildBody();
		if (!Mesh || !Mesh->GetResourceForRendering())
		{
			UE_LOG(LogTheRange, Error, TEXT("OW dummy: the range dummy did not build; human targets stay empty without the mannequin"));
			return;
		}
		GBody.Reset(Mesh);
		GPhys.Reset(BuildPhysics(Mesh));
		UE_LOG(LogTheRange, Display, TEXT("OW dummy: built the range dummy (%d bones, %d bodies) in %.0f ms"), NumBones, GPhys->SkeletalBodySetups.Num(), (FPlatformTime::Seconds() - T0) * 1000.0);
#else
		UE_LOG(LogTheRange, Warning, TEXT("OW dummy: cooked build, no range dummy; human targets need the mannequin (FETCH_ASSETS.md)"));
#endif
	}
}

USkeletalMesh* OverwatchDummy::Body()
{
	if (CvDummyBody.GetValueOnGameThread() == 0) { return nullptr; }
	Ensure();
	return GBody.Get();
}

UPhysicsAsset* OverwatchDummy::Physics()
{
	if (CvDummyBody.GetValueOnGameThread() == 0) { return nullptr; }
	Ensure();
	return GPhys.Get();
}
