#include "RollGore.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "RollOpp.h"

#include "TheRange.h"

namespace
{
	TAutoConsoleVariable<float> CvGoreCap(TEXT("roll.GoreCap"), 1.f, TEXT("Scales every gore pool and how much is emitted (droplets 800, chunks 60, mist 48, mist cards 40, streaks 30 per body at 1)."));
	TAutoConsoleVariable<int32> CvWounds(TEXT("roll.Wounds"), 1, TEXT("1 = opps wear the deforming wound skin (entry dents, exit craters); 0 = the old flat paint. Applies at spawn."));
	int32 GTotalWounds = 0;

	float GoreScale()
	{
		static IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("roll.Gore"));
		return V ? V->GetFloat() : 1.f;
	}
	float GoreCap() { return FMath::Clamp(CvGoreCap.GetValueOnGameThread(), 0.05f, 4.f); }
	int32 Cap(int32 Base) { return FMath::Max(4, FMath::RoundToInt(float(Base) * GoreCap())); }

	struct FWoundNames
	{
		FName W[8], D[8], Q[8];
		FWoundNames()
		{
			for (int32 I = 0; I < 8; ++I)
			{
				W[I] = *FString::Printf(TEXT("W%d"), I);
				D[I] = *FString::Printf(TEXT("WD%d"), I);
				Q[I] = *FString::Printf(TEXT("WP%d"), I);
			}
		}
	};
	const FWoundNames& Names() { static const FWoundNames N; return N; }

	constexpr int32 DropPool = 800;
	constexpr int32 PuffPool = 192;   // mist cards: 3-6 per puff
	constexpr int32 CardPool = 40;

	// A teardrop, revolved about Z: a round head 100 units across centred on the origin, a tail tapering from z = -25 to a point at z = -275 (2.5 head lengths).
	// +Z is the direction of travel, so the tail trails. The blood material stretches only the tail (per-instance data 1).
	UStaticMesh* BuildTeardrop(UObject* Outer, UMaterialInterface* Mat)
	{
		FMeshDescription Mesh;
		FStaticMeshAttributes Attr(Mesh);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(1);
		const FPolygonGroupID Grp = Mesh.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Grp] = FName(TEXT("Blood"));
		TArray<FVector2D> Prof;   // (r, z)
		const int32 NH = 10, NT = 9, Seg = 12;
		for (int32 I = 0; I <= NH; ++I) { const double Phi = double(I) / double(NH) * FMath::DegreesToRadians(120.0); Prof.Add(FVector2D(50.0 * FMath::Sin(Phi), 50.0 * FMath::Cos(Phi))); }
		for (int32 T = 1; T <= NT; ++T) { const double F = double(T) / double(NT); Prof.Add(FVector2D(43.3 * FMath::Square(1.0 - F), -25.0 - 250.0 * F)); }
		const int32 NP = Prof.Num();
		TArray<FVector2D> ProfN;
		for (int32 I = 0; I < NP; ++I)
		{
			const FVector2D Tg = Prof[FMath::Min(I + 1, NP - 1)] - Prof[FMath::Max(I - 1, 0)];
			ProfN.Add(FVector2D(-Tg.Y, Tg.X).GetSafeNormal());
		}
		TArray<FVertexInstanceID> Inst;
		Inst.SetNum(NP * Seg);
		for (int32 I = 0; I < NP; ++I)
		{
			const bool bPole = Prof[I].X < 1e-3;
			FVertexInstanceID Shared;
			for (int32 S = 0; S < Seg; ++S)
			{
				if (bPole && S > 0) { Inst[I * Seg + S] = Shared; continue; }
				const double A = double(S) / double(Seg) * 2.0 * UE_DOUBLE_PI;
				const FVector3f Pos(float(Prof[I].X * FMath::Cos(A)), float(Prof[I].X * FMath::Sin(A)), float(Prof[I].Y));
				FVector3f N(float(ProfN[I].X * FMath::Cos(A)), float(ProfN[I].X * FMath::Sin(A)), float(ProfN[I].Y));
				if (bPole) { N = FVector3f(0.f, 0.f, I == 0 ? 1.f : -1.f); }
				const FVertexID V = Mesh.CreateVertex();
				Attr.GetVertexPositions()[V] = Pos;
				const FVertexInstanceID In = Mesh.CreateVertexInstance(V);
				Attr.GetVertexInstanceNormals()[In] = N.GetSafeNormal();
				Attr.GetVertexInstanceTangents()[In] = FVector3f(float(-FMath::Sin(A)), float(FMath::Cos(A)), 0.f);
				Attr.GetVertexInstanceBinormalSigns()[In] = 1.f;
				Attr.GetVertexInstanceUVs().Set(In, 0, FVector2f(float(S) / float(Seg), float(I) / float(NP - 1)));
				Inst[I * Seg + S] = In;
				if (S == 0) { Shared = In; }
			}
		}
		const TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		auto Tri = [&](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID Cc)
		{
			const FVector3f PA = Pos[Mesh.GetVertexInstanceVertex(A)], PB = Pos[Mesh.GetVertexInstanceVertex(B)], PC = Pos[Mesh.GetVertexInstanceVertex(Cc)];
			const FVector3f Face = FVector3f::CrossProduct(PB - PA, PC - PA);
			if (Face.SizeSquared() < 1e-6f) { return; }
			const FVector3f Out = (PA + PB + PC) / 3.f - FVector3f(0.f, 0.f, 0.f);   // outward ~ away from the axis; the axis is the z line
			const FVector3f OutN(Out.X, Out.Y, 0.f);
			FVertexInstanceID V1 = B, V2 = Cc;
			const FVector3f Fn = FVector3f::CrossProduct(PC - PA, PB - PA);   // UE: Cross(C - A, B - A) is the front normal
			const float Dot = FVector3f::DotProduct(Fn, OutN.SizeSquared() > 1e-4f ? OutN : FVector3f(0.f, 0.f, (PA.Z + PB.Z + PC.Z) > 0.f ? 1.f : -1.f));
			if (Dot < 0.f) { Swap(V1, V2); }
			const FVertexInstanceID Corners[3] = { A, V1, V2 };
			Mesh.CreateTriangle(Grp, MakeArrayView(Corners, 3));
		};
		for (int32 I = 0; I + 1 < NP; ++I)
		{
			for (int32 S = 0; S < Seg; ++S)
			{
				const int32 S2 = (S + 1) % Seg;
				Tri(Inst[I * Seg + S], Inst[I * Seg + S2], Inst[(I + 1) * Seg + S2]);
				Tri(Inst[I * Seg + S], Inst[(I + 1) * Seg + S2], Inst[(I + 1) * Seg + S]);
			}
		}
		UStaticMesh* SM = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
		SM->GetStaticMaterials().Add(FStaticMaterial(Mat, FName(TEXT("Blood"))));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;
		Params.bCommitMeshDescription = false;
		Params.bMarkPackageDirty = false;
		Params.bBuildSimpleCollision = false;
		TArray<const FMeshDescription*> Descs;
		Descs.Add(&Mesh);
		if (!SM->BuildFromMeshDescriptions(Descs, Params)) { return nullptr; }
		return SM;
	}

	// gore6: a mesh from a vertex list and triangles. bRadial: outward is away from the origin (lumps); otherwise +Z (discs). bFlat: one normal per face (broken bone).
	UStaticMesh* BuildTriMesh(UObject* Outer, UMaterialInterface* Mat, const TArray<FVector3f>& Verts, const TArray<FIntVector>& Tris, bool bRadial, bool bFlat)
	{
		FMeshDescription Mesh;
		FStaticMeshAttributes Attr(Mesh);
		Attr.Register();
		Attr.GetVertexInstanceUVs().SetNumChannels(1);
		const FPolygonGroupID Grp = Mesh.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Grp] = FName(TEXT("Gore"));
		TArray<FIntVector> T = Tris;
		TArray<FVector3f> Fn;
		Fn.SetNum(T.Num());
		TArray<FVector3f> Vn;
		Vn.Init(FVector3f::ZeroVector, Verts.Num());
		for (int32 I = 0; I < T.Num(); ++I)
		{
			FIntVector& F = T[I];
			FVector3f N = FVector3f::CrossProduct(Verts[F.Z] - Verts[F.X], Verts[F.Y] - Verts[F.X]);   // UE front normal: Cross(C - A, B - A)
			const FVector3f Cen = (Verts[F.X] + Verts[F.Y] + Verts[F.Z]) / 3.f;
			const FVector3f Ref = bRadial ? Cen : FVector3f(0.f, 0.f, 1.f);
			if (FVector3f::DotProduct(N, Ref) < 0.f) { Swap(F.Y, F.Z); N = -N; }
			Fn[I] = N;
			Vn[F.X] += N; Vn[F.Y] += N; Vn[F.Z] += N;
		}
		auto MakeInst = [&](const FVector3f& P, const FVector3f& N) -> FVertexInstanceID
		{
			const FVertexID V = Mesh.CreateVertex();
			Attr.GetVertexPositions()[V] = P;
			const FVertexInstanceID In = Mesh.CreateVertexInstance(V);
			const FVector3f Nn = N.GetSafeNormal();
			Attr.GetVertexInstanceNormals()[In] = Nn;
			FVector3f Tg = FVector3f::CrossProduct(Nn, FVector3f(0.f, 0.f, 1.f));
			if (Tg.SizeSquared() < 1e-4f) { Tg = FVector3f(1.f, 0.f, 0.f); }
			Attr.GetVertexInstanceTangents()[In] = Tg.GetSafeNormal();
			Attr.GetVertexInstanceBinormalSigns()[In] = 1.f;
			Attr.GetVertexInstanceUVs().Set(In, 0, FVector2f(P.X * 0.01f + 0.5f, P.Y * 0.01f + 0.5f));
			return In;
		};
		if (bFlat)
		{
			for (int32 I = 0; I < T.Num(); ++I)
			{
				const FVertexInstanceID Corners[3] = { MakeInst(Verts[T[I].X], Fn[I]), MakeInst(Verts[T[I].Y], Fn[I]), MakeInst(Verts[T[I].Z], Fn[I]) };
				Mesh.CreateTriangle(Grp, MakeArrayView(Corners, 3));
			}
		}
		else
		{
			TArray<FVertexInstanceID> Inst;
			for (int32 I = 0; I < Verts.Num(); ++I) { Inst.Add(MakeInst(Verts[I], Vn[I])); }
			for (int32 I = 0; I < T.Num(); ++I)
			{
				const FVertexInstanceID Corners[3] = { Inst[T[I].X], Inst[T[I].Y], Inst[T[I].Z] };
				Mesh.CreateTriangle(Grp, MakeArrayView(Corners, 3));
			}
		}
		UStaticMesh* SM = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
		SM->GetStaticMaterials().Add(FStaticMaterial(Mat, FName(TEXT("Gore"))));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bFastBuild = true;
		Params.bCommitMeshDescription = false;
		Params.bMarkPackageDirty = false;
		Params.bBuildSimpleCollision = false;
		TArray<const FMeshDescription*> Descs;
		Descs.Add(&Mesh);
		if (!SM->BuildFromMeshDescriptions(Descs, Params)) { return nullptr; }
		if (UBodySetup* Bs = SM->GetBodySetup())
		{
			// Same runtime-cook path as ShapeKit: convex verts in, Chaos hulls out (a lump rolls and settles; it does not need the exact shape).
			Bs->CollisionTraceFlag = CTF_UseSimpleAsComplex;
			Bs->bGenerateMirroredCollision = false;
			if (bRadial)
			{
				FKConvexElem Ce;
				for (const FVector3f& P : Verts) { Ce.VertexData.Add(FVector(P.X, P.Y, P.Z)); }
				Ce.ElemBox = FBox(Ce.VertexData);
				Bs->AggGeom.ConvexElems.Reset();
				Bs->AggGeom.ConvexElems.Add(Ce);
				Bs->bHasCookedCollisionData = true;
				Bs->InvalidatePhysicsData();
				Bs->CreatePhysicsMeshes();
			}
			else { Bs->bNeverNeedsCookedCollisionData = true; }
		}
		return SM;
	}

	// gore6: a tissue lump: a low-poly icosphere (42 verts; a 12-vert shard for bone), every vertex pushed in or out by 3-octave noise (+-35 %, bone +-45 %),
	// one end pinched. 10 units across; scaled when thrown (1-3 cm).
	UStaticMesh* BuildLump(UObject* Outer, UMaterialInterface* Mat, int32 Seed, bool bBone)
	{
		const float Tq = (1.f + FMath::Sqrt(5.f)) * 0.5f;
		TArray<FVector3f> V = { {-1.f,Tq,0.f},{1.f,Tq,0.f},{-1.f,-Tq,0.f},{1.f,-Tq,0.f},{0.f,-1.f,Tq},{0.f,1.f,Tq},{0.f,-1.f,-Tq},{0.f,1.f,-Tq},{Tq,0.f,-1.f},{Tq,0.f,1.f},{-Tq,0.f,-1.f},{-Tq,0.f,1.f} };
		for (FVector3f& P : V) { P.Normalize(); }
		TArray<FIntVector> F = { {0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},{1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},{3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},{4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1} };
		if (!bBone)
		{
			TMap<uint64, int32> Mid;
			auto Mp = [&](int32 A, int32 B) -> int32
			{
				const uint64 Key = (uint64(FMath::Min(A, B)) << 32) | uint64(FMath::Max(A, B));
				if (const int32* Found = Mid.Find(Key)) { return *Found; }
				FVector3f M = (V[A] + V[B]) * 0.5f;
				M.Normalize();
				V.Add(M);
				Mid.Add(Key, V.Num() - 1);
				return V.Num() - 1;
			};
			TArray<FIntVector> F2;
			for (const FIntVector& T : F)
			{
				const int32 Ab = Mp(T.X, T.Y), Bc = Mp(T.Y, T.Z), Ca = Mp(T.Z, T.X);
				F2.Add(FIntVector(T.X, Ab, Ca)); F2.Add(FIntVector(T.Y, Bc, Ab)); F2.Add(FIntVector(T.Z, Ca, Bc)); F2.Add(FIntVector(Ab, Bc, Ca));
			}
			F = F2;
		}
		const FVector Off(Seed * 7.31, Seed * 3.17, Seed * 1.93);
		const float Amp = bBone ? 0.45f : 0.35f;
		for (FVector3f& P : V)
		{
			const FVector3f P0 = P;
			const FVector Pn(P0.X, P0.Y, P0.Z);
			const double N = 0.55 * FMath::PerlinNoise3D(Pn * 1.6 + Off) + 0.30 * FMath::PerlinNoise3D(Pn * 3.7 + Off * 1.3) + 0.15 * FMath::PerlinNoise3D(Pn * 8.1 + Off * 1.7);
			FVector3f Q = P0 * (1.f + Amp * FMath::Clamp(float(N) * 1.6f, -1.f, 1.f));
			const float Zp = FMath::Clamp(P0.Z, 0.f, 1.f);
			const float Pinch = 1.f - 0.55f * Zp * Zp;   // one end squeezed to a tail
			Q.X *= Pinch; Q.Y *= Pinch; Q.Z *= 1.f + 0.25f * Zp;
			P = Q * 5.f;
		}
		return BuildTriMesh(Outer, Mat, V, F, true, bBone);
	}

	// gore6: a flat disc (Inner 0) or an annulus in the XY plane, facing +Z, 50 units radius at Outer1 = 1, with a torn, irregular rim (Jit).
	UStaticMesh* BuildDisc(UObject* Outer, UMaterialInterface* Mat, float Inner, float Outer1, int32 Seed, float Jit)
	{
		const int32 Seg = 24;
		TArray<FVector3f> V;
		TArray<FIntVector> F;
		auto Rim = [&](int32 I, float R) -> float
		{
			const float A = float(I) / float(Seg) * 2.f * UE_PI;
			return R * (1.f + Jit * (0.55f * FMath::Sin(A * 3.f + float(Seed)) + 0.3f * FMath::Sin(A * 5.f + float(Seed) * 2.3f) + 0.15f * FMath::Sin(A * 9.f + float(Seed) * 4.1f))) * 50.f;
		};
		auto Pt = [&](int32 I, float R) -> FVector3f
		{
			const float A = float(I % Seg) / float(Seg) * 2.f * UE_PI;
			return FVector3f(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f);
		};
		if (Inner <= 0.f)
		{
			V.Add(FVector3f(0.f, 0.f, 0.f));
			for (int32 I = 0; I < Seg; ++I) { V.Add(Pt(I, Rim(I, Outer1))); }
			for (int32 I = 0; I < Seg; ++I) { F.Add(FIntVector(0, 1 + I, 1 + (I + 1) % Seg)); }
		}
		else
		{
			for (int32 I = 0; I < Seg; ++I) { V.Add(Pt(I, Inner * 50.f)); }
			for (int32 I = 0; I < Seg; ++I) { V.Add(Pt(I, Rim(I, Outer1))); }
			for (int32 I = 0; I < Seg; ++I)
			{
				const int32 J = (I + 1) % Seg;
				F.Add(FIntVector(I, Seg + I, Seg + J));
				F.Add(FIntVector(I, Seg + J, J));
			}
		}
		return BuildTriMesh(Outer, Mat, V, F, false, false);
	}
}

