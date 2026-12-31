#pragma once
#include "CoreMinimal.h"
// No world outside Unreal: the tests always pass a null UWorld, so this never runs.
class UWorld
{
public:
	bool LineTraceSingleByChannel(FHitResult&, const FVector&, const FVector&, ECollisionChannel, const FCollisionQueryParams&) const { return false; }
};
