#pragma once

#include "CoreMinimal.h"

class ARollOpp;
class USkeletalMeshComponent;

/**
 * ROLL wardrobe (roll lane): Epic's free MetaHuman outfit packs (Content/Fab/MetaHuman/<Garment>/meshes) on the range targets.
 * Content/Roll/Opps/wardrobe.txt (tools/wardrobe_scan.py writes it) lists `slot,/Game/Fab/MetaHuman/<Garment>` lines, slot = top|bottom|shoes|outer|head.
 * Per target the seed picks one garment per slot (outer 50%, head 40%). The packs' per-garment meshes are StaticMeshes (cloth sim inputs); the skinned
 * garment is the single-size Chaos cloth asset <Garment>/ClothAssets/CA_*_m_med_nrw, found with the asset registry and put on a UChaosClothComponent
 * (simulation off) that is leader-posed to the body, with its own MetaHuman cloth materials. No Chaos sim, no wound soak on the clothes
 * (Epic's cloth masters do not read the wound buffer).
 *   roll.Wardrobe 1 (0 = off), roll.WardrobeSeed -1 (random per target, else every target uses that seed).
 */
namespace RollWardrobe
{
	/** The seed for target I: roll.WardrobeSeed when >= 0, else a random one. */
	int32 PickSeed(int32 TargetIndex);
	/** Dresses Body (the opp's MetaHuman body). Logs `ROLL wardrobe: target <i> seed <s> top .. bottom .. shoes .. [outer ..][head ..] lods <n>`. Returns the garment count. */
	int32 Dress(ARollOpp* Opp, USkeletalMeshComponent* Body, int32 Seed, int32 TargetIndex = 0, int32 Generation = 0);
}
