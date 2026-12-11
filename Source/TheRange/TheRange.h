#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogTheRange, Log, All);

class UMaterialInterface;
class UPrimitiveComponent;

/** The KotH toon surface (/Game/KotH/M_KotH_Toon) when ss.Toon is on and the asset exists, else Fallback. Read at spawn. */
UMaterialInterface* TheRangeSurfaceMaterial(UMaterialInterface* Fallback);

/** The KotH ink/sky post-process material, or null if it hasn't been built (run -run=SwingShiftLook). */
UMaterialInterface* TheRangeOutlineMaterial();

/** ss.Shapes: shaped machine and yard props instead of greybox cubes. Read at spawn / reset. */
bool TheRangeShapesOn();

/** ss.ShapeCollision (machine only): shapes collide as drawn (convex hulls from their outlines); 0 = boxes collide, shapes are paint. Read at spawn. */
bool TheRangeShapeCollisionOn();

/** Stamps a custom-stencil ID on a component so the ink pass outlines it as its own object. */
void TheRangeInkId(UPrimitiveComponent* Component);

/** Palette colours are authored as sRGB bytes (what a paint chip says); materials want linear. */
inline FLinearColor TheRangeColor(uint8 R, uint8 G, uint8 B)
{
	return FLinearColor::FromSRGBColor(FColor(R, G, B));
}
