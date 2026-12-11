#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UStaticMesh;

/** ROLL rough ground, trimmed for The Range: deterministic value-noise fBm and runtime heightfield meshes (no assets). */
namespace RollGround
{
	/** What a registered ground region does to the height field (it always also paints, when Paint >= 0). */
	enum class EZone : uint8
	{
		Paint,   // colour only: the height stays lawn
		Alley,   // dirt, +-12 cm, with two wheel ruts
		Pave,    // asphalt lot: held near Target (low amplitude), lawn blends in over Blend
		Park,    // park turf, +-15 cm
		Dirt,    // bare dirt, +-12 cm with mounds
		Flat,    // held at Target (slabs and courts sit on it)
	};

	/** Smooth value noise in [-1, 1]; X, Y in lattice units. */
	float Noise2(float X, float Y, int32 Seed);
	/** Normalised fBm of Noise2, roughly [-1, 1]. */
	float FBm(float X, float Y, int32 Seed, int32 Octaves, float Lacunarity, float Gain);

	/** A uniform NX x NY vertex grid (CellCm apart, origin at the mesh origin) displaced by HeightCm(x, y). Slot 0 gets Mat. */
	UStaticMesh* Heightfield(UObject* Outer, int32 NX, int32 NY, double CellCm, TFunctionRef<double(double x, double y)> HeightCm, UMaterialInterface* Mat, bool bCollision, bool bSmoothNormals);

	/**
	 * General form: grid lines at Xs / Ys (world cm, ascending), height from HeightCm in world coordinates, one material slot per
	 * distinct key SlotAt returns (cell centre). OutSlotKeys lists the keys in slot order. Vertices are relative to OutOrigin:
	 * put the component there. bCollision cooks the mesh as complex-as-simple triangle collision.
	 */
	UStaticMesh* HeightfieldGrid(UObject* Outer, TConstArrayView<double> Xs, TConstArrayView<double> Ys, TFunctionRef<double(double, double)> HeightCm,
		TFunctionRef<int32(double, double)> SlotAt, TArray<int32>& OutSlotKeys, bool bCollision, bool bSmoothNormals, FVector& OutOrigin,
		const TFunction<FLinearColor(double, double)>* ColorAt = nullptr);
}
