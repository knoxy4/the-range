#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RollDebris.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;

/** Loose physics junk in the cabin: brass, a dropped mag. Pooled by the weapon; never destroyed, recycled oldest-first. */
UCLASS()
class THERANGE_API ARollDebris : public AActor
{
	GENERATED_BODY()

public:
	ARollDebris();
	void Launch(const FVector& Location, const FRotator& Rotation, const FVector& Size, const FLinearColor& Color, float MassGrams, const FVector& Velocity, const FVector& AngularVelocityDeg);
	void Park();

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Paint;
	float BornAt = 0.f;
};