// ---------------------------------------------------------------- the wound buffer

URollWoundBuffer::URollWoundBuffer()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void URollWoundBuffer::SetSkin(const TArray<UMaterialInstanceDynamic*>& Mids, float InSizeScale)
{
	Skin.Reset();
	for (UMaterialInstanceDynamic* M : Mids) { if (M) { Skin.Add(M); } }
	SizeScale = InSizeScale;
}

void URollWoundBuffer::Add(FName Bone, const FVector& LocalPos, const FVector& LocalDir, bool bExit, float DiameterCm, float Ragged)
{
	FRollWoundRec R;
	R.Bone = Bone;
	R.LocalPos = LocalPos;
	R.LocalDir = LocalDir.GetSafeNormal();
	R.bExit = bExit;
		{
			const FString Bn = Bone.ToString().ToLower();
			// Site decides the bleed: femoral (thigh) and the abdominal aorta / iliacs (pelvis, lower spine) run hard; a lung or a limb much less.
			if (Bn.Contains(TEXT("thigh"))) { R.Bleed = 2.4f; }
			else if (Bn.Contains(TEXT("pelvis")) || Bn.Contains(TEXT("spine_01")) || Bn.Contains(TEXT("spine_02"))) { R.Bleed = 2.2f; }
			else if (Bn.Contains(TEXT("neck"))) { R.Bleed = 1.8f; }
			else if (Bn.Contains(TEXT("spine_03")) || Bn.Contains(TEXT("spine_04")) || Bn.Contains(TEXT("spine_05"))) { R.Bleed = 0.85f; }
			else if (Bn.Contains(TEXT("arm")) || Bn.Contains(TEXT("hand")) || Bn.Contains(TEXT("calf")) || Bn.Contains(TEXT("foot")) || Bn.Contains(TEXT("clavicle"))) { R.Bleed = 0.7f; }
		}
	// The hole is r_core: entry 0.4 cm (7.62) / 0.5 cm (10mm); exit 1.0-3.5 cm by the exit diameter. The WPO crater reaches further out.
	R.Core = bExit ? FMath::Clamp(DiameterCm * 0.5f, 1.0f, 3.5f) : (DiameterCm >= 4.0f ? 0.5f : 0.4f);   // gore5: the 7.62 hole reads bigger than the pistol's, as briefed
	R.Radius = bExit ? FMath::Clamp(R.Core * 2.2f, 3.0f, 5.5f) : FMath::Max(1.8f, R.Core * 2.5f);   // an entry is a small dimple (a crater wider than a limb wraps it)
	R.Depth = bExit ? FMath::Clamp(R.Core * 1.2f + 1.5f, 3.f, 4.5f) : (DiameterCm >= 4.0f ? 1.4f : 1.1f);
	R.Ragged = Ragged;
	R.BornAt = GetWorld()->GetTimeSeconds();
	R.RunClock = R.BornAt;
	R.BornReal = GetWorld()->GetRealTimeSeconds();
	R.WellClock = R.BornReal;
	if (bExit) { ++ExitCount; }
	++GTotalWounds;
	int32 Slot = 0;
	if (Wounds.Num() < 8) { Slot = Wounds.Add(R); }
	else
	{
		int32 Oldest = 0;
		for (int32 I = 1; I < Wounds.Num(); ++I) { if (Wounds[I].BornAt < Wounds[Oldest].BornAt) { Oldest = I; } }
		Wounds[Oldest] = R;
		Slot = Oldest;
	}
	SetComponentTickEnabled(true);
	if (ARollOpp* OppOwner = Cast<ARollOpp>(GetOwner())) { PlaceBacker(Slot, OppOwner->GetMesh()); }
}

