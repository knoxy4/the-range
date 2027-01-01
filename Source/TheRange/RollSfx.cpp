#include "RollSfx.h"

#include "Components/AudioComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RollSynth.h"
#include "Sound/SoundWaveProcedural.h"
#include "TheRange.h"
#include "TimerManager.h"

namespace
{
	TAutoConsoleVariable<float> CvVolume(TEXT("roll.Volume"), 1.f, TEXT("Master level for the sample player."));
	TAutoConsoleVariable<int32> CvSynth(TEXT("roll.SynthSfx"), 1, TEXT("1 = every sound name with no .wav in Content/Roll/Sfx gets the built-in synthesized voices (shot, click, steel ring). Your own clips always win. Read at BeginPlay."));

	FRollClip MakeClip(const TCHAR* Name, const std::vector<float>& Samples)
	{
		FRollClip Clip;
		Clip.Name = Name;
		Clip.SampleRate = RollSynth::Rate;
		const std::vector<uint8_t> Pcm = RollSynth::ToPcm16(Samples);
		Clip.Pcm.Append(Pcm.data(), int32(Pcm.size()));
		return Clip;
	}
}

URollSfx::URollSfx()
{
	PrimaryComponentTick.bCanEverTick = false;
	Rand.Initialize(4019);
}

bool URollSfx::LoadWav(const FString& Path, FRollClip& Out) const
{
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 44 || FMemory::Memcmp(Bytes.GetData(), "RIFF", 4) != 0)
	{
		return false;
	}
	// Walk the chunks: want fmt (PCM 16) and data.
	int32 Pos = 12;
	int32 Channels = 0, Rate = 0, Bits = 0;
	const uint8* D = Bytes.GetData();
	while (Pos + 8 <= Bytes.Num())
	{
		const uint32 Size = *reinterpret_cast<const uint32*>(D + Pos + 4);
		if (FMemory::Memcmp(D + Pos, "fmt ", 4) == 0 && Size >= 16)
		{
			const uint16 Format = *reinterpret_cast<const uint16*>(D + Pos + 8);
			Channels = *reinterpret_cast<const uint16*>(D + Pos + 10);
			Rate = *reinterpret_cast<const uint32*>(D + Pos + 12);
			Bits = *reinterpret_cast<const uint16*>(D + Pos + 22);
			if (Format != 1 || Bits != 16 || Channels < 1 || Channels > 2) { return false; }
		}
		else if (FMemory::Memcmp(D + Pos, "data", 4) == 0 && Channels > 0)
		{
			const int32 Avail = FMath::Min<int32>(Size, Bytes.Num() - Pos - 8);
			const int16* S = reinterpret_cast<const int16*>(D + Pos + 8);
			const int32 Frames = Avail / 2 / Channels;
			Out.Pcm.SetNumUninitialized(Frames * 2);
			int16* O = reinterpret_cast<int16*>(Out.Pcm.GetData());
			for (int32 F = 0; F < Frames; ++F)
			{
				O[F] = Channels == 1 ? S[F] : int16((int32(S[F * 2]) + int32(S[F * 2 + 1])) / 2);
			}
			Out.SampleRate = Rate;
			Out.Name = FPaths::GetBaseFilename(Path);
			return Frames > 0;
		}
		Pos += 8 + Size + (Size & 1);
	}
	return false;
}

