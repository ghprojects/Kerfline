// Kerf Combat - interface sounds synthesised at run time.
#include "KfUISound.h"
#include "Sound/SoundWaveProcedural.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	// one voice: a sine with a few harmonics, a short attack and an exponential fade
	void AddTone(TArray<float>& Buf, float Start, float Length, float F0, float F1, float Gain, float Attack, float Decay, float Second = 0.f, float Third = 0.f)
	{
		const int32 S0 = FMath::RoundToInt(Start * KfUISound::SampleRate), N = FMath::RoundToInt(Length * KfUISound::SampleRate);
		double Phase = 0.0;
		for (int32 i = 0; i < N && S0 + i < Buf.Num(); ++i)
		{
			const float T = float(i) / KfUISound::SampleRate;
			const float F = FMath::Lerp(F0, F1, FMath::Min(1.f, T / Length));     // a slight glide
			Phase += 2.0 * PI * F / KfUISound::SampleRate;
			const float Env = FMath::Min(1.f, T / FMath::Max(Attack, 1e-4f)) * FMath::Exp(-T / Decay);
			const float V = FMath::Sin(Phase) + Second * FMath::Sin(2.0 * Phase) + Third * FMath::Sin(3.0 * Phase);
			Buf[S0 + i] += V * Env * Gain;
		}
	}

	TArray<int16> ToPcm(const TArray<float>& Buf)
	{
		// soft-limit, then fade the very end so it never ends on a click
		TArray<int16> Out;
		Out.SetNumUninitialized(Buf.Num());
		const int32 Tail = FMath::Min(Buf.Num(), KfUISound::SampleRate / 500);
		for (int32 i = 0; i < Buf.Num(); ++i)
		{
			float V = FMath::Tanh(Buf[i] * 1.2f) / FMath::Tanh(1.2f);
			if (i >= Buf.Num() - Tail) V *= float(Buf.Num() - 1 - i) / Tail;
			Out[i] = (int16)FMath::Clamp(FMath::RoundToInt(V * 30000.f), -32767, 32767);
		}
		return Out;
	}
}

TArray<int16> KfUISound::Render(EKfUISound Sound, int32 Variant)
{
	TArray<float> Buf;
	const float Shift = FMath::Pow(2.f, FMath::Clamp(Variant, 0, 12) / 24.f);   // up to half an octave higher
	FRandomStream Rng(1234 + Variant);
	switch (Sound)
	{
	case EKfUISound::Tick:
	{
		Buf.SetNumZeroed(SampleRate * 45 / 1000);
		AddTone(Buf, 0.f, 0.045f, 2350.f * Shift, 2250.f * Shift, 0.42f, 0.0008f, 0.009f, 0.15f);
		AddTone(Buf, 0.f, 0.03f, 1180.f * Shift, 1150.f * Shift, 0.22f, 0.0008f, 0.006f);
		for (int32 i = 0; i < SampleRate / 1000 && i < Buf.Num(); ++i) Buf[i] += Rng.FRandRange(-0.25f, 0.25f) * (1.f - i / float(SampleRate / 1000));  // the click's edge
		break;
	}
	case EKfUISound::Pick:
	{
		Buf.SetNumZeroed(SampleRate * 260 / 1000);
		AddTone(Buf, 0.f, 0.26f, 120.f, 80.f, 0.35f, 0.002f, 0.035f);                         // a soft thump under it
		AddTone(Buf, 0.f, 0.14f, 660.f * Shift, 680.f * Shift, 0.34f, 0.003f, 0.05f, 0.3f, 0.1f);
		AddTone(Buf, 0.055f, 0.2f, 990.f * Shift, 1000.f * Shift, 0.38f, 0.003f, 0.07f, 0.25f, 0.08f);  // a fifth up
		AddTone(Buf, 0.055f, 0.2f, 1980.f * Shift, 2000.f * Shift, 0.08f, 0.002f, 0.03f);       // a little shimmer
		break;
	}
	case EKfUISound::Rewind:
	{
		// a tone sweeping up an octave and a half while it swells (a sound played backwards grows, not fades)
		const float Len = 0.5f;
		Buf.SetNumZeroed(FMath::RoundToInt(SampleRate * Len));
		double Ph1 = 0.0, Ph2 = 0.0;
		for (int32 i = 0; i < Buf.Num(); ++i)
		{
			const float T = float(i) / SampleRate, U = T / Len;
			const float F = 220.f * Shift * FMath::Pow(2.f, 1.5f * U * U);
			Ph1 += 2.0 * PI * F / SampleRate;
			Ph2 += 2.0 * PI * F * 1.503 / SampleRate;   // a slightly sour fifth: shimmer
			const float Env = FMath::Pow(U, 1.6f) * FMath::Min(1.f, (1.f - U) * 25.f);
			Buf[i] = (0.42f * FMath::Sin(Ph1) + 0.18f * FMath::Sin(Ph2) + 0.08f * FMath::Sin(3.0 * Ph1) + Rng.FRandRange(-0.05f, 0.05f) * U) * Env;
		}
		break;
	}
	case EKfUISound::Fuse:
	{
		Buf.SetNumZeroed(SampleRate * 220 / 1000);
		AddTone(Buf, 0.f, 0.22f, 150.f * Shift, 70.f * Shift, 0.5f, 0.001f, 0.05f);             // the knock
		AddTone(Buf, 0.f, 0.12f, 1320.f * Shift, 1340.f * Shift, 0.16f, 0.001f, 0.025f, 0.2f);  // its bright edge
		for (int32 i = 0; i < SampleRate / 400 && i < Buf.Num(); ++i) Buf[i] += Rng.FRandRange(-0.3f, 0.3f) * (1.f - i / float(SampleRate / 400));
		break;
	}
	}
	return ToPcm(Buf);
}