// gore6: behind every hole a dark cavity backer, so the pad never shows through a hole in the shirt. A masked-shape disc (0.08,0.01,0.01) of twice the hole's radius,
// 1.5 cm inside the surface along the round's path, facing outward; an exit adds a lighter ring of torn tissue around it. Both ride the bone.
void URollWoundBuffer::PlaceBacker(int32 Slot, USkeletalMeshComponent* Mesh)
{
	ARollGore* Gore = ARollGore::Get(GetWorld());
	if (!Gore || !Mesh || !Wounds.IsValidIndex(Slot) || !GetOwner()) { return; }
	UStaticMesh* DiscM = Gore->BackerDiscMesh();
	if (!DiscM) { return; }
	const FRollWoundRec& R = Wounds[Slot];
	const int32 B = Mesh->GetBoneIndex(R.Bone);
	if (B == INDEX_NONE) { return; }
	const FTransform BT = Mesh->GetBoneTransform(B);
	const FVector P = BT.TransformPosition(R.LocalPos);
	const FVector Travel = BT.TransformVectorNoScale(R.LocalDir).GetSafeNormal();
	const FVector Out = R.bExit ? Travel : -Travel;
	const float Rad = FMath::Max(R.Core * SizeScale * 2.f, 0.6f);
	BackerDisc.SetNum(FMath::Max(BackerDisc.Num(), Slot + 1));
	BackerRing.SetNum(FMath::Max(BackerRing.Num(), Slot + 1));
	auto Put = [&](TObjectPtr<UStaticMeshComponent>& Comp, UStaticMesh* M, UMaterialInstanceDynamic* Mid, const FVector& At, float Scale, bool bOn)
	{
		if (!M) { if (Comp) { Comp->SetVisibility(false); } return; }
		if (!Comp)
		{
			Comp = NewObject<UStaticMeshComponent>(GetOwner());
			Comp->SetStaticMesh(M);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetMaterial(0, Mid);
			Comp->RegisterComponent();
		}
		Comp->AttachToComponent(Mesh, FAttachmentTransformRules::KeepWorldTransform, R.Bone);
		Comp->SetWorldLocationAndRotation(At, FRotationMatrix::MakeFromZ(Out).ToQuat());
		Comp->SetWorldScale3D(FVector(Scale / 50.f, Scale / 50.f, 1.f));
		Comp->SetVisibility(bOn && bBackersVisible);
	};
	Put(BackerDisc[Slot], DiscM, Gore->BackerDiscMid(), P - Out * 1.5f, Rad, true);
	Put(BackerRing[Slot], Gore->BackerRingMesh(), Gore->BackerRingMid(), P - Out * 1.6f, Rad, R.bExit);
}

bool URollWoundBuffer::LatestWound(USkeletalMeshComponent* Mesh, bool bWantExit, FVector& OutPos, FVector& OutOut) const
{
	for (int32 I = Wounds.Num() - 1; I >= 0; --I)
	{
		const FRollWoundRec& W = Wounds[I];
		if (W.bExit != bWantExit) { continue; }
		const int32 B = Mesh->GetBoneIndex(W.Bone);
		if (B == INDEX_NONE) { continue; }
		const FTransform T = Mesh->GetBoneTransform(B);
		OutPos = T.TransformPosition(W.LocalPos);
		const FVector Travel = T.TransformVectorNoScale(W.LocalDir).GetSafeNormal();
		OutOut = W.bExit ? Travel : -Travel;
		return true;
	}
	return false;
}

void URollWoundBuffer::SetBackersVisible(bool bVisible)
{
	bBackersVisible = bVisible;
	for (int32 I = 0; I < BackerDisc.Num(); ++I)
	{
		const bool bHas = Wounds.IsValidIndex(I);
		if (BackerDisc[I]) { BackerDisc[I]->SetVisibility(bVisible && bHas); }
		if (BackerRing[I]) { BackerRing[I]->SetVisibility(bVisible && bHas && Wounds[I].bExit); }
	}
}

void URollWoundBuffer::AddSkin(const TArray<UMaterialInstanceDynamic*>& Mids)
{
	for (UMaterialInstanceDynamic* M : Mids) { if (M) { Skin.AddUnique(M); } }
}

float URollWoundBuffer::BleedRate() const
{
	const float Real = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.f;
	float Rate = 0.f;
	for (const FRollWoundRec& W : Wounds) { Rate += (W.bExit ? 1.0f : 0.35f) * W.Bleed * FMath::Exp(-(Real - W.BornReal) / 30.f); }
	return Rate;
}

void URollWoundBuffer::ExitBones(TArray<FName>& Out, int32 Max) const
{
	for (int32 I = Wounds.Num() - 1; I >= 0 && Out.Num() < Max; --I) { if (Wounds[I].bExit) { Out.AddUnique(Wounds[I].Bone); } }
}

void URollWoundBuffer::Push(USkeletalMeshComponent* Mesh, float Now, float RealNow)
{
	if (Skin.Num() == 0) { return; }
	const FWoundNames& N = Names();
	for (int32 I = 0; I < 8; ++I)
	{
		FLinearColor W(0.f, 0.f, 0.f, 0.f), D(0.f, 0.f, 0.f, 0.f), Q(0.f, 0.f, 0.f, 0.f);
		if (Wounds.IsValidIndex(I))
		{
			const FRollWoundRec& R = Wounds[I];
			const int32 B = Mesh->GetBoneIndex(R.Bone);
			if (B != INDEX_NONE)
			{
				const FTransform T = Mesh->GetBoneTransform(B);
				const FVector P = T.TransformPosition(R.LocalPos);
				const FVector Dir = T.TransformVectorNoScale(R.LocalDir).GetSafeNormal();
				W = FLinearColor(float(P.X), float(P.Y), float(P.Z), R.Radius * SizeScale);   // Q.w = the hole's own radius
				D = FLinearColor(float(Dir.X), float(Dir.Y), float(Dir.Z), R.Depth * SizeScale);
				// Q.y is REAL seconds since the wound: the bloom and the runs must be seen to spread under the kill-cam's slow-mo.
				Q = FLinearColor(R.bExit ? 1.f : 0.f, FMath::Max(RealNow - R.BornReal, 0.f), R.Ragged, R.Core * SizeScale);
			}
		}
		for (UMaterialInstanceDynamic* M : Skin)
		{
			M->SetVectorParameterValue(N.W[I], W);
			M->SetVectorParameterValue(N.D[I], D);
			M->SetVectorParameterValue(N.Q[I], Q);
		}
	}
	(void)Now;
}

// gore5: blood that runs down the body. From each wound 1-3 beads every 2-4 s slide down the SURFACE (each step re-seated on the nearest physics-body point,
// the way gravity projects onto the tangent plane), 3 cm/s, leave a 4 cm dark-edged glossy streak decal every 4 cm (20 per body, oldest recycled), and let go
// at the lowest point as a droplet that falls and splats. Real time: they must be seen under the kill-cam's slow-mo.
namespace
{
	TAutoConsoleVariable<float> CvRunLift(TEXT("roll.RunLift"), 2.5f, TEXT("Blood runs: cm the streak decals stand off the physics-body surface (the cloth's thickness)."));
	TAutoConsoleVariable<float> CvRunMax(TEXT("roll.RunMax"), 5.f, TEXT("Blood runs: cm a rivulet runs before it lets go as a drip (4-8)."));
	TAutoConsoleVariable<float> CvRunSpeed(TEXT("roll.RunSpeed"), 3.f, TEXT("Blood runs: cm per real second down the body."));
}

