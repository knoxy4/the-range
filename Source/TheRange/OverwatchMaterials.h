#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UTexture;

/**
 * OVERWATCH materials built in code at first use (the same way ROLL builds its cabin and hand materials). A game build can't
 * build materials: it loads the copies -run=OverwatchBakeMaterials saved to /Game/Overwatch/Baked, or gets null and falls
 * back to ROLL's block master.
 */
namespace OverwatchMaterials
{
	/**
	 * The valley's skin. Three world-projected layers from ROLL's block textures - dirt, rock, dry grass - blended by vertex
	 * colour (R rock, G grass, B track/darkening), with a 90 m macro tint so 3 km of floor does not read as one tile. Scalar
	 * parameter "Bright" scales the whole thing.
	 */
	UMaterialInterface* Terrain();

	/**
	 * Mirage: a post-process material that boils the far field. Scene colour is re-sampled through a drifting 3D noise, the
	 * displacement scaled by scene depth (nothing under 300 m, full past 1 km) and by "Amp" (screen UV; the range sets it from
	 * the camera FOV so the boil is an angle, not a pixel count) and run sideways by "Run" (the cross wind, so the shimmer
	 * streams the way the air goes - the spotter's read).
	 */
	UMaterialInterface* Mirage();

	/**
	 * Air between the glass and the far ground: post-process, before tonemapping. Past 150 m scene colour loses saturation
	 * toward a pale blue-grey ("Desat" = what is lost at 2 km); the sky itself is untouched. Sky-atmosphere aerial
	 * perspective does the physical part; this is the dust in the valley's air.
	 */
	UMaterialInterface* Aerial();

	/**
	 * Wind sway for scrub: a masked two-sided surface on the plant's own albedo/normal (one material per texture pair, each
	 * sampled with the type its settings demand) plus world-position offset - the top leans downwind with the square of the
	 * speed and flutters with the gust, weighted by local height so the root stays put. Vector param "Wind" = (vx, vy m/s,
	 * gust, scale); scalar "Height" = the mesh's local height in cm; vector "Tint".
	 */
	UMaterialInterface* Sway(UTexture* AlbedoTex, UTexture* NormalTex, bool bRigid = false);

	/**
	 * Fab content in the project, found by name instead of by a hard path (Fab and Bridge choose the folders): every asset of
	 * Class under /Game/Fab or /Game/Megascans whose name contains any of AnyOf (case-insensitive) and, if given, also Also.
	 * Sorted by name so every machine picks the same ones. Empty until the pack is imported; callers keep their fallback.
	 */
	TArray<UObject*> FindFab(UClass* Class, const TArray<FString>& AnyOf, const FString& Also = FString());
}
