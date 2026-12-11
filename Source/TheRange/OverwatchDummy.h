#pragma once

#include "CoreMinimal.h"

class UPhysicsAsset;
class USkeletalMesh;

/**
 * The range dummy: a plain, self-made body for the human targets when neither the UE mannequin nor the MetaHuman GUY is in
 * the project. Built from code on first use (capsules skinned to a skeleton that uses the UE5 mannequin's bone names, so
 * ROLL's outfit, hit regions, ragdoll and bone-driven anatomy all find what they look for), with its own capsule physics
 * asset. Nothing is imported and nothing is saved: no asset, no source path.
 *
 * Needs editor-only mesh data, so it is built in the editor and in `UnrealEditor -game` (how solo/host/join run). In a
 * cooked build Body() returns null and the targets stay as before.
 */
namespace OverwatchDummy
{
	/** The body mesh, built once per run. Null when it can't be built here (cooked build) or ow.DummyBody is 0. */
	USkeletalMesh* Body();
	/** Capsule bodies on pelvis, spine, neck, head and the limbs, jointed with ragdoll limits. Null with Body(). */
	UPhysicsAsset* Physics();
}