int32 URollWoundBuffer::PlaceStreak(USkeletalMeshComponent* Mesh, FName Bone, const FVector& P, const FVector& N, const FVector& T, float RealNow, float Seed, float S0, float Run)
{
	if (!Mesh || !GetOwner()) { return INDEX_NONE; }
	if (!StreakPlane) { StreakPlane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")); }
	if (!StreakMat) { StreakMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollStreak.M_RollStreak"), nullptr, LOAD_NoWarn | LOAD_Quiet); }
	if (!StreakPlane || !StreakMat) { return INDEX_NONE; }
	constexpr int32 StreakCap = 20;
	int32 Slot = INDEX_NONE;
	if (StreakComp.Num() < StreakCap)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(GetOwner());
		C->SetStaticMesh(StreakPlane);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(StreakMat, GetOwner());
		C->SetMaterial(0, M);
		C->RegisterComponent();
		StreakComp.Add(C); StreakMid.Add(M); StreakBorn.Add(RealNow);
		Slot = StreakComp.Num() - 1;
	}
	else
	{
		Slot = 0;
		for (int32 I = 1; I < StreakBorn.Num(); ++I) { if (StreakBorn[I] < StreakBorn[Slot]) { Slot = I; } }
	}
	UStaticMeshComponent* C = StreakComp[Slot];
	C->AttachToComponent(Mesh, FAttachmentTransformRules::KeepWorldTransform, Bone);
	C->SetWorldLocationAndRotation(P + N * CvRunLift.GetValueOnGameThread(), FRotationMatrix::MakeFromXZ(T, N).ToQuat());
	C->SetWorldScale3D(FVector(0.075f, 0.03f, 1.f));   // gore6: a 7.5 x 2 cm strip; the material draws a tapered, wobbling ribbon in it (0.6-1.0 cm wide at the top of a run, 0.2 at the foot)
	C->SetVisibility(true);
	StreakMid[Slot]->SetScalarParameterValue(TEXT("Seed"), Seed + float(Slot) * 1.37f);
	StreakMid[Slot]->SetScalarParameterValue(TEXT("Run"), Run);   // constant along one run, so the segments' wobble and width chain
	StreakMid[Slot]->SetScalarParameterValue(TEXT("S0"), S0);     // cm of run before this strip's start
	StreakMid[Slot]->SetScalarParameterValue(TEXT("Age"), 0.f);
	StreakMid[Slot]->SetScalarParameterValue(TEXT("Head"), 0.f);
	StreakBorn[Slot] = RealNow;
	return Slot;
}

void URollWoundBuffer::TickDrips(USkeletalMeshComponent* Mesh, float RealNow)
{
	UWorld* World = GetWorld();
	ARollGore* Gore = ARollGore::Get(World);
	if (!Gore || GoreScale() <= 0.f) { return; }
	const float RealDt = FMath::Clamp(World->DeltaRealTimeSeconds, 0.f, 0.1f);
	DripClock.SetNumZeroed(Wounds.Num());
	static float LastRunLog = 0.f;
	if (RealNow - LastRunLog > 4.f && Runs.Num() > 0) { LastRunLog = RealNow; UE_LOG(LogTheRange, Display, TEXT("ROLL runs: %d alive on %s, %d streak strips, lift %.1f cm"), Runs.Num(), *GetOwner()->GetName(), StreakComp.Num(), CvRunLift.GetValueOnGameThread()); }
	// Spawn: each wound, every 2-4 s (slower as it clots), 1-3 beads from just under the hole; at most six alive per body.
	for (int32 I = 0; I < Wounds.Num(); ++I)
	{
		const FRollWoundRec& W = Wounds[I];
		const float Age = RealNow - W.BornReal;
		if (Age < 2.5f || Age > 50.f || RealNow < DripClock[I] || Runs.Num() >= 3) { continue; }
		const int32 B = Mesh->GetBoneIndex(W.Bone);
		if (B == INDEX_NONE) { continue; }
		const FVector Wp = Mesh->GetBoneTransform(B).TransformPosition(W.LocalPos);
		const int32 N = 1;
		for (int32 K = 0; K < N && Runs.Num() < 3; ++K)
		{
			FClosestPointOnPhysicsAsset Cp;
			if (!Mesh->GetClosestPointOnPhysicsAsset(Wp + FVector(FMath::FRandRange(-1.5f, 1.5f), FMath::FRandRange(-1.5f, 1.5f), -2.5f), Cp, true)) { continue; }
			const int32 Cb = Mesh->GetBoneIndex(Cp.BoneName);
			if (Cb == INDEX_NONE) { continue; }
			const FTransform BT = Mesh->GetBoneTransform(Cb);
			FRollRun R;
			R.Bone = Cp.BoneName;
			R.LocalPos = BT.InverseTransformPosition(Cp.ClosestWorldPosition);
			R.LocalN = BT.InverseTransformVectorNoScale(Cp.Normal.GetSafeNormal());
			R.Dist = 2.5f;
			R.Seed = FMath::FRandRange(0.f, 50.f);
			Runs.Add(R);
		}
		DripClock[I] = RealNow + FMath::FRandRange(2.f, 4.f) * (1.f + Age / 40.f);
	}
	// Step.
	const float Speed = CvRunSpeed.GetValueOnGameThread();
	for (int32 K = Runs.Num() - 1; K >= 0; --K)
	{
		FRollRun& R = Runs[K];
		int32 B = Mesh->GetBoneIndex(R.Bone);
		if (B == INDEX_NONE) { Runs.RemoveAtSwap(K); continue; }
		FTransform BT = Mesh->GetBoneTransform(B);
		FVector P = BT.TransformPosition(R.LocalPos);
		FVector N = BT.TransformVectorNoScale(R.LocalN).GetSafeNormal();
		float Move = Speed * RealDt;
		bool bFall = false;
		while (Move > 0.001f && !bFall)
		{
			const float S = FMath::Min(Move, 1.f);
			Move -= S;
			const FVector G(0.0, 0.0, -1.0);
			FVector Tn = G - N * FVector::DotProduct(G, N);
			const float TL = float(Tn.Size());
			if (TL < 0.22f || R.Travelled > CvRunMax.GetValueOnGameThread()) { bFall = true; break; }   // the lowest point: an underside, or a long way down
			Tn /= TL;
			Tn = Tn.RotateAngleAxis(4.f * FMath::Sin(R.Travelled * 0.16f + R.Seed), N);   // a rivulet wanders
			const float Step = S * (0.4f + 0.6f * TL);
			P += Tn * Step;
			R.Travelled += Step;
			R.Dist += Step;
			FClosestPointOnPhysicsAsset Cp;
			if (Mesh->GetClosestPointOnPhysicsAsset(P, Cp, true)) { P = Cp.ClosestWorldPosition; N = Cp.Normal.GetSafeNormal(); R.Bone = Cp.BoneName; }
			if (R.Dist >= 4.f)
			{
				R.Dist = 0.f;
				const int32 Sl = PlaceStreak(Mesh, R.Bone, P - Tn * 2.f, N, Tn, RealNow, R.Seed, R.Travelled - 5.75f, R.Seed);
				if (Sl != INDEX_NONE) { R.LastSlot = Sl; R.LastBorn = RealNow; }
			}
		}
		B = Mesh->GetBoneIndex(R.Bone);
		if (B != INDEX_NONE)
		{
			BT = Mesh->GetBoneTransform(B);
			R.LocalPos = BT.InverseTransformPosition(P);
			R.LocalN = BT.InverseTransformVectorNoScale(N);
		}
		if (bFall)
		{
			if (StreakBorn.IsValidIndex(R.LastSlot) && FMath::IsNearlyEqual(StreakBorn[R.LastSlot], R.LastBorn) && StreakMid[R.LastSlot]) { StreakMid[R.LastSlot]->SetScalarParameterValue(TEXT("Head"), 1.f); }   // a bead at the end
			Gore->Drip(P + N * 0.3f, FMath::FRandRange(0.4f, 0.7f));
			Runs.RemoveAtSwap(K);
		}
	}
	// The streaks dry.
	for (int32 I = 0; I < StreakMid.Num(); ++I)
	{
		const float A = RealNow - StreakBorn[I];
		if (A < 75.f && StreakMid[I]) { StreakMid[I]->SetScalarParameterValue(TEXT("Age"), A); }
	}
}

void URollWoundBuffer::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	ARollOpp* Opp = Cast<ARollOpp>(GetOwner());
	USkeletalMeshComponent* Mesh = Opp ? Opp->GetMesh() : nullptr;
	if (!Mesh || Wounds.Num() == 0) { SetComponentTickEnabled(false); return; }
	const float Now = GetWorld()->GetTimeSeconds();
	const float Real = GetWorld()->GetRealTimeSeconds();
	Push(Mesh, Now, Real);
	TickDrips(Mesh, Real);
	// A body that has lain still long enough for the gloss to dry stops costing anything.
	if (Opp->IsDead() && !Mesh->IsAnyRigidBodyAwake())
	{
		bool bFresh = false;
		for (const FRollWoundRec& W : Wounds) { if (Real - W.BornReal < 60.f) { bFresh = true; break; } }
		if (!bFresh) { SetComponentTickEnabled(false); }
	}
}

// ---------------------------------------------------------------- the pools

ARollGore::ARollGore()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Rand.Initialize(4242);
}

ARollGore* ARollGore::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<ARollGore> It(World); It; ++It) { return *It; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARollGore* G = World->SpawnActor<ARollGore>(ARollGore::StaticClass(), FTransform::Identity, Params);
	if (G) { G->Setup(); }
	return G;
}

