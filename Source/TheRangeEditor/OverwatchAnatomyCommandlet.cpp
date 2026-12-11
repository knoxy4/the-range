#include "OverwatchAnatomyCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "ReferenceSkeleton.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogOwAnatomy, Log, All);

namespace
{
	struct FSoup
	{
		TArray<FVector3f> V;
		TArray<uint32> I;
	};

	bool ReadSoup(const FString& Path, FSoup& Out)
	{
		TArray<uint8> B;
		if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "OWA1", 4) != 0) { return false; }
		uint32 NV = 0, NT = 0;
		FMemory::Memcpy(&NV, B.GetData() + 4, 4);
		FMemory::Memcpy(&NT, B.GetData() + 8, 4);
		if (B.Num() < int64(12 + NV * 12 + NT * 12)) { return false; }
		Out.V.SetNumUninitialized(NV);
		Out.I.SetNumUninitialized(NT * 3);
		FMemory::Memcpy(Out.V.GetData(), B.GetData() + 12, NV * 12);
		FMemory::Memcpy(Out.I.GetData(), B.GetData() + 12 + NV * 12, NT * 12);
		return true;
	}

	bool WriteSoup(const FString& Path, const FSoup& S)
	{
		TArray<uint8> B;
		B.Append((const uint8*)"OWA1", 4);
		const uint32 NV = S.V.Num(), NT = S.I.Num() / 3;
		B.Append((const uint8*)&NV, 4);
		B.Append((const uint8*)&NT, 4);
		B.Append((const uint8*)S.V.GetData(), NV * 12);
		B.Append((const uint8*)S.I.GetData(), NT * 12);
		return FFileHelper::SaveArrayToFile(B, *Path);
	}

	int32 DumpSkin(const FString& MeshPath, const FString& OutPath)
	{
		FString Obj = MeshPath;
		if (!Obj.Contains(TEXT("."))) { Obj += TEXT(".") + FPackageName::GetShortName(MeshPath); }
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Obj);
		FSkeletalMeshModel* Model = Mesh ? Mesh->GetImportedModel() : nullptr;
		if (!Model || Model->LODModels.Num() == 0) { UE_LOG(LogOwAnatomy, Error, TEXT("OWA dumpskin: %s has no imported model"), *MeshPath); return 1; }
		const FSkeletalMeshLODModel& Lod = Model->LODModels[0];
		FSoup S;
		for (const FSkelMeshSection& Sec : Lod.Sections)
		{
			const int32 Base = S.V.Num();
			check(Base == int32(Sec.BaseVertexIndex));
			for (const FSoftSkinVertex& V : Sec.SoftVertices) { S.V.Add(V.Position); }
		}
		S.I = Lod.IndexBuffer;
		const bool bOk = WriteSoup(OutPath, S);
		// and this mesh's own reference skeleton (the skeleton asset's pose is shared across bodies of different build)
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		const TArray<FTransform>& Local = Ref.GetRefBonePose();
		TArray<FTransform> Comp;
		Comp.SetNum(Local.Num());
		FString Json = FString::Printf(TEXT("{\"mesh\": \"%s\", \"bones\": {"), *Mesh->GetPackage()->GetName());
		for (int32 B = 0; B < Local.Num(); ++B)
		{
			const int32 P = Ref.GetParentIndex(B);
			Comp[B] = P == INDEX_NONE ? Local[B] : Local[B] * Comp[P];
			const FVector T = Comp[B].GetTranslation();
			const FQuat Q = Comp[B].GetRotation();
			Json += FString::Printf(TEXT("%s\n \"%s\": {\"t\": [%.5f, %.5f, %.5f], \"q\": [%.7f, %.7f, %.7f, %.7f]}"), B ? TEXT(",") : TEXT(""), *Ref.GetBoneName(B).ToString(), T.X, T.Y, T.Z, Q.X, Q.Y, Q.Z, Q.W);
		}
		Json += TEXT("}}\n");
		FFileHelper::SaveStringToFile(Json, *OutPath.Replace(TEXT("_skin.bin"), TEXT("_bind.json")));
		UE_LOG(LogOwAnatomy, Display, TEXT("OWA dumpskin: %s %d verts %d tris -> %s %s"), *MeshPath, S.V.Num(), S.I.Num() / 3, *OutPath, bOk ? TEXT("ok") : TEXT("FAILED"));
		return bOk ? 0 : 1;
	}

	UStaticMesh* BuildPart(const FString& Name, const FSoup& S, bool bFlip)
	{
		const FString PkgName = FString::Printf(TEXT("/Game/Overwatch/Anatomy/SM_OWA_%s"), *Name);
		const FString AssetName = FPackageName::GetShortName(PkgName);
		UPackage* Pkg = CreatePackage(*PkgName);
		Pkg->FullyLoad();
		UStaticMesh* SM = FindObject<UStaticMesh>(Pkg, *AssetName);
		if (!SM) { SM = NewObject<UStaticMesh>(Pkg, *AssetName, RF_Public | RF_Standalone); }
		SM->PreEditChange(nullptr);
		SM->SetNumSourceModels(2);
		for (int32 L = 0; L < 2; ++L)
		{
			FMeshBuildSettings& B = SM->GetSourceModel(L).BuildSettings;
			B.bRecomputeNormals = true;
			B.bRecomputeTangents = true;
			B.bUseMikkTSpace = true;
			B.bGenerateLightmapUVs = false;
			B.bRemoveDegenerates = true;
			B.bUseFullPrecisionUVs = false;
		}
		FMeshDescription* MD = SM->CreateMeshDescription(0);
		FStaticMeshAttributes Attr(*MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		UVs.SetNumChannels(1);
		const FPolygonGroupID PG = MD->CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[PG] = TEXT("Tissue");
		TArray<FVertexID> Ids;
		Ids.SetNum(S.V.Num());
		MD->ReserveNewVertices(S.V.Num());
		for (int32 V = 0; V < S.V.Num(); ++V) { Ids[V] = MD->CreateVertex(); Pos[Ids[V]] = S.V[V]; }
		const int32 NT = S.I.Num() / 3;
		MD->ReserveNewVertexInstances(NT * 3);
		MD->ReserveNewTriangles(NT);
		for (int32 T = 0; T < NT; ++T)
		{
			uint32 A = S.I[T * 3], B = S.I[T * 3 + 1], C = S.I[T * 3 + 2];
			if (bFlip) { Swap(B, C); }
			if (A == B || B == C || A == C || int32(FMath::Max3(A, B, C)) >= S.V.Num()) { continue; }
			FVertexInstanceID Vi[3];
			const uint32 Src[3] = { A, B, C };
			for (int32 K = 0; K < 3; ++K)
			{
				Vi[K] = MD->CreateVertexInstance(Ids[Src[K]]);
				const FVector3f& P = S.V[Src[K]];
				UVs.Set(Vi[K], 0, FVector2f(P.X * 0.05f, P.Z * 0.05f));
			}
			MD->CreateTriangle(PG, Vi);
		}
		SM->CommitMeshDescription(0);
		SM->SetAutoComputeLODScreenSize(false);
		SM->GetSourceModel(0).ScreenSize = 1.f;
		FStaticMeshSourceModel& L1 = SM->GetSourceModel(1);
		L1.ReductionSettings.PercentTriangles = 0.35f;
		L1.ScreenSize = 0.12f;
		SM->GetStaticMaterials().Reset();
		SM->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface), TEXT("Tissue"), TEXT("Tissue")));
		SM->bAllowCPUAccess = true;
		{ FMeshNaniteSettings Ns = SM->GetNaniteSettings(); Ns.bEnabled = false; SM->SetNaniteSettings(Ns); }
		SM->CreateBodySetup();
		SM->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
		SM->Build(false);
		SM->PostEditChange();
		SM->MarkPackageDirty();
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		const FString File = FPackageName::LongPackageNameToFilename(PkgName, FPackageName::GetAssetPackageExtension());
		if (!UPackage::SavePackage(Pkg, SM, *File, Args)) { UE_LOG(LogOwAnatomy, Error, TEXT("OWA import: save failed %s"), *File); return nullptr; }
		FAssetRegistryModule::AssetCreated(SM);
		return SM;
	}

	int32 Import(const FString& SrcDir, const FString& ListPath, bool bFlip)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *ListPath)) { UE_LOG(LogOwAnatomy, Error, TEXT("OWA import: no list %s"), *ListPath); return 1; }
		int32 Made = 0, Failed = 0, Tris = 0;
		for (const FString& Line : Lines)
		{
			if (Line.IsEmpty() || Line.StartsWith(TEXT("#"))) { continue; }
			TArray<FString> F;
			Line.ParseIntoArray(F, TEXT("|"));
			if (F.Num() < 4) { continue; }
			FSoup S;
			if (!ReadSoup(SrcDir / F[0] + TEXT(".bin"), S)) { UE_LOG(LogOwAnatomy, Error, TEXT("OWA import: %s.bin unreadable"), *F[0]); ++Failed; continue; }
			if (BuildPart(F[0], S, bFlip)) { ++Made; Tris += S.I.Num() / 3; }
			else { ++Failed; }
		}
		UE_LOG(LogOwAnatomy, Display, TEXT("OWA import: %d meshes (%d tris), %d failed"), Made, Tris, Failed);
		return Failed == 0 && Made > 0 ? 0 : 1;
	}
}

int32 UOverwatchAnatomyCommandlet::Main(const FString& Params)
{
	FString Mode, Src, List, Mesh, Out;
	FParse::Value(*Params, TEXT("mode="), Mode);
	if (Mode == TEXT("import"))
	{
		FParse::Value(*Params, TEXT("src="), Src);
		FParse::Value(*Params, TEXT("list="), List);
		int32 Flip = 0;
		FParse::Value(*Params, TEXT("flip="), Flip);
		return Import(Src, List, Flip != 0);
	}
	if (Mode == TEXT("dumpskin"))
	{
		FParse::Value(*Params, TEXT("mesh="), Mesh);
		FParse::Value(*Params, TEXT("out="), Out);
		TArray<FString> Meshes, Outs;
		Mesh.ParseIntoArray(Meshes, TEXT(","));
		Out.ParseIntoArray(Outs, TEXT(","));
		int32 Rc = 0;
		for (int32 I = 0; I < Meshes.Num() && I < Outs.Num(); ++I) { Rc |= DumpSkin(Meshes[I], Outs[I]); }
		return Rc;
	}
	UE_LOG(LogOwAnatomy, Error, TEXT("OWA: -mode=import|dumpskin"));
	return 1;
}
