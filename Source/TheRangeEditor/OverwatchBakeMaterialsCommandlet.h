#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "OverwatchBakeMaterialsCommandlet.generated.h"

/**
 * -run=OverwatchBakeMaterials
 * Builds every code-built material (TheRangeCodeMaterials) the way the editor does at runtime and saves a copy of each to
 * /Game/Overwatch/Baked/<Name>. A game build can't build materials; it loads these instead (release audit REL-1). Re-run it
 * after changing a material builder, and commit the .uasset files.
 */
UCLASS()
class UOverwatchBakeMaterialsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
