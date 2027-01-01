#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

/** Every code-built material, built now, with the name its baked copy is saved under (the editor's -run=OverwatchBakeMaterials). */
THERANGE_API void TheRangeCodeMaterials(TArray<TPair<FString, UMaterialInterface*>>& Out);
