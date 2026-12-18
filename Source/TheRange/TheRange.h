#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogTheRange, Log, All);

class UMaterialInterface;
class UPrimitiveComponent;

/** The KotH toon surface (/Game/KotH/M_KotH_Toon) when roll.Toon is on and the asset exists, else Fallback. Read at spawn. */
UMaterialInterface* TheRangeSurfaceMaterial(UMaterialInterface* Fallback);

/** The KotH ink/sky post-process material (Content/KotH/M_KotH_Outline), or null if it is missing. */
UMaterialInterface* TheRangeOutlineMaterial();

/** A game build's copy of a code-built material: /Game/Overwatch/Baked/<Name>, saved by -run=OverwatchBakeMaterials. Null if absent. */
UMaterialInterface* TheRangeBakedMaterial(const TCHAR* Name);

/** Every code-built material, built now, with the name its baked copy is saved under (the editor bake commandlet). */
THERANGE_API void TheRangeCodeMaterials(TArray<TPair<FString, UMaterialInterface*>>& Out);

/** Logs "What is missing, using Instead" once per What, at Display: optional content a fresh clone doesn't have. */
void TheRangeMissingOnce(const FString& What, const TCHAR* Instead);

/** Stamps a custom-stencil ID on a component so the ink pass outlines it as its own object. */
void TheRangeInkId(UPrimitiveComponent* Component);

/** Palette colours are authored as sRGB bytes (what a paint chip says); materials want linear. */
inline FLinearColor TheRangeColor(uint8 R, uint8 G, uint8 B)
{
	return FLinearColor::FromSRGBColor(FColor(R, G, B));
}
