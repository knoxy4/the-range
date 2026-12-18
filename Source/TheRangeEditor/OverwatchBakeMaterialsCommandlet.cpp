#include "OverwatchBakeMaterialsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Misc/PackageName.h"
#include "TheRangeBake.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogOwBake, Log, All);

int32 UOverwatchBakeMaterialsCommandlet::Main(const FString& Params)
{
	TArray<TPair<FString, UMaterialInterface*>> Built;
	TheRangeCodeMaterials(Built);
	int32 Saved = 0, Failed = 0;
	for (const TPair<FString, UMaterialInterface*>& B : Built)
	{
		UMaterial* Src = Cast<UMaterial>(B.Value);
		if (!Src) { UE_LOG(LogOwBake, Error, TEXT("bake: %s did not build"), *B.Key); ++Failed; continue; }
		const FString PkgName = FString::Printf(TEXT("/Game/Overwatch/Baked/%s"), *B.Key);
		UPackage* Pkg = CreatePackage(*PkgName);
		Pkg->FullyLoad();
		if (UMaterial* Old = FindObject<UMaterial>(Pkg, *B.Key)) { Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional); }
		UMaterial* Dst = DuplicateObject<UMaterial>(Src, Pkg, FName(*B.Key));
		if (!Dst) { UE_LOG(LogOwBake, Error, TEXT("bake: could not copy %s"), *B.Key); ++Failed; continue; }
		Dst->ClearFlags(RF_Transient);
		Dst->SetFlags(RF_Public | RF_Standalone);
		ForEachObjectWithOuter(Dst, [](UObject* Sub) { Sub->ClearFlags(RF_Transient); }, true);
		Dst->PostEditChange();
		Pkg->MarkPackageDirty();
		const FString File = FPackageName::LongPackageNameToFilename(PkgName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Pkg, Dst, *File, Args)) { UE_LOG(LogOwBake, Error, TEXT("bake: save failed %s"), *File); ++Failed; continue; }
		FAssetRegistryModule::AssetCreated(Dst);
		UE_LOG(LogOwBake, Display, TEXT("bake: %s -> %s"), *B.Key, *File);
		++Saved;
	}
	UE_LOG(LogOwBake, Display, TEXT("bake: %d saved, %d failed."), Saved, Failed);
	return Failed == 0 ? 0 : 1;
}
