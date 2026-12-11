#include "RollDebris.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

ARollDebris::ARollDebris()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Mesh->SetSimulatePhysics(false);
	Mesh->SetVisibility(false);
	Mesh->SetCastShadow(false);
	Mesh->BodyInstance.bUseCCD = true;
	Mesh->SetNotifyRigidBodyCollision(false);
	Mesh->SetGenerateOverlapEvents(false);
}

void ARollDebris::Launch(const FVector& Location, const FRotator& Rotation, const FVector& Size, const FLinearColor& Color, float MassGrams, const FVector& Velocity, const FVector& AngularVelocityDeg)
{
	Mesh->SetSimulatePhysics(false);
	SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	Mesh->SetRelativeScale3D(Size / 100.f);
	if (Paint)
	{
		Paint->SetVectorParameterValue(TEXT("Color"), Color);
		Paint->SetVectorParameterValue(TEXT("BaseColor"), Color);
	}
	Mesh->SetVisibility(true);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetMassOverrideInKg(NAME_None, MassGrams / 1000.f, true);
	Mesh->SetLinearDamping(0.1f);
	Mesh->SetAngularDamping(0.5f);
	Mesh->SetPhysicsLinearVelocity(Velocity);
	Mesh->SetPhysicsAngularVelocityInDegrees(AngularVelocityDeg);
	BornAt = GetWorld()->GetTimeSeconds();
}

void ARollDebris::Park()
{
	Mesh->SetSimulatePhysics(false);
	Mesh->SetVisibility(false);
	SetActorLocation(FVector(0.f, 0.f, -100000.f), false, nullptr, ETeleportType::TeleportPhysics);
}