void URollSfx::BeginPlay()
{
	Super::BeginPlay();
	const FString Dir = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Roll/Sfx"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(Dir, TEXT("*.wav")), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		FRollClip Clip;
		if (LoadWav(FPaths::Combine(Dir, File), Clip)) { Clips.Add(MoveTemp(Clip)); }
		else { UE_LOG(LogTheRange, Warning, TEXT("ROLL sfx: could not read %s (want 16-bit PCM)"), *File); }
	}
	const int32 FromDisk = Clips.Num();
	// Nothing on disk for a name the game plays: synthesize it (a few takes each, so repeats don't sound looped).
	if (CvSynth.GetValueOnGameThread() != 0)
	{
		auto Has = [this](const TCHAR* Prefix) { return Clips.ContainsByPredicate([Prefix](const FRollClip& C) { return C.Name.StartsWith(Prefix); }); };
		if (!Has(TEXT("ak"))) { for (uint32 I = 1; I <= 3; ++I) { Clips.Add(MakeClip(*FString::Printf(TEXT("ak_synth%u"), I), RollSynth::Shot(I))); } }
		if (!Has(TEXT("shot_"))) { for (uint32 I = 1; I <= 2; ++I) { Clips.Add(MakeClip(*FString::Printf(TEXT("shot_synth%u"), I), RollSynth::Shot(100 + I, 1.0))); } }
		if (!Has(TEXT("click"))) { for (uint32 I = 1; I <= 4; ++I) { Clips.Add(MakeClip(*FString::Printf(TEXT("click_synth%u"), I), RollSynth::Click(200 + I))); } }
		if (!Has(TEXT("ring"))) { for (uint32 I = 1; I <= 2; ++I) { Clips.Add(MakeClip(*FString::Printf(TEXT("ring_synth%u"), I), RollSynth::Ring(300 + I))); } }
	}
	UE_LOG(LogTheRange, Display, TEXT("ROLL sfx: %d clips from %s, %d synthesized"), FromDisk, *Dir, Clips.Num() - FromDisk);
}

float URollSfx::Play(const TCHAR* Prefix, float Volume, float PitchJitter, const TCHAR* Exclude, float Pitch, float Delay)
{
	if (Delay > 0.f)
	{
		FTimerHandle H;
		const FString P = Prefix;
		const FString E = Exclude ? Exclude : TEXT("");
		TWeakObjectPtr<URollSfx> Self(this);
		GetWorld()->GetTimerManager().SetTimer(H, [Self, P, E, Volume, PitchJitter, Pitch]()
		{
			if (Self.IsValid()) { Self->Play(*P, Volume, PitchJitter, E.IsEmpty() ? nullptr : *E, Pitch, 0.f); }
		}, Delay, false);
		return 0.f;
	}
	TArray<const FRollClip*> Pick;
	for (const FRollClip& C : Clips)
	{
		if (C.Name.StartsWith(Prefix) && (!Exclude || !C.Name.StartsWith(Exclude))) { Pick.Add(&C); }
	}
	if (Pick.Num() == 0) { return 0.f; }
	const FRollClip* Clip = Pick[Rand.RandRange(0, Pick.Num() - 1)];
	if (Pick.Num() > 1)
	{
		const FString* Last = LastPick.Find(Prefix);
		for (int32 Tries = 0; Last && Clip->Name == *Last && Tries < 8; ++Tries)
		{
			Clip = Pick[Rand.RandRange(0, Pick.Num() - 1)];
		}
	}
	LastPick.Add(Prefix, Clip->Name);

	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
	Wave->SetSampleRate(Clip->SampleRate);
	Wave->NumChannels = 1;
	Wave->Duration = INDEFINITELY_LOOPING_DURATION;
	Wave->SoundGroup = SOUNDGROUP_Default;
	Wave->bLooping = false;
	Wave->QueueAudio(Clip->Pcm.GetData(), Clip->Pcm.Num());

	UAudioComponent* Comp = UGameplayStatics::CreateSound2D(this, Wave, Volume * CvVolume.GetValueOnGameThread(), Pitch * (1.f + Rand.FRandRange(-PitchJitter, PitchJitter)), 0.f, nullptr, false, false);
	if (!Comp) { return 0.f; }
	Comp->bAutoDestroy = true;
	Comp->Play();
	Live.Add(Comp);
	// A procedural wave never ends on its own: stop it just after the clip runs out.
	const float Secs = Clip->Seconds() / FMath::Max(Pitch, 0.25f) + 0.05f;
	FTimerHandle Handle;
	TWeakObjectPtr<UAudioComponent> Weak(Comp);
	GetWorld()->GetTimerManager().SetTimer(Handle, [Weak]() { if (Weak.IsValid()) { Weak->Stop(); } }, Secs, false);
	Live.RemoveAll([](const TObjectPtr<UAudioComponent>& C) { return !C || !C->IsPlaying(); });
	return Clip->Seconds();
}