void ARollGore::Setup()
{
	Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInterface* BloodMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Blood.M_KotH_Blood"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* FleshMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Flesh.M_KotH_Flesh"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* XrayMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Mist.M_KotH_Mist"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Toon = TheRangeSurfaceMaterial(Basic);
	auto Paint = [this](UMaterialInterface* Parent, UMaterialInterface* Fallback, const FLinearColor& C) -> UMaterialInstanceDynamic*
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Parent ? Parent : Fallback, this);
		M->SetVectorParameterValue(TEXT("Color"), C);
		M->SetVectorParameterValue(TEXT("BaseColor"), C);
		return M;
	};
	BloodMid = Paint(BloodMat, Toon, FLinearColor(0.25f, 0.02f, 0.02f));   // gore6: dark (the material's thin end is (0.25,0.02,0.02) too); a tight highlight only
	// gore6: M_KotH_Flesh takes Color / Roughness / RimAmt / RimColor. Tissue: dark red-brown, wet (0.15), a subsurface-ish rim toward (0.6,0.15,0.1).
	auto Gloss = [](UMaterialInstanceDynamic* M, float Rough, float Rim)
	{
		if (!M) { return; }
		M->SetScalarParameterValue(TEXT("Roughness"), Rough);
		M->SetScalarParameterValue(TEXT("RimAmt"), Rim);
		M->SetVectorParameterValue(TEXT("RimColor"), FLinearColor(0.2f, 0.035f, 0.028f));   // gore7: v6's (0.6,0.15,0.1) rim was the orange
	};
	FleshMid = Paint(FleshMat, Toon, FLinearColor(0.04f, 0.006f, 0.005f));   // v6 frame 1: (0.3,0.08,0.06) read as orange plastic under the warm lamps
	Gloss(FleshMid, 0.42f, 0.12f);   // gore7 frame 1: 0.15 rough + 0.4 rim read as glossy red candy; dark wet meat is a broad sheen
	BoneMid = Paint(FleshMat, Toon, FLinearColor(0.74f, 0.66f, 0.45f));   // pale, slightly yellow, a broken edge: rough, no rim
	Gloss(BoneMid, 0.5f, 0.f);
	DiscMid = Paint(FleshMat, Toon, FLinearColor(0.08f, 0.01f, 0.01f));   // the cavity backer behind a hole
	Gloss(DiscMid, 0.3f, 0.f);
	RingMid = Paint(FleshMat, Toon, FLinearColor(0.16f, 0.03f, 0.024f));    // torn tissue round an exit
	Gloss(RingMid, 0.25f, 0.f);
	if (XrayMat)
	{
		MistMid = UMaterialInstanceDynamic::Create(XrayMat, this);
		MistMid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.3f, 0.02f, 0.02f));
		MistMid->SetScalarParameterValue(TEXT("Opacity"), 0.6f);   // gore5: darker and denser; the old puffs carry Peak 0.45 so they stay as they were
		MistMid->SetVectorParameterValue(TEXT("Edge"), FLinearColor(0.26f, 0.016f, 0.016f));
		CardMid = UMaterialInstanceDynamic::Create(XrayMat, this);   // exit streaks: a tapering card along the jet
		CardMid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.006f, 0.01f));
		CardMid->SetVectorParameterValue(TEXT("Edge"), FLinearColor(0.2f, 0.006f, 0.01f));
		CardMid->SetScalarParameterValue(TEXT("Streak"), 1.f);
		CardMid->SetScalarParameterValue(TEXT("Opacity"), 0.55f);
		TrailMid = UMaterialInstanceDynamic::Create(XrayMat, this);   // the streak behind a fast droplet
		TrailMid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.35f, 0.012f, 0.014f));
		TrailMid->SetVectorParameterValue(TEXT("Edge"), FLinearColor(0.35f, 0.012f, 0.014f));
		TrailMid->SetScalarParameterValue(TEXT("Streak"), 1.f);
		TrailMid->SetScalarParameterValue(TEXT("Opacity"), 0.7f);
	}
	else { MistMid = Paint(nullptr, Toon, FLinearColor(0.2f, 0.01f, 0.01f)); }

	auto MakeIsm = [this](const TCHAR* Name, UMaterialInterface* Mat, int32 Count, TArray<FTransform>& Xf, UStaticMesh* Mesh, int32 CustomFloats) -> UInstancedStaticMeshComponent*
	{
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, Name);
		C->SetStaticMesh(Mesh);
		C->NumCustomDataFloats = CustomFloats;
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetMaterial(0, Mat);
		C->SetupAttachment(GetRootComponent());
		C->RegisterComponent();
		const FTransform Hidden(FQuat::Identity, FVector(0.0, 0.0, -100000.0), FVector(0.001));
		Xf.Init(Hidden, Count);
		for (int32 I = 0; I < Count; ++I) { C->AddInstance(Hidden, true); }
		return C;
	};
	PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	Teardrop = BuildTeardrop(this, BloodMat ? BloodMat : Basic.Get());
	TrailXf.SetNum(DropPool);
	{
		UStaticMesh* DropMesh = Teardrop ? Teardrop.Get() : Sphere.Get();   // the old sphere only if the teardrop failed to build
		if (DropMesh) { Drops = MakeIsm(TEXT("Drops"), BloodMid, DropPool, DropXf, DropMesh, 2); }
		if (PlaneMesh)
		{
			Puffs = MakeIsm(TEXT("Puffs"), MistMid, PuffPool, PuffXf, PlaneMesh, 2);
			Cards = MakeIsm(TEXT("MistCards"), CardMid ? CardMid.Get() : MistMid.Get(), CardPool, CardXf, PlaneMesh, 2);
			if (TrailMid) { Trails = MakeIsm(TEXT("Trails"), TrailMid, DropPool, TrailXf, PlaneMesh, 2); }
		}
	}
	DropState.SetNum(DropPool);
	PuffState.SetNum(PuffPool);
	CardState.SetNum(CardPool);

	// gore6: six tissue lumps (low-poly icospheres displaced by 3-octave noise, one end pinched) and four sharp bone shards (flat-shaded). Built 10 units across, scaled when thrown.
	for (int32 S = 0; S < 6; ++S)
	{
		if (UStaticMesh* M = BuildLump(this, FleshMat ? FleshMat : Basic.Get(), 11 + S * 5, false)) { ChunkMeshes.Add(M); }
	}
	for (int32 S = 0; S < 4; ++S)
	{
		if (UStaticMesh* M = BuildLump(this, FleshMat ? FleshMat : Basic.Get(), 101 + S * 9, true)) { ChunkMeshesBone.Add(M); }
	}
	DiscMesh = BuildDisc(this, FleshMat ? FleshMat : Basic.Get(), 0.f, 1.f, 3, 0.05f);
	RingMesh = BuildDisc(this, FleshMat ? FleshMat : Basic.Get(), 0.4f, 1.1f, 7, 0.1f);
	UE_LOG(LogTheRange, Display, TEXT("ROLL gore: pools ready (teardrop %s, mist cards %s, blood %s, flesh %s, mist %s, %d lumps, %d shards, backers %s)"), Teardrop ? TEXT("ok") : TEXT("FAILED (sphere)"), PlaneMesh ? TEXT("planes") : TEXT("none"), BloodMat ? TEXT("M_KotH_Blood") : TEXT("toon fallback"), FleshMat ? TEXT("M_KotH_Flesh") : TEXT("toon fallback"), XrayMat ? TEXT("xray") : TEXT("toon fallback"), ChunkMeshes.Num(), ChunkMeshesBone.Num(), DiscMesh && RingMesh ? TEXT("ok") : TEXT("FAILED"));
}

void ARollGore::Emit(const FVector& P, const FVector& V, float SizeCm, float Life, bool bTrace, float Drag, float SplatK)
{
	if (DropState.Num() == 0) { return; }
	const int32 Limit = FMath::Clamp(Cap(DropPool), 4, DropState.Num());
	DropNext %= Limit;
	const int32 Slot = DropNext;
	FDrop& D = DropState[DropNext];
	DropNext = (DropNext + 1) % Limit;
	if (!D.bLive) { ++DropsLive; }
	if (Drops) { Drops->SetCustomDataValue(Slot, 0, FMath::Pow(Rand.FRand(), 2.2f) * 0.85f, false); Drops->SetCustomDataValue(Slot, 1, 1.f, false); }   // thick to thin blood, per droplet; tail stretch set per tick
	D.P = P; D.V = V; D.Age = 0.f; D.Life = Life; D.Size = SizeCm; D.bLive = true; D.bTrace = bTrace; D.Drag = Drag; D.SplatK = SplatK;
	bDropsDirty = true;
	++NDrops;
}

// Spatter, not grapes (gore6): log-normal, median 3 mm, 1.5-6 mm head. Rel scales the whole distribution (organ bursts run a little coarser).
// The odd heavy bead among the fine ones (8 %) is 4.5-8 mm at most.
float ARollGore::DropSizeCm(float Rel)
{
	const float G = FMath::Sqrt(-2.f * FMath::Loge(FMath::Max(Rand.FRand(), 1e-4f))) * FMath::Cos(2.f * UE_PI * Rand.FRand());
	const float Mm = FMath::Exp(FMath::Loge(3.0f) + 0.35f * G) * FMath::Clamp(Rel, 0.6f, 1.4f);
	if (Rand.FRand() < 0.08f) { return FMath::Clamp(Mm * Rand.FRandRange(1.6f, 2.4f), 4.5f, 8.f) * 0.1f; }
	return FMath::Clamp(Mm, 1.5f, 6.f) * 0.1f;
}

void ARollGore::Spatter(const FVector& At, const FVector& Dir, float Scale)
{
	const float Amount = GoreScale() * Scale;
	if (Amount <= 0.f) { return; }
	// gore5: an entry through cloth is a faint back-spatter MIST and a handful of tiny beads (<= 6); the teardrop jet belongs to the exit.
	const int32 N = FMath::Clamp(FMath::RoundToInt(Rand.FRandRange(3.f, 6.f) * FMath::Min(Amount, 1.f)), 1, 6);
	const FVector Back = -Dir.GetSafeNormal();
	for (int32 I = 0; I < N; ++I)
	{
		const FVector V = FMath::VRandCone(Back, FMath::DegreesToRadians(Rand.FRandRange(15.f, 40.f))) * Rand.FRandRange(150.f, 450.f);
		Emit(At + Back * 0.4f, V, DropSizeCm() * 0.55f, Rand.FRandRange(0.4f, 0.7f), false);
	}
	MistBurst(At + Back * 0.6f, Back, Rand.RandRange(5, 8), 400.f, 800.f, Rand.FRandRange(4.f, 7.f), 0.3f, 35.f);
}

