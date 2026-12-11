#include "RollGround.h"

#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "TheRange.h"

namespace RollGround
{
namespace
{
	// Build stats (log only).
	int32 GVerts = 0;
	int32 GColVerts = 0, GColWheel = 0, GColDamp = 0, GColPuddle = 0;
	int32 GMeshes = 0;

	uint32 HashU(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 0x9E3779B1u ^ uint32(Y) * 0x85EBCA77u ^ uint32(Seed) * 0xC2B2AE3Du;
		H ^= H >> 15;
		H *= 0x2C1B3C6Du;
		H ^= H >> 12;
		H *= 0x297A2D39u;
		H ^= H >> 15;
		return H;
	}

	float Lattice(int32 X, int32 Y, int32 Seed)
	{
		return float(HashU(X, Y, Seed) & 0xFFFFFFu) / 8388607.5f - 1.f;
	}
} // anonymous

// ================================================================ noise
float Noise2(float X, float Y, int32 Seed)
{
	const float Fx = FMath::FloorToFloat(X);
	const float Fy = FMath::FloorToFloat(Y);
	const int32 Ix = int32(Fx);
	const int32 Iy = int32(Fy);
	const float Tx = X - Fx;
	const float Ty = Y - Fy;
	const float Ux = Tx * Tx * Tx * (Tx * (Tx * 6.f - 15.f) + 10.f);
	const float Uy = Ty * Ty * Ty * (Ty * (Ty * 6.f - 15.f) + 10.f);
	const float A = Lattice(Ix, Iy, Seed);
	const float B = Lattice(Ix + 1, Iy, Seed);
	const float C = Lattice(Ix, Iy + 1, Seed);
	const float D = Lattice(Ix + 1, Iy + 1, Seed);
	return FMath::Lerp(FMath::Lerp(A, B, Ux), FMath::Lerp(C, D, Ux), Uy);
}

float FBm(float X, float Y, int32 Seed, int32 Octaves, float Lacunarity, float Gain)
{
	float Sum = 0.f;
	float Amp = 1.f;
	float Norm = 0.f;
	float Fx = X;
	float Fy = Y;
	for (int32 O = 0; O < Octaves; ++O)
	{
		Sum += Amp * Noise2(Fx + 17.3f * O, Fy - 9.1f * O, Seed + O * 131);
		Norm += Amp;
		Amp *= Gain;
		Fx *= Lacunarity;
		Fy *= Lacunarity;
	}
	return Norm > 0.f ? Sum / Norm : 0.f;
}

// ================================================================ mesh builder
UStaticMesh* HeightfieldGrid(UObject* Outer, TConstArrayView<double> Xs, TConstArrayView<double> Ys, TFunctionRef<double(double, double)> HeightCm,
	TFunctionRef<int32(double, double)> SlotAt, TArray<int32>& OutSlotKeys, bool bCollision, bool bSmoothNormals, FVector& OutOrigin,
	const TFunction<FLinearColor(double, double)>* ColorAt)
{
	const int32 NX = Xs.Num();
	const int32 NY = Ys.Num();
	OutSlotKeys.Reset();
	if (NX < 2 || NY < 2)
	{
		return nullptr;
	}
	OutOrigin = FVector(Xs[0], Ys[0], 0.0);

	TArray<float> Hs;
	Hs.SetNumUninitialized(NX * NY);
	for (int32 J = 0; J < NY; ++J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			Hs[J * NX + I] = float(HeightCm(Xs[I], Ys[J]));
		}
	}

