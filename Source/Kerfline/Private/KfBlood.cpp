// Kerfline - blood on the ground (see KfBlood.h).
#include "KfBlood.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Misc/PackageName.h"
#include "Misc/CommandLine.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NiagaraWorldManager.h"
#include "NiagaraComponentPool.h"

namespace KfBlood
{
	const FName FleshTag(TEXT("KfFlesh"));

	namespace
	{
		const TCHAR* PackDir = TEXT("/Game/Vefects/VFX_Free_Blood/VFX/Particles/Once/");
		enum ESys { Streak, Splatter, Pool, SysCount };
		const TCHAR* SysNames[SysCount] = {
			TEXT("NS_Blood_Splat_Directional_01_Floor_Once"),       // a streak along its X (drops thrown on)
			TEXT("NS_Blood_Splat_Directional_01_Floor_Extra_Once"), // a splattered stain along the spray
			TEXT("NS_Blood_Splat_02_Floor_Rot_Once") };             // a round pool

		constexpr int32 MaxLive = 64;     // stains on the ground at once: past it, the oldest dries up
		constexpr int32 MaxPerFrame = 3;  // laid per frame: a cut's stains go down over a few frames, not in the cut's own
		constexpr int32 MaxQueued = 24;
		const uint32 PrimeSize[] = { 24, 16, 16 };   // components made at load, per system (reused from then on)
		constexpr float StainLife = 10.f; // seconds a stain stays

		struct FState
		{
			bool bTried = false, bOk = false, bWarm = false;
			struct FPending { TWeakObjectPtr<UWorld> World; int32 Which = 0; FVector At; FRotator Rot; float Scale = 1; bool bMinor = false; };
			TArray<FPending> Queue;
			UNiagaraSystem* Sys[SysCount] = {};
			TArray<TWeakObjectPtr<UNiagaraComponent>> Live;   // oldest first
			int32 Splats = 0;
		};
		FState& S() { static FState St; return St; }

		// what blood costs (the stress run): longest single call, and its kind
		double GMaxMs = 0, GTotalMs = 0;
		const TCHAR* GMaxWhat = TEXT("");
		struct FTimed
		{
			const TCHAR* What; double T0 = FPlatformTime::Seconds();
			explicit FTimed(const TCHAR* W) : What(W) {}
			~FTimed()
			{
				const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
				GTotalMs += Ms;
				if (Ms > GMaxMs) { GMaxMs = Ms; GMaxWhat = What; }
			}
		};