void ARollGore::ExitJet(const FVector& At, const FVector& Dir, float DiameterCm, bool bBone, float Scale, AActor* Ignore)
{
	const float Amount = GoreScale() * Scale;
	if (Amount <= 0.f) { return; }
	const FVector D = Dir.GetSafeNormal();
	const int32 N = FMath::Max(1, FMath::RoundToInt(Rand.FRandRange(120.f, 200.f) * Amount * GoreCap()));
	for (int32 I = 0; I < N; ++I)
	{
		const bool bFast = Rand.FRand() < 0.08f;
		const float Cone = bFast ? 35.f : Rand.FRandRange(5.f, 18.f);
		const FVector V = FMath::VRandCone(D, FMath::DegreesToRadians(Cone)) * (bFast ? Rand.FRandRange(1600.f, 2200.f) : Rand.FRandRange(600.f, 1500.f));
		Emit(At + D * 0.5f, V, DropSizeCm(), Rand.FRandRange(0.8f, 1.1f), true);
	}
	// A few heavy drops: 4.5-8 mm (gore6; were 8-16), slow, they arc out and land as big splats.
	const int32 NHeavy = FMath::Max(1, FMath::RoundToInt(Rand.FRandRange(4.f, 8.f) * Amount * GoreCap()));
	for (int32 I = 0; I < NHeavy; ++I)
	{
		const FVector V = FMath::VRandCone(D + FVector(0.0, 0.0, 0.25), FMath::DegreesToRadians(24.f)) * Rand.FRandRange(350.f, 800.f);
		Emit(At + D * 0.8f, V, Rand.FRandRange(0.45f, 0.8f), Rand.FRandRange(1.3f, 1.8f), true, 0.25f, 2.2f);
	}
	const float SizeK = FMath::Clamp(DiameterCm / 5.f, 0.6f, 1.6f);
	const int32 NC = FMath::Max(1, FMath::RoundToInt(Rand.FRandRange(3.f, 10.f) * SizeK * Amount * GoreCap()));
	for (int32 I = 0; I < NC; ++I)
	{
		const bool bShard = bBone && I < 3;
		LaunchChunk(At + D * 1.f, FMath::VRandCone(D, FMath::DegreesToRadians(30.f)) * Rand.FRandRange(200.f, 700.f), Rand.FRandRange(1.f, 4.f) * SizeK, bShard);
	}
	MistBurst(At + D * 1.5f, D, Rand.RandRange(6, 9), 300.f, 700.f, Rand.FRandRange(6.f, 9.f), 0.4f, 28.f);   // gore5: bigger than the entry's, 0.4 s
	MistStreaks(At, D, FMath::Max(1, FMath::RoundToInt(Rand.FRandRange(6.f, 10.f) * FMath::Min(Amount, 1.5f))));
	// The splat on whatever the jet reaches within 2 m.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RollGoreSplat), false, Ignore);
	FHitResult H;
	if (GetWorld()->LineTraceSingleByChannel(H, At + D * 3.f, At + D * 200.f, ECC_Visibility, Params) && !Cast<ARollOpp>(H.GetActor()))
	{
		if (ARollOpp::SpawnBlood(GetWorld(), H.ImpactPoint, H.ImpactNormal, Rand.FRandRange(15.f, 40.f) * FMath::Min(Amount, 1.5f), Cube, Basic)) { ++NDecals; }
	}
}

void ARollGore::Drip(const FVector& At, float SizeCm)
{
	if (GoreScale() <= 0.f) { return; }
	Emit(At, FVector(Rand.FRandRange(-8.f, 8.f), Rand.FRandRange(-8.f, 8.f), -10.f), SizeCm, 1.6f, true, 0.1f, 1.4f);
}

void ARollGore::Burst(const FVector& At, const FVector& V, int32 N, float SizeCm, float Speed)
{
	const float Amount = GoreScale();
	if (Amount <= 0.f) { return; }
	const int32 Count = FMath::Max(1, FMath::RoundToInt(float(N) * Amount * GoreCap()));
	const FVector Axis = V.GetSafeNormal();
	for (int32 I = 0; I < Count; ++I)
	{
		Emit(At, FMath::VRandCone(Axis, FMath::DegreesToRadians(55.f)) * Speed * Rand.FRandRange(0.4f, 1.3f), DropSizeCm(SizeCm / 1.2f), Rand.FRandRange(0.5f, 0.9f), false);
	}
}

void ARollGore::Chunks(const FVector& At, const FVector& Dir, int32 N, float SizeCm, float Speed, bool bBone)
{
	if (GoreScale() <= 0.f) { return; }
	const int32 Count = FMath::Max(1, FMath::RoundToInt(float(N) * GoreCap()));
	for (int32 I = 0; I < Count; ++I)
	{
		LaunchChunk(At, FMath::VRandCone(Dir.GetSafeNormal(), FMath::DegreesToRadians(40.f)) * Speed * Rand.FRandRange(0.5f, 1.2f), SizeCm * Rand.FRandRange(0.6f, 1.2f), bBone);
	}
}

UStaticMeshComponent* ARollGore::NextChunk()
{
	const int32 Limit = Cap(60);
	if (ChunkPool.Num() < Limit)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(ChunkMeshes[Rand.RandRange(0, ChunkMeshes.Num() - 1)]);
		C->SetCastShadow(false);
		C->SetCollisionProfileName(TEXT("PhysicsActor"));
		C->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);   // the kill-cam's eye and the droplets' traces pass through chunks
		C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		C->SetupAttachment(GetRootComponent());
		C->SetAbsolute(true, true, true);
		C->RegisterComponent();
		ChunkPool.Add(C);
		ChunkBorn.Add(0.f);
		ChunkSim.Add(false);
		ChunkBoneFlag.Add(false);
		return C;
	}
	// Full: the oldest goes again.
	int32 Oldest = 0;
	for (int32 I = 1; I < ChunkPool.Num(); ++I) { if (ChunkBorn[I] < ChunkBorn[Oldest]) { Oldest = I; } }
	return ChunkPool[Oldest];
}

void ARollGore::LaunchChunk(const FVector& At, const FVector& V, float SizeCm, bool bBone)
{
	if (ChunkMeshes.Num() == 0) { return; }
	UStaticMeshComponent* C = NextChunk();
	const int32 Idx = ChunkPool.IndexOfByKey(C);
	if (!C || Idx == INDEX_NONE) { return; }
	C->SetSimulatePhysics(false);
	const TArray<TObjectPtr<UStaticMesh>>& Pick = (bBone && ChunkMeshesBone.Num() > 0) ? ChunkMeshesBone : ChunkMeshes;
	C->SetStaticMesh(Pick[Rand.RandRange(0, Pick.Num() - 1)]);
	C->SetMaterial(0, bBone ? BoneMid.Get() : FleshMid.Get());
	{
		// gore6: lumps 1-3 cm across (the mesh is 10 units), each a little squashed a different way; bone a splinter, longer than wide.
		const float Dia = bBone ? FMath::Clamp(SizeCm * Rand.FRandRange(0.7f, 1.1f), 1.f, 2.4f) : FMath::Clamp(SizeCm * Rand.FRandRange(0.7f, 1.1f), 1.f, 3.f);
		const FVector Sh = bBone ? FVector(Rand.FRandRange(1.0f, 1.5f), Rand.FRandRange(0.4f, 0.7f), Rand.FRandRange(0.3f, 0.5f))
		                         : FVector(Rand.FRandRange(0.85f, 1.25f), Rand.FRandRange(0.75f, 1.1f), Rand.FRandRange(0.6f, 0.95f));
		C->SetWorldScale3D(Sh * (Dia / 10.f));
	}
	C->SetWorldLocationAndRotation(At, FRotator(Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f), Rand.FRandRange(0.f, 360.f)), false, nullptr, ETeleportType::TeleportPhysics);
	C->SetVisibility(true);
	C->SetSimulatePhysics(true);
	C->SetMassOverrideInKg(NAME_None, 0.02f, true);
	C->SetLinearDamping(0.6f);
	C->SetAngularDamping(1.2f);
	C->SetPhysicsLinearVelocity(V);
	C->SetPhysicsAngularVelocityInDegrees(FVector(Rand.FRandRange(-720.f, 720.f), Rand.FRandRange(-720.f, 720.f), Rand.FRandRange(-720.f, 720.f)));
	ChunkBorn[Idx] = GetWorld()->GetTimeSeconds();
	ChunkSim[Idx] = true;
	ChunkBoneFlag[Idx] = bBone;
	++NChunks;
}

void ARollGore::CapVisible(int32 KeepChunks, int32 KeepBone)
{
	TArray<int32> Vis;
	for (int32 I = 0; I < ChunkPool.Num(); ++I) { if (ChunkPool[I] && ChunkPool[I]->IsVisible()) { Vis.Add(I); } }
	Vis.Sort([this](int32 A, int32 B) { return ChunkBorn[A] > ChunkBorn[B]; });   // newest first
	int32 Kept = 0, KeptBone = 0;
	for (int32 I : Vis)
	{
		const bool bBone = ChunkBoneFlag[I];
		if (Kept >= KeepChunks || (bBone && KeptBone >= KeepBone))
		{
			ChunkPool[I]->SetSimulatePhysics(false);
			ChunkPool[I]->SetVisibility(false);
			ChunkSim[I] = false;
		}
		else { ++Kept; if (bBone) { ++KeptBone; } }
	}
}

