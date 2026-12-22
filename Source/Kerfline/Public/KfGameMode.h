// Kerfline - game mode: builds the level (the subway tunnel from the Modular Subway Tunnels pack, or the
// code-built relay station without it) or plays on a premade map as it is (KfPremade.cpp: by default
// the Alien Biomass showcase level, else the Megastructure Sci-Fi World one), owns the materials and runs the enemy waves. Slicing itself is the Kerf Slicer plugin's (UKfSliceSubsystem); the forwarders below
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
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// ---- a premade map: any map outside /Game/Maps, played as it was built (KfPremade.cpp)
	static const TCHAR* const PremadeMap;            // opened instead of the subway when its pack is present
	static const TCHAR* const PremadeFallback;       // the one opened when PremadeMap's pack is not (or with -KfMegastructure)
	static const TCHAR* ChosenPremadeMap();          // the premade map to open, or null if neither pack is here
	static bool IsPremadeMap(const UWorld* World);
	bool IsPremadeLevel() const { return bPremade; }
	bool IsNavReady() const { return bNavReady; }
	const FBox& GetLevelBox() const { return LevelBox; }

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
	UFUNCTION(Exec) void KfKillAll();      // dev: every Hollow standing dies (as if shot): the wave goes on as in play
	UFUNCTION(Exec) void KfBloodGallery(); // dev: every one-shot blood system in a row, with screenshots
	UFUNCTION(Exec) void KfSaveStart();    // premade map: you start where you stand now, facing the same way (saved per map)
	UFUNCTION(Exec) void KfClearStart();   // premade map: back to the map's default start
	// a command given while this mode is still leaving the entry map (-ExecCmds runs there): it is run
	// again in the level that opens
	static FString PendingExec;
	bool IsLeaving() const { return bLeaving; }

	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

private:
	void BuildMaterials();
	void BuildLevel();
	void SpawnProps();
	void SpawnSubwayProps(const class AKfSubway* Subway);
	void UpdateWaves(float Dt);
	void SmokeTick(float Dt);
	// premade map
	bool bPremade = false, bLeaving = false, bNavReady = false;
	FBox LevelBox = FBox(ForceInit);
	FBox PlayBox = FBox(ForceInit);       // the walkable part: the floor and stair pieces (what the navmesh covers)
	double PremadeFallZ() const;          // below this you have fallen off the level
	bool PremadeStartFor(FTransform& Out, bool& bSaved) const;   // a start set for this map (Config/DefaultGame.ini, or KfSaveStart: bSaved)
	int32 PremadeMeshes = 0, PremadeSolid = 0, PremadeExact = 0, PremadeRescues = 0, PremadePassThrough = 0;
	float NavWait = 0, SafeTimer = 0;
	FVector SafeSpot = FVector::ZeroVector;
	FVector PremadeStartSpot = FVector::ZeroVector;
	// Hollows that cannot get to you (wedged in a cave's growths, or where no path leads) are sent again
	struct FKfHollowWatch { FVector Pos = FVector::ZeroVector; float Still = 0.f, Total = 0.f; bool bSeen = false; };
	TMap<TWeakObjectPtr<class AKfHollow>, FKfHollowWatch> HollowWatch;
	void RecycleStuckHollows(float Dt);
	int32 PremadeRecycled = 0;   // where you started: the Hollows spawn well away from it
	FDelegateHandle SpawnedHandle;
	// the map's doors: they slide up while you or a Hollow is near and close again after
	struct FKfDoor { TWeakObjectPtr<AActor> Door; FVector Closed, Open, Centre; double Reach = 350.0; float T = 0.f; };
	TArray<FKfDoor> Doors;
	void SetupPremadeDoors();
	void TickPremadeDoors(float Dt);
	bool ShouldOpenPremade() const;
	void SetupPremadeLevel();
	void SpawnPremadeProps();
	bool PickPremadeSpawn(FVector& Out) const;
	void TickPremade(float Dt);
	void PremadeSmokeTick(float Dt);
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