	FMeshDescription Mesh;
	FStaticMeshAttributes Attributes(Mesh);
	Attributes.Register();
	Attributes.GetVertexInstanceUVs().SetNumChannels(1);
	TArray<FPolygonGroupID> Groups;

	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	TArray<FVertexID> Verts;
	Verts.SetNumUninitialized(NX * NY);
	for (int32 J = 0; J < NY; ++J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const FVertexID V = Mesh.CreateVertex();
			Positions[V] = FVector3f(float(Xs[I] - OutOrigin.X), float(Ys[J] - OutOrigin.Y), Hs[J * NX + I]);
			Verts[J * NX + I] = V;
		}
	}

	auto MakeInstance = [&](FVertexID V, const FVector3f& Normal, const FVector3f& Tangent, double X, double Y)
	{
		const FVertexInstanceID Inst = Mesh.CreateVertexInstance(V);
		Attributes.GetVertexInstanceNormals()[Inst] = Normal;
		Attributes.GetVertexInstanceTangents()[Inst] = Tangent;
		Attributes.GetVertexInstanceBinormalSigns()[Inst] = 1.f;
		Attributes.GetVertexInstanceUVs().Set(Inst, 0, FVector2f(float(X * 0.01), float(Y * 0.01)));
		if (ColorAt)
		{
			const FLinearColor C = (*ColorAt)(X, Y);
			Attributes.GetVertexInstanceColors()[Inst] = FVector4f(C.R, C.G, C.B, C.A);
			++GColVerts;
			GColWheel += C.R > 0.02f;
			GColDamp += C.G > 0.02f;
			GColPuddle += C.B > 0.02f;
		}
		return Inst;
	};

	// Smooth normals from the field itself: central differences over the neighbouring vertices, the outer ring sampled past the edge,
	// so two meshes meeting along an edge shade alike.
	TArray<FVertexInstanceID> Insts;
	TArray<FVector3f> Normals;
	Normals.SetNumUninitialized(NX * NY);
	for (int32 J = 0; J < NY; ++J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const double Dxl = I > 0 ? Xs[I] - Xs[I - 1] : Xs[1] - Xs[0];
			const double Dxr = I < NX - 1 ? Xs[I + 1] - Xs[I] : Dxl;
			const double Dyl = J > 0 ? Ys[J] - Ys[J - 1] : Ys[1] - Ys[0];
			const double Dyr = J < NY - 1 ? Ys[J + 1] - Ys[J] : Dyl;
			const double Hl = I > 0 ? Hs[J * NX + I - 1] : HeightCm(Xs[I] - Dxr, Ys[J]);
			const double Hr = I < NX - 1 ? Hs[J * NX + I + 1] : HeightCm(Xs[I] + Dxl, Ys[J]);
			const double Hd = J > 0 ? Hs[(J - 1) * NX + I] : HeightCm(Xs[I], Ys[J] - Dyr);
			const double Hu = J < NY - 1 ? Hs[(J + 1) * NX + I] : HeightCm(Xs[I], Ys[J] + Dyl);
			const double Sx = (Hr - Hl) / (Dxl + Dxr);
			const double Sy = (Hu - Hd) / (Dyl + Dyr);
			Normals[J * NX + I] = FVector3f(float(-Sx), float(-Sy), 1.f).GetSafeNormal();
		}
	}
	if (bSmoothNormals)
	{
		Insts.SetNumUninitialized(NX * NY);
		for (int32 J = 0; J < NY; ++J)
		{
			for (int32 I = 0; I < NX; ++I)
			{
				const FVector3f& N = Normals[J * NX + I];
				const FVector3f T = FVector3f::CrossProduct(FVector3f(0.f, 1.f, 0.f), N).GetSafeNormal();
				Insts[J * NX + I] = MakeInstance(Verts[J * NX + I], N, T, Xs[I], Ys[J]);
			}
		}
	}

	auto AddTri = [&](int32 Group, int32 A, int32 B, int32 C)
	{
		// A, B, C run counter-clockwise seen from above; UE wants the face normal along Cross(C - A, B - A), so the order is flipped.
		FVertexInstanceID Corners[3];
		if (bSmoothNormals)
		{
			Corners[0] = Insts[A];
			Corners[1] = Insts[C];
			Corners[2] = Insts[B];
		}
		else
		{
			const FVector3f PA = Positions[Verts[A]];
			const FVector3f PB = Positions[Verts[B]];
			const FVector3f PC = Positions[Verts[C]];
			const FVector3f Face = FVector3f::CrossProduct(PB - PA, PC - PA).GetSafeNormal();
			const FVector3f T = (PB - PA).GetSafeNormal();
			const int32 Ids[3] = { A, C, B };
			for (int32 K = 0; K < 3; ++K)
			{
				const int32 Id = Ids[K];
				Corners[K] = MakeInstance(Verts[Id], Face, T, Xs[Id % NX], Ys[Id / NX]);
			}
		}
		Mesh.CreateTriangle(Groups[Group], MakeArrayView(Corners, 3));
	};

	for (int32 J = 0; J < NY - 1; ++J)
	{
		for (int32 I = 0; I < NX - 1; ++I)
		{
			const int32 Key = SlotAt((Xs[I] + Xs[I + 1]) * 0.5, (Ys[J] + Ys[J + 1]) * 0.5);
			int32 Slot = OutSlotKeys.IndexOfByKey(Key);
			if (Slot == INDEX_NONE)
			{
				Slot = OutSlotKeys.Add(Key);
				const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
				Attributes.GetPolygonGroupMaterialSlotNames()[Group] = FName(*FString::Printf(TEXT("Ground%d"), Slot));
				Groups.Add(Group);
			}
			const int32 P00 = J * NX + I;
			const int32 P10 = P00 + 1;
			const int32 P01 = P00 + NX;
			const int32 P11 = P01 + 1;
			if (((I + J) & 1) == 0)
			{
				AddTri(Slot, P00, P10, P11);
				AddTri(Slot, P00, P11, P01);
			}
			else
			{
				AddTri(Slot, P00, P10, P01);
				AddTri(Slot, P10, P11, P01);
			}
		}
	}

	UStaticMesh* Result = NewObject<UStaticMesh>(Outer, NAME_None, RF_Transient);
	Result->bAllowCPUAccess = bCollision;
	for (int32 Slot = 0; Slot < OutSlotKeys.Num(); ++Slot)
	{
		Result->GetStaticMaterials().Add(FStaticMaterial(static_cast<UMaterialInterface*>(nullptr), FName(*FString::Printf(TEXT("Ground%d"), Slot))));
	}
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bFastBuild = true;
	Params.bCommitMeshDescription = false;
	Params.bMarkPackageDirty = false;
	Params.bBuildSimpleCollision = false;
	TArray<const FMeshDescription*> Descriptions;
	Descriptions.Add(&Mesh);
	if (!Result->BuildFromMeshDescriptions(Descriptions, Params))
	{
		return nullptr;
	}
	if (!Result->GetBodySetup())
	{
		Result->CreateBodySetup();
	}
	if (UBodySetup* Body = Result->GetBodySetup())
	{
		if (bCollision)
		{
			// The raycast suspension traces this triangle soup directly.
			Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
			Body->bGenerateMirroredCollision = false;
			Body->bDoubleSidedGeometry = true;
			Body->InvalidatePhysicsData();
			Body->CreatePhysicsMeshes();
		}
		else
		{
			Body->bNeverNeedsCookedCollisionData = true;
		}
	}
	GVerts += NX * NY;
	++GMeshes;
	return Result;
}

UStaticMesh* Heightfield(UObject* Outer, int32 NX, int32 NY, double CellCm, TFunctionRef<double(double x, double y)> HeightCm, UMaterialInterface* Mat, bool bCollision, bool bSmoothNormals)
{
	TArray<double> Xs, Ys;
	for (int32 I = 0; I < NX; ++I)
	{
		Xs.Add(I * CellCm);
	}
	for (int32 J = 0; J < NY; ++J)
	{
		Ys.Add(J * CellCm);
	}
	TArray<int32> Keys;
	FVector Origin;
	UStaticMesh* Result = HeightfieldGrid(Outer, Xs, Ys, HeightCm, [](double, double) { return 0; }, Keys, bCollision, bSmoothNormals, Origin);
	if (Result && Mat)
	{
		Result->SetMaterial(0, Mat);
	}
	return Result;
}
} // namespace RollGround
