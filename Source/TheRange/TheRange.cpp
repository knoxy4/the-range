#include "TheRange.h"
#include "TheRangeBake.h"

#include "Components/PrimitiveComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogTheRange);

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, TheRange, "TheRange");

static TAutoConsoleVariable<int32> CVarRollToon(
	TEXT("roll.Toon"),
	1,
	TEXT("1 = ROLL's toon surfaces (Content/KotH/M_KotH_Toon, shipped in the repo), 0 = plain greybox. Applies at spawn / reset."));

void TheRangeMissingOnce(const FString& What, const TCHAR* Instead)
{
	// A fresh clone has none of the optional packs (FETCH_ASSETS.md): say each missing thing once, at Display, not per actor.
	static TSet<FString> Said;
	if (Said.Contains(What)) { return; }
	Said.Add(What);
	UE_LOG(LogTheRange, Display, TEXT("Fallback: %s is missing, using %s (optional content, see FETCH_ASSETS.md)."), *What, Instead);
}

UMaterialInterface* TheRangeSurfaceMaterial(UMaterialInterface* Fallback)
{
	if (CVarRollToon.GetValueOnGameThread() == 0)
	{
		return Fallback;
	}
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Toon.M_KotH_Toon"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Toon)
	{
		UE_LOG(LogTheRange, Warning, TEXT("roll.Toon is on but /Game/KotH/M_KotH_Toon is missing (it ships in the repo: check the checkout); using greybox."));
		return Fallback;
	}
	return Toon;
}

UMaterialInterface* TheRangeBakedMaterial(const TCHAR* Name)
{
	const FString Path = FString::Printf(TEXT("/Game/Overwatch/Baked/%s.%s"), Name, Name);
	UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!M) { TheRangeMissingOnce(Path, TEXT("the fallback material (run -run=OverwatchBakeMaterials in the editor)")); }
	return M;
}

UMaterialInterface* TheRangeBake_OwAnatomyTissue();
UMaterialInterface* TheRangeBake_OwBulletCamGlass();
UMaterialInterface* TheRangeBake_OwWoundMark();
UMaterialInterface* TheRangeBake_OwStudioPaint();
UMaterialInterface* TheRangeBake_OwXrayGlass();
namespace OverwatchMaterials { UMaterialInterface* Terrain(); UMaterialInterface* Mirage(); UMaterialInterface* Aerial(); }

void TheRangeCodeMaterials(TArray<TPair<FString, UMaterialInterface*>>& Out)
{
	Out.Add({ TEXT("OwAnatomyTissue"), TheRangeBake_OwAnatomyTissue() });
	Out.Add({ TEXT("OwBulletCamGlass"), TheRangeBake_OwBulletCamGlass() });
	Out.Add({ TEXT("OwWoundMark"), TheRangeBake_OwWoundMark() });
	Out.Add({ TEXT("OwStudioPaint"), TheRangeBake_OwStudioPaint() });
	Out.Add({ TEXT("OwXrayGlass"), TheRangeBake_OwXrayGlass() });
	Out.Add({ TEXT("OwTerrain"), OverwatchMaterials::Terrain() });
	Out.Add({ TEXT("OwMirage"), OverwatchMaterials::Mirage() });
	Out.Add({ TEXT("OwAerial"), OverwatchMaterials::Aerial() });
}

UMaterialInterface* TheRangeOutlineMaterial()
{
	return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Outline.M_KotH_Outline"), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

void TheRangeInkId(UPrimitiveComponent* Component)
{
	// 47 is coprime with 254, so consecutive pieces never share an ID and the cycle spans 254 pieces.
	static int32 Counter = 0;
	if (!Component)
	{
		return;
	}
	Component->SetRenderCustomDepth(true);
	Component->SetCustomDepthStencilValue(1 + (Counter++ * 47) % 254);
}
