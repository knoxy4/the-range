#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OverwatchLoadout.h"
#include "OverwatchLoadoutStudio.generated.h"

/** A plain lit paint (vector "Color", scalars "Rough", "Metal"), built in code at first use; null outside the editor binary. */
THERANGE_API class UMaterialInterface* OverwatchPaintMaster();
/** The imported M700 body's mesh axes to rifle space (length on X, up on Z). */
THERANGE_API FRotator OverwatchM700MeshToRifle();
/** The centre of the M700's crown in rifle space (X forward), measured off the mesh once; muzzle devices seat their rear face here. */
THERANGE_API FVector OverwatchM700Muzzle();

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class URectLightComponent;
class USpotLightComponent;
class UPointLightComponent;

/**
 * The loadout screen's studio (Knox's AAA list, 2026-11-21): the rifle as built, in 3D, under a warm key and a cool rim,
 * on its own lighting channel well below the valley, captured to a render target the screen draws. It sways a little,
 * and the camera dollies and racks focus to the slot the player is on. It also engraves every part's thumbnail, one part
 * at a time at a 3/4 angle, into small render targets the tiles show.
 * Code-built from engine basic shapes like the hide's rifle (the handoff: procedural rifle and spotter glass).
 */
UCLASS()
class THERANGE_API AOverwatchLoadoutStudio : public AActor
{
	GENERATED_BODY()

public:
	AOverwatchLoadoutStudio();
	virtual void Tick(float DeltaSeconds) override;

	/** Spawn (or find) the studio in this world. */
	static AOverwatchLoadoutStudio* Get(UWorld* World);

	UTextureRenderTarget2D* Main() const { return MainRT; }
	/** A part's thumbnail, or null until it has been engraved. */
	UTextureRenderTarget2D* Thumb(const FString& PartId) const;
	/** The slot to frame (dolly + rack focus), or Count for the whole rifle. */
	void SetFocus(OverwatchLoadout::ESlot Slot) { Focus = Slot; }
	/** Rebuild the rifle when the build changes (cheap: a few dozen components). */
	void ShowLoadout(const OverwatchLoadout::FLoadout& L);
	void SetActive(bool bOn);
	/** Where a slot's anchor lands on the main render target, 0..1 (the screen draws its leader lines to it). */
	bool AnchorUV(OverwatchLoadout::ESlot Slot, FVector2D& OutUv) const;

private:
	UPROPERTY() TObjectPtr<USceneComponent> Root;
	UPROPERTY() TObjectPtr<USceneComponent> Rifle;      // sways
	UPROPERTY() TObjectPtr<USceneComponent> ThumbRoot;  // the part being engraved
	UPROPERTY() TObjectPtr<USceneCaptureComponent2D> Cam;
	UPROPERTY() TObjectPtr<USceneCaptureComponent2D> ThumbCam;
	UPROPERTY() TObjectPtr<URectLightComponent> Key;
	UPROPERTY() TObjectPtr<USpotLightComponent> Rim;
	UPROPERTY() TObjectPtr<UPointLightComponent> Fill;
	UPROPERTY() TObjectPtr<URectLightComponent> ThumbKey;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Backdrop;
	UPROPERTY() TObjectPtr<UTextureRenderTarget2D> MainRT;
	UPROPERTY() TMap<FString, TObjectPtr<UTextureRenderTarget2D>> Thumbs;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> RifleParts;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> ThumbParts;
	UPROPERTY() TObjectPtr<UStaticMesh> Cube;
	UPROPERTY() TObjectPtr<UStaticMesh> Cyl;
	UPROPERTY() TObjectPtr<UStaticMesh> Sphere;
	UPROPERTY() TObjectPtr<UStaticMesh> Cone;
	UPROPERTY() TObjectPtr<UMaterialInterface> BaseMat;
	UPROPERTY() TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> Paints;

	FString BuiltKey;
	float FrameDist = 470.f;   // the whole-rifle camera distance: the code-built chassis is longer than the real body
	FVector BagOffset = FVector(-106.f, 0.f, -10.f);   // the rear bag from the bipod's mount: under the butt of whichever body is shown
	OverwatchLoadout::ESlot Focus = OverwatchLoadout::ESlot::Count;
	TMap<int32, FVector> Anchors;          // slot -> point on the rifle (rifle space)
	FVector CamPos = FVector::ZeroVector, CamAim = FVector::ZeroVector;
	float FocusDist = 150.f, Fstop = 8.f;
	float Time = 0.f;
	int32 ThumbNext = 0;
	bool bThumbPending = false;
	FString PendingThumb;                  // the part under the thumb camera, captured on the next pass
	TSet<FString> Engraved;                // parts whose thumbnail has actually been captured
	float ThumbBuiltAt = 0.f;
	bool bActive = false;

	UMaterialInstanceDynamic* Paint(FName Name, const FLinearColor& C);
	UStaticMeshComponent* Add(USceneComponent* Parent, TArray<TObjectPtr<UStaticMeshComponent>>& Into, UStaticMesh* Mesh, const FVector& At, const FRotator& Rot, const FVector& SizeCm, FName Paint);
	/** One part's shape, built under Parent with its mount point at At. Returns the slot anchor (where the camera looks). */
	FVector BuildPart(const OverwatchLoadout::FPart& P, USceneComponent* Parent, TArray<TObjectPtr<UStaticMeshComponent>>& Into, const FVector& At, const OverwatchLoadout::FLoadout* L);
	void TickThumbs();
};