void ARollGore::MistStreaks(const FVector& At, const FVector& Dir, int32 N)
{
	if (CardState.Num() == 0 || GoreScale() <= 0.f) { return; }
	const int32 Limit = FMath::Clamp(Cap(CardPool), 2, CardState.Num());
	for (int32 K = 0; K < N; ++K)
	{
		CardNext %= Limit;
		FStreak& S = CardState[CardNext];
		CardNext = (CardNext + 1) % Limit;
		if (!S.bLive) { ++CardsLive; }
		S.P = At + Dir * 1.f; S.V = FMath::VRandCone(Dir, FMath::DegreesToRadians(14.f)) * Rand.FRandRange(500.f, 1100.f);
		S.Age = 0.f; S.Life = 0.4f; S.Len = Rand.FRandRange(8.f, 22.f); S.Roll = Rand.FRandRange(0.f, UE_PI); S.bLive = true;
		bCardsDirty = true;
	}
}

void ARollGore::Mist(const FVector& At, float RadiusCm, float Opacity)
{
	(void)Opacity;
	if (PuffState.Num() == 0 || GoreScale() <= 0.f) { return; }
	const int32 Limit = FMath::Clamp(Cap(PuffPool), 6, PuffState.Num());
	// One puff = 3-6 overlapping soft cards, randomly rolled, that drift apart as they age.
	const int32 N = Rand.RandRange(3, 6);
	for (int32 K = 0; K < N; ++K)
	{
		PuffNext %= Limit;
		FPuff& P = PuffState[PuffNext];
		const int32 Slot = PuffNext;
		PuffNext = (PuffNext + 1) % Limit;
		if (!P.bLive) { ++PuffsLive; }
		P.P = At + FMath::VRand() * RadiusCm * 0.25f;
		P.V = FMath::VRand() * Rand.FRandRange(20.f, 55.f);
		P.Age = 0.f; P.Life = Rand.FRandRange(0.7f, 1.0f);
		P.R0 = RadiusCm * Rand.FRandRange(0.35f, 0.6f); P.R1 = RadiusCm * Rand.FRandRange(0.8f, 1.2f);
		P.Roll = Rand.FRandRange(0.f, 2.f * UE_PI); P.Spin = Rand.FRandRange(-1.2f, 1.2f);
		P.Seed = Rand.FRandRange(0.f, 60.f);
		P.Peak = 0.45f; P.bReal = false;
		P.bLive = true;
		if (Puffs) { Puffs->SetCustomDataValue(Slot, 0, P.Seed, false); Puffs->SetCustomDataValue(Slot, 1, 0.f, false); }
	}
	bPuffsDirty = true;
	++NPuffs;
}

void ARollGore::MistBurst(const FVector& At, const FVector& Dir, int32 N, float SpeedLo, float SpeedHi, float RadiusCm, float LifeReal, float ConeDeg)
{
	if (PuffState.Num() == 0 || GoreScale() <= 0.f) { return; }
	const int32 Limit = FMath::Clamp(Cap(PuffPool), 6, PuffState.Num());
	const FVector Ax = Dir.GetSafeNormal();
	for (int32 K = 0; K < N; ++K)
	{
		PuffNext %= Limit;
		FPuff& P = PuffState[PuffNext];
		const int32 Slot = PuffNext;
		PuffNext = (PuffNext + 1) % Limit;
		if (!P.bLive) { ++PuffsLive; }
		P.P = At + FMath::VRand() * RadiusCm * 0.12f;
		P.V = FMath::VRandCone(Ax, FMath::DegreesToRadians(ConeDeg)) * Rand.FRandRange(SpeedLo, SpeedHi);
		P.Age = 0.f; P.Life = LifeReal * Rand.FRandRange(0.85f, 1.15f);
		P.R0 = RadiusCm * Rand.FRandRange(0.35f, 0.55f); P.R1 = RadiusCm * Rand.FRandRange(0.9f, 1.3f);
		P.Roll = Rand.FRandRange(0.f, 2.f * UE_PI); P.Spin = Rand.FRandRange(-2.f, 2.f);
		P.Seed = Rand.FRandRange(0.f, 60.f);
		P.Peak = 1.f; P.bReal = true;
		P.bLive = true;
		if (Puffs) { Puffs->SetCustomDataValue(Slot, 0, P.Seed, false); Puffs->SetCustomDataValue(Slot, 1, 0.f, false); }
	}
	bPuffsDirty = true;
	++NPuffs;
}

void ARollGore::Tick(float Dt)
{
	Super::Tick(Dt);
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();
	const float RealDt = FMath::Clamp(World->DeltaRealTimeSeconds, 0.f, 0.1f);
	const FTransform Hidden(FQuat::Identity, FVector(0.0, 0.0, -100000.0), FVector(0.001));
	if (APlayerController* Pc = World->GetFirstPlayerController()) { if (Pc->PlayerCameraManager) { CamLoc = Pc->PlayerCameraManager->GetCameraLocation(); } }
	// Cards face the camera: +Z of the plane toward the eye, then a roll of their own.
	auto Facing = [this](const FVector& P, float Roll) -> FQuat
	{
		return FRotationMatrix::MakeFromZ((CamLoc - P).GetSafeNormal()).ToQuat() * FQuat(FVector::UpVector, Roll);
	};
	if (Drops && (DropsLive > 0 || bDropsDirty))
	{
		const int32 Frame = int32(GFrameCounter);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(RollDrop), false);
		for (int32 I = 0; I < DropState.Num(); ++I)
		{
			FDrop& D = DropState[I];
			if (!D.bLive) { continue; }
			D.Age += Dt;
			if (D.Age >= D.Life) { D.bLive = false; --DropsLive; DropXf[I] = Hidden; TrailXf[I] = Hidden; continue; }
			D.V += FVector(0.0, 0.0, -980.0) * Dt;
			D.V *= FMath::Exp(-D.Drag * Dt);
			const FVector Prev = D.P;
			D.P += D.V * Dt;
			if (D.bTrace && ((I + Frame) % 6) == 0)
			{
				FHitResult H;
				if (World->LineTraceSingleByChannel(H, Prev, D.P + D.V.GetSafeNormal() * 4.f, ECC_Visibility, Params))
				{
					if (!Cast<ARollOpp>(H.GetActor()) && (D.SplatK > 1.f || FMath::FRand() < 0.45f))
					{
						// Splat size follows the drop and how hard it came in: a fast heavy drop leaves a big irregular one with satellites.
						const float Hard = FMath::Clamp(float(D.V.Size()) / 500.f, 0.5f, 2.f);
						if (ARollOpp::SpawnBlood(World, H.ImpactPoint, H.ImpactNormal, FMath::FRandRange(3.f, 8.f) * D.SplatK * Hard, Cube, Basic)) { ++NDecals; }
					}
					D.bLive = false; --DropsLive; DropXf[I] = Hidden; TrailXf[I] = Hidden;
					continue;
				}
			}
			const float Fade = FMath::Clamp((D.Life - D.Age) / (0.15f * D.Life), 0.f, 1.f);
			const float Sp = float(D.V.Size());
			// Teardrop: round head (Size cm across), tail 2.5 heads long at rest, up to 2 cm at 10 m/s (the material stretches only the tail).
			const float TailCm = FMath::Max(2.5f * D.Size, FMath::Lerp(2.5f * D.Size, 2.0f, FMath::Clamp(Sp / 1000.f, 0.f, 1.f)));
			const float Stretch = FMath::Clamp(TailCm / (2.5f * D.Size), 1.f, 12.f);
			const FQuat Q = Sp > 1.f ? FRotationMatrix::MakeFromZ(D.V).ToQuat() : FQuat::Identity;
			const float Wob = 0.85f + 0.3f * FMath::Frac(FMath::Sin(float(I) * 12.9898f) * 43758.5f);   // no two beads the same
			DropXf[I] = FTransform(Q, D.P, FVector(D.Size * Wob, D.Size * (2.f - Wob), D.Size) * (Fade / 100.f));
			if (Drops) { Drops->SetCustomDataValue(I, 1, Stretch, false); }
			// A thin streak card behind the fast ones (> 7 m/s), facing the camera.
			if (Trails && Sp > 700.f)
			{
				const FVector Dn = D.V / Sp;
				const float Len = FMath::Clamp(Sp * 0.0035f, 1.f, 4.f);
				TrailXf[I] = FTransform(FRotationMatrix::MakeFromXZ(Dn, (CamLoc - D.P).GetSafeNormal()).ToQuat(), D.P - Dn * (Len * 0.5f), FVector(Len, FMath::Max(D.Size * 1.1f, 0.25f), 1.f) * (Fade / 100.f));
			}
			else { TrailXf[I] = Hidden; }
		}
		Drops->BatchUpdateInstancesTransforms(0, DropXf, true, true, true);
		if (Trails) { Trails->BatchUpdateInstancesTransforms(0, TrailXf, true, true, true); }
		bDropsDirty = false;
	}
	if (Puffs && (PuffsLive > 0 || bPuffsDirty))
	{
		for (int32 I = 0; I < PuffState.Num(); ++I)
		{
			FPuff& P = PuffState[I];
			if (!P.bLive) { continue; }
				// gore5: a real-clock puff ages in REAL seconds (the slow-mo must not hold it for a minute) and moves at the world's pace or a tenth of real, whichever is more.
				const float AgeDt = P.bReal ? RealDt : Dt;
				const float MoveDt = P.bReal ? FMath::Max(Dt, RealDt * 0.1f) : Dt;
				P.Age += AgeDt;
				if (P.Age >= P.Life) { P.bLive = false; --PuffsLive; PuffXf[I] = Hidden; continue; }
				P.V *= FMath::Exp(-(P.bReal ? 3.f : 1.5f) * AgeDt);
				P.P += P.V * MoveDt;
				P.Roll += P.Spin * AgeDt;
				const float A = P.Age / P.Life;
				const float R = FMath::Lerp(P.R0, P.R1, FMath::Sqrt(A));
				const float Fade = P.bReal ? FMath::Min(1.f, A / 0.1f) * (1.f - A) : FMath::Min(1.f, A / 0.12f) * FMath::Square(1.f - A) * P.Peak;
			Puffs->SetCustomDataValue(I, 1, Fade, false);
			PuffXf[I] = FTransform(Facing(P.P, P.Roll), P.P, FVector(R * 2.2f / 100.f));
		}
		Puffs->BatchUpdateInstancesTransforms(0, PuffXf, true, true, true);
		bPuffsDirty = false;
	}
	if (Cards && (CardsLive > 0 || bCardsDirty))
	{
		for (int32 I = 0; I < CardState.Num(); ++I)
		{
			FStreak& S = CardState[I];
			if (!S.bLive) { continue; }
			S.Age += Dt;
			if (S.Age >= S.Life) { S.bLive = false; --CardsLive; CardXf[I] = Hidden; continue; }
			S.V *= FMath::Exp(-3.f * Dt);
			S.P += S.V * Dt;
			const float A = S.Age / S.Life;
			const float Grow = FMath::Clamp(A / 0.2f, 0.f, 1.f) * (1.f - FMath::Square(FMath::Max(A - 0.3f, 0.f) / 0.7f));
			const float L = S.Len * Grow;
			const FVector Dn = S.V.GetSafeNormal();
			CardXf[I] = FTransform(FRotationMatrix::MakeFromXZ(Dn, (CamLoc - S.P).GetSafeNormal()).ToQuat(), S.P + Dn * (L * 0.5f), FVector(FMath::Max(L, 0.1f), 1.4f, 1.f) / 100.f);   // a card L long, 14 mm wide, facing the camera
			if (Cards) { Cards->SetCustomDataValue(I, 1, 1.f - A, false); Cards->SetCustomDataValue(I, 0, float(I) * 3.1f, false); }
		}
		Cards->BatchUpdateInstancesTransforms(0, CardXf, true, true, true);
		bCardsDirty = false;
	}
	// gore6: chunks tumble, and stick where they land: once the body sleeps (or after eight seconds) physics goes off and they stay, static, until the pool needs them.
	for (int32 I = 0; I < ChunkPool.Num(); ++I)
	{
		if (!ChunkSim[I] || !ChunkPool[I]) { continue; }
		const bool bAsleep = Now - ChunkBorn[I] > 0.4f && !ChunkPool[I]->RigidBodyIsAwake();
		if (bAsleep || Now - ChunkBorn[I] > 8.f)
		{
			ChunkSim[I] = false;
			ChunkPool[I]->SetSimulatePhysics(false);
		}
	}
}

