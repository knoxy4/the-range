#include "TheRange.h"

#include "Components/PrimitiveComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogTheRange);

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, TheRange, "TheRange");

static TAutoConsoleVariable<int32> CVarSwingShiftToon(
	TEXT("ss.Toon"),
	1,
	TEXT("1 = King of the Hill toon surfaces (needs /Game/KotH, built by -run=SwingShiftLook), 0 = plain greybox. Applies at spawn / reset."));

static TAutoConsoleVariable<int32> CVarSwingShiftShapes(
	TEXT("ss.Shapes"),
	1,
	TEXT("1 = shaped excavator and yard props (banana boom, linkage, slatted crates, chunky rubble), 0 = greybox cubes. Applies at spawn / reset."));

static TAutoConsoleVariable<int32> CVarSwingShiftShapeCollision(
	TEXT("ss.ShapeCollision"),
	1,
	TEXT("Machine only: 1 = its shapes collide as drawn (convex hulls cut from their outlines), 0 = the old boxes collide and the shapes are paint. Yard props always collide as drawn. Applies at spawn."));

bool TheRangeShapesOn()
{
	return CVarSwingShiftShapes.GetValueOnGameThread() != 0;
}

bool TheRangeShapeCollisionOn()
{
	return TheRangeShapesOn() && CVarSwingShiftShapeCollision.GetValueOnGameThread() != 0;
}

UMaterialInterface* TheRangeSurfaceMaterial(UMaterialInterface* Fallback)
{
	if (CVarSwingShiftToon.GetValueOnGameThread() == 0)
	{
		return Fallback;
	}
	UMaterialInterface* Toon = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/KotH/M_KotH_Toon.M_KotH_Toon"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Toon)
	{
		UE_LOG(LogTheRange, Warning, TEXT("ss.Toon is on but /Game/KotH/M_KotH_Toon is missing; using greybox. Build it with -run=SwingShiftLook."));
		return Fallback;
	}
	return Toon;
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