		bool Load()
		{
			FState& St = S();
			if (St.bTried) return St.bOk;
			St.bTried = true;
			if (FParse::Param(FCommandLine::Get(), TEXT("KfNoBlood"))) return false;
			if (!FPackageName::DoesPackageExist(FString(PackDir) + SysNames[0])) return false;
			St.bOk = true;
			for (int32 i = 0; i < SysCount; ++i)
			{
				St.Sys[i] = LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("%s%s.%s"), PackDir, SysNames[i], SysNames[i]));
				if (St.Sys[i]) St.Sys[i]->AddToRoot(); else St.bOk = false;
			}
			UE_LOG(LogTemp, Display, TEXT("Blood: %s"), St.bOk ? TEXT("Vefects free blood pack") : TEXT("pack incomplete, no blood"));
			return St.bOk;
		}

		void Prune()
		{
			S().Live.RemoveAll([](const TWeakObjectPtr<UNiagaraComponent>& W) { return !W.IsValid() || !W->IsActive(); });
		}

		// room for one more? Past the cap the oldest stain goes, unless this one is only a drop (bMinor)
		bool Room(bool bMinor)
		{
			FState& St = S();
			Prune();
			if (St.Live.Num() < MaxLive) return true;
			if (bMinor) return false;
			if (UNiagaraComponent* Old = St.Live[0].Get()) Old->DeactivateImmediate();
			St.Live.RemoveAt(0);
			return true;
		}

		// the floor where blood leaving From is thrown Throw (horizontal) lands; a wall in the way stops it short
		bool Floor(UWorld* W, const FVector& From, const FVector& Throw, const AActor* Victim, FHitResult& Out)
		{
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfBlood), false, Victim);
			const FCollisionObjectQueryParams Types(ECC_WorldStatic);
			const FVector Start = From + FVector(0, 0, 15);   // a body lying on the floor: start above it
			FVector Land = Start + Throw;
			FHitResult H;
			if (!Throw.IsNearlyZero() && W->LineTraceSingleByObjectType(H, Start, Land, Types, Q))
				Land = FVector(H.Location) - Throw.GetSafeNormal() * 12.0;
			if (!W->LineTraceSingleByObjectType(Out, Land, Land - FVector(0, 0, 600), Types, Q)) return false;
			return Out.ImpactNormal.Z > 0.6;   // ground only: not a wall, not a steep slope
		}

		// a stain lying on the ground at H, its X along Along: queued, laid by Tick
		bool Stain(UWorld* W, ESys Which, const FHitResult& H, const FVector& Along, float Scale, bool bMinor)
		{
			FState& St = S();
			if (!St.Sys[Which]) return false;
			if (St.Queue.Num() >= MaxQueued)
			{
				if (bMinor) return false;
				const int32 Drop = St.Queue.IndexOfByPredicate([](const FState::FPending& Q) { return Q.bMinor; });
				St.Queue.RemoveAt(Drop == INDEX_NONE ? 0 : Drop);
			}
			const FVector N(H.ImpactNormal);
			FVector X = FVector::VectorPlaneProject(Along, N);
			if (X.SizeSquared() < 1e-6) X = FVector::VectorPlaneProject(FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0), N);
			if (X.SizeSquared() < 1e-6) { FVector Y; N.FindBestAxisVectors(X, Y); }
			St.Queue.Add({ W, (int32)Which, FVector(H.ImpactPoint) + N * 1.0, FRotationMatrix::MakeFromZX(N, X.GetSafeNormal()).Rotator(), Scale, bMinor });
			++St.Splats;
			return true;
		}

		bool Lay(const FState::FPending& Q)
		{
			FState& St = S();
			UWorld* W = Q.World.Get();
			if (!W || !Room(Q.bMinor)) return false;
			UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(W, St.Sys[Q.Which], Q.At, Q.Rot,
				FVector(Q.Scale), true, false, ENCPoolMethod::AutoRelease);
			if (!C) return false;
			// pooled components keep the last user's values: always set them
			C->SetVariableFloat(TEXT("User.Lifetime Max"), StainLife);
			C->SetVariableFloat(TEXT("User.Lifetime Min"), StainLife * 0.75f);
			C->Activate(true);
			St.Live.Add(C);
			return true;
		}

		UWorld* WorldOf(const UObject* Ctx)
		{
			return GEngine && Ctx ? GEngine->GetWorldFromContextObject(Ctx, EGetWorldErrorMode::ReturnNull) : nullptr;
		}

		FVector Flat(const FVector& V)
		{
			const FVector F(V.X, V.Y, 0);
			return F.GetSafeNormal();
		}
	}

	bool IsAvailable() { return Load(); }

	void Tick()
	{
		FState& St = S();
		if (St.Queue.Num() == 0) return;
		FTimed Tm(TEXT("laying stains"));
		const int32 N = FMath::Min(MaxPerFrame, St.Queue.Num());
		for (int32 i = 0; i < N; ++i) Lay(St.Queue[i]);
		St.Queue.RemoveAt(0, N);
	}
	bool IsWarm() { return S().bWarm; }

	void Hit(const UObject* Ctx, const FVector& Point, const FVector& Dir, float Strength, const AActor* Victim)
	{
		UWorld* W = WorldOf(Ctx);
		if (!W || !Load()) return;
		FTimed Tm(TEXT("hit"));
		Strength = FMath::Clamp(Strength, 0.1f, 1.f);
		const FVector D = Flat(Dir);
		FHitResult H;
		// thrown on along the blow: a splatter on the floor behind the victim
		if (Floor(W, Point, D * (35.0 + 75.0 * Strength), Victim, H))
			Stain(W, Splatter, H, D, 0.35f + 0.45f * Strength, false);
		// a heavy one bleeds where it stands too
		if (Strength >= 0.6f && Floor(W, Point, FVector::ZeroVector, Victim, H))
			Stain(W, Pool, H, D, 0.25f + 0.3f * Strength, true);
	}

	void Cut(const UObject* Ctx, const FVector& Point, const FVector& N, float Strength, const AActor* Victim)
	{
		UWorld* W = WorldOf(Ctx);
		if (!W || !Load()) return;
		FTimed Tm(TEXT("cut"));
		Strength = FMath::Clamp(Strength, 0.1f, 1.f);
		FHitResult H;
		// it pours out under the cut
		if (Floor(W, Point, FVector::ZeroVector, Victim, H))
			Stain(W, Pool, H, FVector::ZeroVector, 0.4f + 0.35f * Strength, false);
		// and is flung off both faces
		const FVector Side = Flat(N);
		for (const double Sg : { 1.0, -1.0 })
		{
			const FVector D = Side.IsNearlyZero() ? Flat(FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0)) : Side * Sg;
			if (Floor(W, Point, D * (30.0 + 40.0 * Strength), Victim, H))
				Stain(W, Streak, H, D, 0.3f + 0.3f * Strength, true);
		}
	}

	void Spurt(const UObject* Ctx, const FVector& Point, const FVector& Dir, float Strength, const AActor* Victim)
	{
		UWorld* W = WorldOf(Ctx);
		if (!W || !Load()) return;
		FTimed Tm(TEXT("spurt"));
		Strength = FMath::Clamp(Strength, 0.1f, 1.f);
		FVector D = Flat(Dir);
		if (D.IsNearlyZero()) D = Flat(FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), 0));
		FHitResult H;
		if (Floor(W, Point, D * FMath::FRandRange(10.f, 45.f), Victim, H))
			Stain(W, Streak, H, D, 0.15f + 0.2f * Strength, true);
	}

	int32 Prewarm(const UObject* Ctx, const FVector& At)
	{
		FState& St = S();
		UWorld* W = WorldOf(Ctx);
		if (St.bWarm || !W || !Load()) return 0;
		St.bWarm = true;
		const double T0 = FPlatformTime::Seconds();
		int32 Systems = 0, Materials = 0;
		UNiagaraComponentPool* Pool = nullptr;
		if (FNiagaraWorldManager* WM = FNiagaraWorldManager::Get(W)) Pool = WM->GetComponentPool();
		for (int32 i = 0; i < SysCount; ++i)
		{
			UNiagaraSystem* Sys = St.Sys[i];
#if WITH_EDITORONLY_DATA
			Sys->WaitForCompilationComplete(true, false);   // the editor compiles its scripts on demand
#endif
			// made now, reused from then on: a wound takes a component from the pool instead of building one
			Sys->MaxPoolSize = FMath::Max<uint32>(Sys->MaxPoolSize, MaxLive);
			Sys->PoolPrimeSize = FMath::Max<uint32>(Sys->PoolPrimeSize, PrimeSize[i]);
			if (Pool) Pool->PrimePool(Sys, W);
			// drawn once, a hundredth of its size, where the camera looks: makes its render states now
			// (and seeds the component pool); gone in a moment
			UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(W, Sys, At, FRotator(90, 0, 0), FVector(0.01f), true, false, ENCPoolMethod::AutoRelease);
			if (!C) continue;
			C->SetVariableFloat(TEXT("User.Lifetime Max"), 0.3f);
			C->SetVariableFloat(TEXT("User.Lifetime Min"), 0.2f);
			C->Activate(true);
			++Systems;
#if WITH_EDITOR
			// and its materials' shaders, finished now (cooked games have them already)
			TArray<UMaterialInterface*> Used;
			C->GetUsedMaterials(Used);
			for (UMaterialInterface* M : Used)
				if (M)
					if (FMaterialResource* R = M->GetMaterialResource(GMaxRHIShaderPlatform))
					{
						R->FinishCompilation();
						++Materials;
					}
#endif
		}
		UE_LOG(LogTemp, Display, TEXT("Blood: warmed %d systems, %d materials, pools primed (%d+%d+%d) in %.0f ms"), Systems, Materials,
			PrimeSize[0], PrimeSize[1], PrimeSize[2], (FPlatformTime::Seconds() - T0) * 1000.0);
		return Systems;
	}

	int32 SplatCount() { return S().Splats; }
	FString CostReport(bool bReset)
	{
		const FString R = FString::Printf(TEXT("blood %.2f ms in all, longest %.2f ms (%s), %d showing"), GTotalMs, GMaxMs, GMaxWhat, LiveCount());
		if (bReset) { GTotalMs = GMaxMs = 0; GMaxWhat = TEXT(""); }
		return R;
	}
	int32 LiveCount() { Prune(); return S().Live.Num(); }
}
