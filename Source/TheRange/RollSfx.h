#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RollSfx.generated.h"

class UAudioComponent;

/** One decoded clip: 16-bit mono PCM at SampleRate. */
struct FRollClip
{
	FString Name;
	int32 SampleRate = 44100;
	TArray<uint8> Pcm; // raw little-endian int16 bytes
	float Seconds() const { return Pcm.Num() / 2.f / SampleRate; }
};

/**
 * Sample player with no sound assets: reads Content/Roll/Sfx/*.wav at BeginPlay (16-bit PCM, mono or stereo) and plays
 * them through throwaway procedural sound waves. Play("shot") picks a random clip whose name starts with "shot".
 * Names the game plays with no clip on disk ("ak", "shot_", "click", "ring") get synthesized voices (RollSynth.h).
 */
UCLASS()
class THERANGE_API URollSfx : public UActorComponent
{
	GENERATED_BODY()

public:
	URollSfx();
	virtual void BeginPlay() override;

	/** Plays a random clip with this prefix. Pitch jitter is +/- fraction. Returns the clip length in seconds, 0 if none. */
	float Play(const TCHAR* Prefix, float Volume = 1.f, float PitchJitter = 0.04f, const TCHAR* Exclude = nullptr, float Pitch = 1.f, float Delay = 0.f);
	int32 NumClips() const { return Clips.Num(); }

private:
	bool LoadWav(const FString& Path, FRollClip& Out) const;
	TArray<FRollClip> Clips;
	FRandomStream Rand;
	TMap<FString, FString> LastPick; // per prefix: never the same clip twice in a row
	UPROPERTY() TArray<TObjectPtr<UAudioComponent>> Live;
};
