#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "OverwatchAnatomyCommandlet.generated.h"

/**
 * OVERWATCH anatomy assets (overwatch lane). Modes:
 *   -run=OverwatchAnatomy -mode=import -src=<dir of OWA1 .bin parts> -list=<Content/Overwatch/Anatomy/anatomy.txt>
 *       One static mesh per listed part at /Game/Overwatch/Anatomy/SM_OWA_<name>: positions as written by owa_fit.py (UE cm,
 *       relative to the part's pivot), normals and tangents recomputed, a second LOD at 35 %, complex-as-simple collision so
 *       a round's path can be traced against the real surfaces, CPU access kept.
 *   -mode=dumpskin -mesh=/Game/.../SKM_X -out=<file.bin>
 *       LOD0 of a skeletal mesh in its reference pose as an OWA1 triangle soup, for checking the fit against the skin in Blender
 *       (the stock FBX exporter asserts on a headless run).
 */
UCLASS()
class UOverwatchAnatomyCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