void KfUISound::Play(const UObject* WorldContext, EKfUISound Sound, float Volume, int32 Variant)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W || !W->bAllowAudioPlayback || W->GetNetMode() == NM_DedicatedServer || Volume <= 0.f) return;
	// samples are made once per sound and variant
	static TMap<int32, TArray<int16>> Cache;
	TArray<int16>& Pcm = Cache.FindOrAdd(int32(Sound) * 64 + FMath::Clamp(Variant, 0, 63));
	if (Pcm.Num() == 0) Pcm = Render(Sound, Variant);
	// a fresh one-shot wave each time: a procedural wave plays out what was queued into it
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
	Wave->SetSampleRate(SampleRate);
	Wave->NumChannels = 1;
	Wave->Duration = float(Pcm.Num()) / SampleRate;
	Wave->SoundGroup = SOUNDGROUP_Default;
	Wave->bLooping = false;
	Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));
	UGameplayStatics::PlaySound2D(W, Wave, Volume);
}

// Kerf.SaveUISounds: write the built-in sounds as .wav files into Saved/KerfCombat, to listen to or edit
static FAutoConsoleCommand GKfSaveUISounds(TEXT("Kerf.SaveUISounds"), TEXT("Save the built-in interface sounds as .wav files in Saved/KerfCombat"),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		auto Save = [](const TCHAR* Name, const TArray<int16>& Pcm)
		{
			TArray<uint8> F;
			auto U32 = [&F](uint32 V) { F.Append(reinterpret_cast<uint8*>(&V), 4); };
			auto U16 = [&F](uint16 V) { F.Append(reinterpret_cast<uint8*>(&V), 2); };
			const uint32 Bytes = Pcm.Num() * 2;
			F.Append((const uint8*)"RIFF", 4); U32(36 + Bytes); F.Append((const uint8*)"WAVEfmt ", 8);
			U32(16); U16(1); U16(1); U32(KfUISound::SampleRate); U32(KfUISound::SampleRate * 2); U16(2); U16(16);
			F.Append((const uint8*)"data", 4); U32(Bytes);
			F.Append(reinterpret_cast<const uint8*>(Pcm.GetData()), Bytes);
			const FString Path = FPaths::ProjectSavedDir() / TEXT("KerfCombat") / Name;
			const bool bOk = FFileHelper::SaveArrayToFile(F, *Path);
			UE_LOG(LogTemp, Display, TEXT("Kerf.SaveUISounds: %s %s"), bOk ? TEXT("wrote") : TEXT("could not write"), *FPaths::ConvertRelativePathToFull(Path));
		};
		Save(TEXT("WheelTick.wav"), KfUISound::Render(EKfUISound::Tick, 0));
		Save(TEXT("WheelTick_Higher.wav"), KfUISound::Render(EKfUISound::Tick, 4));
		Save(TEXT("WheelPick.wav"), KfUISound::Render(EKfUISound::Pick, 0));
		Save(TEXT("Rewind.wav"), KfUISound::Render(EKfUISound::Rewind, 0));
		Save(TEXT("Fuse.wav"), KfUISound::Render(EKfUISound::Fuse, 0));
	}));