FString ARollGore::Summary() const
{
	return FString::Printf(TEXT("droplets %d chunks %d mist %d decals %d wounds %d (live drops %d, chunk pool %d)"), NDrops, NChunks, NPuffs, NDecals, GTotalWounds, DropsLive, ChunkPool.Num());
}

// ---------------------------------------------------------------- entry points

namespace RollGore
{
	void AddWound(ARollOpp* Opp, FName Bone, const FVector& LocalPos, const FVector& LocalDir, bool bExit, float DiameterCm, float Raggedness)
	{
		if (!Opp) { return; }
		URollWoundBuffer* Buf = Opp->GetWoundBuffer(true);
		Buf->Add(Bone, LocalPos, LocalDir, bExit, DiameterCm, Raggedness);
		// Sanity: where the wound sits against the body, and the numbers the WPO is given.
		USkeletalMeshComponent* Mesh = Opp->GetMesh();
		const int32 B = Mesh ? Mesh->GetBoneIndex(Bone) : INDEX_NONE;
		if (B != INDEX_NONE)
		{
			const FVector P = Mesh->GetBoneTransform(B).TransformPosition(LocalPos);
			FClosestPointOnPhysicsAsset Cp;
			const bool bFound = Mesh->GetClosestPointOnPhysicsAsset(P, Cp, true);
			const float Core = bExit ? FMath::Clamp(DiameterCm * 0.5f, 1.0f, 3.5f) : (DiameterCm >= 4.0f ? 0.4f : 0.5f);
			const float Depth = bExit ? FMath::Clamp(Core * 1.2f + 1.5f, 3.f, 4.5f) : (DiameterCm >= 4.0f ? 4.0f : 3.6f);
			UE_LOG(LogTheRange, Display, TEXT("ROLL wound: %s depth %.1f r %.2f %s outer %.1f (skin %s, %s %.1f cm off the physics body %s)"), *Bone.ToString(), Depth, Core, bExit ? TEXT("exit") : TEXT("entry"), bExit ? FMath::Clamp(Core * 2.2f, 3.0f, 5.5f) : FMath::Max(2.2f, Core * 2.5f),
				Buf->HasSkin() ? TEXT("wound skin") : TEXT("NO wound skin"), bFound ? TEXT("nearest") : TEXT("no"), bFound ? Cp.Distance : -1.f, bFound ? *Cp.BoneName.ToString() : TEXT("-"));
		}
	}

	int32 TotalWounds() { return GTotalWounds; }

	UMaterialInterface* FlatParent()
	{
		static IConsoleVariable* Toon = IConsoleManager::Get().FindConsoleVariable(TEXT("roll.Toon"));
		if (CvWounds.GetValueOnGameThread() == 0 || (Toon && Toon->GetInt() == 0)) { return nullptr; }
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollWoundFlat.M_RollWoundFlat"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	bool SkinFace(ARollOpp* Opp, USkeletalMeshComponent* Face)
	{
		if (!Opp || !Face || CvWounds.GetValueOnGameThread() == 0) { return false; }
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollWoundSkin.M_RollWoundSkin"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Parent) { return false; }
		TArray<UMaterialInstanceDynamic*> Mids;
		for (int32 Slot = 0; Slot < Face->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Src = Face->GetMaterial(Slot);
			if (!Src) { continue; }
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Guids;
			Src->GetAllTextureParameterInfo(Infos, Guids);
			UTexture* BC = nullptr; UTexture* N = nullptr; UTexture* S = nullptr;
			FString Seen;
			for (const FMaterialParameterInfo& Info : Infos)
			{
				UTexture* T = nullptr;
				if (!Src->GetTextureParameterValue(FHashedMaterialParameterInfo(Info.Name), T) || !T) { continue; }
				const FString Tn = T->GetName();
				Seen += FString::Printf(TEXT("%s=%s "), *Info.Name.ToString(), *Tn);
				if (!Tn.Contains(TEXT("Head"), ESearchCase::IgnoreCase)) { continue; }   // T_Head_<LOD>_BC_VT / _N_VT / _SRMF_VT; eyes, teeth, lashes keep their own
				if (!BC && Tn.Contains(TEXT("_BC"))) { BC = T; }
				else if (!N && Tn.Contains(TEXT("_N_"))) { N = T; }
				else if (!S && Tn.Contains(TEXT("SRMF"))) { S = T; }
			}
			if (Slot < 8) { UE_LOG(LogTheRange, Display, TEXT("ROLL wounds: face slot %d %s params: %s"), Slot, *Src->GetName(), *Seen); }
			if (!BC) { continue; }
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Parent, Opp);
			Mid->SetTextureParameterValue(TEXT("BC"), BC);
			if (N) { Mid->SetTextureParameterValue(TEXT("N"), N); }
			if (S) { Mid->SetTextureParameterValue(TEXT("SRMF"), S); }
			Face->SetMaterial(Slot, Mid);
			Mids.Add(Mid);
			UE_LOG(LogTheRange, Display, TEXT("ROLL wounds: face slot %d -> M_RollWoundSkin (BC %s, N %s, SRMF %s)"), Slot, *BC->GetName(), N ? *N->GetName() : TEXT("default"), S ? *S->GetName() : TEXT("default"));
		}
		if (Mids.Num() == 0) { return false; }
		Opp->GetWoundBuffer(true)->AddSkin(Mids);
		return true;
	}

	bool SkinMetaHuman(ARollOpp* Opp)
	{
		if (!Opp || !Opp->GetMesh() || CvWounds.GetValueOnGameThread() == 0) { return false; }
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_RollWoundSkin.M_RollWoundSkin"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Parent) { UE_LOG(LogTheRange, Warning, TEXT("ROLL wounds: M_RollWoundSkin missing (run make_look); the MetaHuman keeps its own skin")); return false; }
		USkeletalMeshComponent* M = Opp->GetMesh();
		TArray<UMaterialInstanceDynamic*> Mids;
		for (int32 Slot = 0; Slot < M->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Src = M->GetMaterial(Slot);
			if (!Src) { continue; }
			UTexture* BC = nullptr; UTexture* N = nullptr; UTexture* S = nullptr;
			if (!Src->GetTextureParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Basecolor Baked VT"))), BC) || !BC) { continue; }
			Src->GetTextureParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Normal Baked VT"))), N);
			Src->GetTextureParameterValue(FHashedMaterialParameterInfo(FName(TEXT("SRMF Baked VT"))), S);
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Parent, Opp);
			Mid->SetTextureParameterValue(TEXT("BC"), BC);
			if (N) { Mid->SetTextureParameterValue(TEXT("N"), N); }
			if (S) { Mid->SetTextureParameterValue(TEXT("SRMF"), S); }
			M->SetMaterial(Slot, Mid);
			Mids.Add(Mid);
			UE_LOG(LogTheRange, Display, TEXT("ROLL wounds: %s slot %d -> M_RollWoundSkin (BC %s, N %s, SRMF %s)"), *Opp->GetName(), Slot, *BC->GetName(), N ? *N->GetName() : TEXT("default"), S ? *S->GetName() : TEXT("default"));
		}
		if (Mids.Num() == 0) { return false; }
		Opp->GetWoundBuffer(true)->SetSkin(Mids, 1.f);
		return true;
	}
}
