// Kerfline - game mode: builds the level (the subway tunnel from the Modular Subway Tunnels pack, or the
// code-built relay station without it), owns the materials and runs the enemy waves. Slicing itself is the Kerf Slicer plugin's (UKfSliceSubsystem); the forwarders below
// keep the demo code short.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "KfSliceable.h"
#include "KfSliceSubsystem.h"
#include "KfGameMode.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class AKfDebris;
class AKfHollow;
class UPointLightComponent;

UCLASS()
class KERFLINE_API AKfGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AKfGameMode();

	static UMaterialInterface* MaterialFor(const UObject* WorldContext, int32 Mat);
	static UMaterialInstanceDynamic* MakeMaterial(UObject* Outer, int32 Mat);
	static AKfGameMode* Get(const UObject* WorldContext);

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// ---- slicing (forwarders to UKfSliceSubsystem)
	UKfSliceSubsystem* Slicer() const;
	// blood for severed limbs cut again: the pieces of a flesh target are flesh too
	UFUNCTION() void HandleSliced(AActor* Target, int32 Pieces, FVector PlaneNormal);
	UFUNCTION() void HandlePieceSpawned(AKfDebris* Piece);
	TArray<TWeakObjectPtr<AKfDebris>> FreshPieces;   // spawned by the cut being committed right now
	FKfSliceStats& Stats() const;
	const TArray<TWeakObjectPtr<AActor>>& GetSliceables() const;
	static class IKfSliceable* AsSliceable(AActor* A);
	// Queue a cut of Target by the world plane Dot(N, X) = D. Returns false if the target is busy.
	bool RequestSlice(AActor* Target, const FVector& N, double D);
	AKfDebris* SpawnPiece(const Kf::FFragment& Fr, const FTransform& CutToWorld, const FVector& Velocity, const FVector& AngularVelocity, bool bFresh);

	// ---- game state
	void AddKill() { ++Kills; }
	// dead Hollows simulating as ragdolls right now; past the cap a body skips straight to its rigid piece
	int32 ActiveRagdolls = 0;
	static constexpr int32 MaxRagdolls = 8;
	void AddSevered(int32 N) { Severed += N; }
	int32 Kills = 0, Severed = 0, Wave = 0;
	float WaveBanner = 0;

	UFUNCTION(Exec) void KfSmoke();       // automated runtime check (logs results, then quits)
	UFUNCTION(Exec) void KfStress();     // stress run: 8 enemies, full debris, timed phases (logs KFSTRESS lines)
	UFUNCTION(Exec) void KfSpawnHollow();
	UFUNCTION(Exec) void KfNextWave();
	UFUNCTION(Exec) void KfBloodGallery(); // dev: every one-shot blood system in a row, with screenshots

	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

private:
	void BuildMaterials();
	void BuildLevel();
	void SpawnProps();
	void SpawnSubwayProps(const class AKfSubway* Subway);
	void UpdateWaves(float Dt);
	void SmokeTick(float Dt);
	void StressTick(float Dt);
	void StressReport(const TCHAR* Phase);

	TArray<FVector> SpawnPoints;
	TArray<FVector> EntryPoints;     // per spawn point: where a monster walks first (zero: straight at the player)
	bool bSubway = false;
	double LevelHalfLen = 3200, LevelHalfWidth = 2000;
	class AKfHollow* SpawnHollowAt(int32 SpawnIndex, const FVector& Offset = FVector::ZeroVector);
	struct FFlicker { TWeakObjectPtr<UPointLightComponent> Light; float Base; float Phase; };
	TArray<FFlicker> Flickers;
	float WaveTimer = 3.f;
	int32 ToSpawn = 0;
	float SpawnTimer = 0;
	double Time = 0;
	bool bReloadHandled = false;
	int32 BlocksBuilt = 0;

	// smoke test state
	int32 SmokeStep = -1;
	int32 SmokeFrames = 0;
	int32 SmokeHover0 = 0, SmokePick0 = 0;
	float SmokeTimer = 0;
	TArray<FString> SmokeLog;
	int32 SmokeFailures = 0;
	FVector SmokeO = FVector::ZeroVector, SmokeC = FVector::ForwardVector, SmokeN = FVector::UpVector;
	FRotator SmokeViewRot = FRotator::ZeroRotator;

	// stress run state
	int32 StressPhase = -1;
	float StressTimer = 0, StressFire = 0;
	int32 StressCuts0 = 0;
	TArray<double> StressFrameMs, StressGameMs, StressRenderMs, StressGpuMs;
};
