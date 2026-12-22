// Kerf Slicer - the slicing service of a world.
//
// Everything that can be cut registers here (rigid pieces register themselves; your own IKfSliceable
// actors call RegisterSliceable). A cut is a request: the target snapshots its mesh, the slice runs on a
// worker thread, and the finished result is committed on the game thread within a per-frame budget.
// The subsystem also owns the material table (material ids on triangles -> materials, plus the material
// each one shows where it is cut open), the loose-piece limit, statistics and the cut events.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "KfSliceable.h"
#include "KfSliceSubsystem.generated.h"

class AKfDebris;
class UMaterialInterface;

USTRUCT(BlueprintType)
struct KERFSLICER_API FKfSliceStats
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 Cuts = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 LastFragments = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 LastTrisIn = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 LastTrisOut = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 LastLoops = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 LastHoles = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 LastRepaired = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") double LastSliceMs = 0;    // worker time
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") double LastLatencyMs = 0;  // request to commit
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") double LastCommitMs = 0;   // game-thread time
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 Pending = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") int32 Pieces = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") FString LastTarget;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FKfOnSliced, AActor*, Target, int32, Pieces, FVector, PlaneNormal);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKfOnPieceSpawned, AKfDebris*, Piece);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FKfOnRewound, AActor*, Restored);

/** A set of cuts that rewind together: everything cut out of one object (or lost by one character). */
struct KERFSLICER_API FKfRewindFamily
{
	int32 Root = INDEX_NONE;           // the oldest cut of a rigid object (its record id)
	TWeakObjectPtr<AActor> Whole;      // or: the character that lost the pieces
	bool IsSet() const { return Root != INDEX_NONE || Whole.IsValid(); }
	bool operator==(const FKfRewindFamily& O) const { return Root == O.Root && Whole == O.Whole; }
};

UCLASS()
class KERFSLICER_API UKfSliceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static UKfSliceSubsystem* Get(const UObject* WorldContext);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// ---- what can be cut
	void RegisterSliceable(AActor* Actor, IKfSliceable* Sliceable);
	void UnregisterSliceable(AActor* Actor);
	const TArray<TWeakObjectPtr<AActor>>& GetSliceables() const { return Sliceables; }
	IKfSliceable* AsSliceable(AActor* Actor) const;
	/** The first sliceable along a ray within MaxDist (cm), or null. */
	AActor* RayFirst(const FVector& Origin, const FVector& Dir, double MaxDist, double& OutDist, const AActor* Ignore = nullptr) const;

	// ---- cutting
	/** Queue a cut of Target by the world plane Dot(N, X) = D. False if it cannot be cut or is busy. */
	bool RequestSlice(AActor* Target, const FVector& N, double D);
	/** Cut Target along the plane through Point with normal Normal (world space). */
	UFUNCTION(BlueprintCallable, Category = "Kerf Slicer")
	bool SliceActor(AActor* Target, FVector PlanePoint, FVector PlaneNormal);

	// ---- loose pieces
	AKfDebris* SpawnPiece(const Kf::FFragment& Fragment, const FTransform& CutToWorld, const FVector& Velocity, const FVector& AngularVelocity, bool bFresh, bool bSimulate = true);
	/** A whole mesh (object space, origin anywhere) as a new rigid piece placed at Xf. */
	AKfDebris* SpawnMesh(Kf::FSlMesh&& Mesh, const FTransform& Xf, bool bSimulate = true);
	void NotePiece(AKfDebris* Piece);
	/** Loose pieces alive now (may hold stale entries until the next tick). */
	const TArray<TWeakObjectPtr<AKfDebris>>& GetPieces() const { return Pieces; }
	int32 NumPieces() const;
	/** Cuts queued or running. */
	int32 NumPending() const { return Jobs.Num(); }

	// ---- materials
	/** Id for a material on sliceable meshes; Interior is shown where it is cut open (null: the same material). */
	UFUNCTION(BlueprintCallable, Category = "Kerf Slicer")
	int32 RegisterMaterial(UMaterialInterface* Surface, UMaterialInterface* Interior = nullptr);
	/** Replace the whole table (ids = indices). Call it before anything registers materials, e.g. in StartPlay. */
	void SetMaterialTable(const TArray<UMaterialInterface*>& Materials, const TArray<int32>& InteriorOf, const TArray<int32>& Accessories);
	UMaterialInterface* MaterialFor(int32 Id) const;
	static UMaterialInterface* MaterialFor(const UObject* WorldContext, int32 Id);
	const TArray<int32>& InteriorTable() const { return InteriorOf; }
	const TArray<int32>& AccessoryList() const { return Accessories; }
	/** Fill the options every cut needs (materials, cap UVs) from the table and the settings. */
	void FillOptions(Kf::FSliceOptions& Opts) const;

	// ---- state
	UPROPERTY(BlueprintReadOnly, Category = "Kerf Slicer") FKfSliceStats Stats;
	TArray<TArray<FVector>> LastLoopsWorld;     // outline of the last cut (world)
	FVector LastCutWorldN = FVector::ZeroVector;
	float LastLoopsAge = 100.f;
	bool bShowCuts = false;

	// ---- rewind: every cut is remembered (what was cut, where, and the pieces it made), so it can be undone.
	// A step undoes the newest cuts of one family: their pieces glow, fly back along the way they came and
	// fuse into what was cut, put back exactly where it was cut. Step again for the cut before that, until
	// the object is whole. A character's pieces fly back to it last, wherever it is, and it is made whole
	// (IKfSliceable::KfRestoreWhole).
	/** The family Actor belongs to (a piece of something cut, or a character that lost pieces); unset if none. */
	FKfRewindFamily RewindFamilyOf(AActor* Actor) const;
	/** The family with a piece (or character) nearest the ray within Radius of it, up to MaxDist; unset if none. */
	FKfRewindFamily RewindFamilyNear(const FVector& Origin, const FVector& Dir, double MaxDist, double Radius, const AActor* Ignore = nullptr) const;
	/** Cuts of the family still to undo. */
	int32 RewindCutsLeft(const FKfRewindFamily& Family) const;
	/** Start undoing the newest cuts of the family. False if a step is running, a piece is being cut, or nothing is left. */
	bool RewindStep(const FKfRewindFamily& Family);
	/** A step is running (its pieces are in flight). */
	bool IsRewinding() const { return FlightT >= 0.f; }
	/** Centre of the pieces in flight (or of the family last stepped). */
	FVector GetRewindFocus() const { return RewindFocus; }
	/** Cuts remembered now. */
	int32 NumCutRecords() const { return Records.Num(); }
	/** Broadcast for each thing a rewind step made whole again (a fused piece, or the restored character). */
	UPROPERTY(BlueprintAssignable, Category = "Kerf Slicer") FKfOnRewound OnRewound;

	/** Broadcast once per committed cut that hit something. */
	UPROPERTY(BlueprintAssignable, Category = "Kerf Slicer") FKfOnSliced OnSliced;
	/** Broadcast for every new loose piece (cut parts and spawned props). */
	UPROPERTY(BlueprintAssignable, Category = "Kerf Slicer") FKfOnPieceSpawned OnPieceSpawned;

private:
	void ProcessJobs();
	void EnforcePieceLimit();

	// one remembered cut
	struct FCutRecord
	{
		int32 Id = 0;
		int32 Parent = INDEX_NONE;       // the cut that made the thing this cut took apart
		int32 ParentSlot = INDEX_NONE;   // which of that cut's pieces it was
		TWeakObjectPtr<AActor> Source;   // what was cut
		bool bPiece = false;             // a loose piece (it went; it is rebuilt from what is kept here)
		TSharedPtr<Kf::FSlMesh, ESPMode::ThreadSafe> Geo;
		Kf::FHull Hull;
		double Volume = 0;
		FTransform Xf;                   // where it was when it was cut
		bool bSimulating = true, bPiecesSimulate = true;
		TArray<FName> Tags;
		FVector Anchor = FVector::ZeroVector;   // a character's rewind anchor when it was cut
		TArray<TWeakObjectPtr<AKfDebris>> Pieces;
		TArray<FTransform> Birth;        // where each piece appeared
	};
	TArray<FCutRecord> Records;
	int32 NextRecordId = 1;
	FCutRecord* Recording = nullptr;   // the cut being applied: pieces spawned now are its
	TMap<TObjectKey<AActor>, FIntPoint> PieceOwner;   // piece -> (record id, slot)
	FCutRecord* FindRecord(int32 Id);
	const FCutRecord* FindRecord(int32 Id) const;
	int32 RootOf(int32 Id) const;
	bool InFamily(const FCutRecord& R, const FKfRewindFamily& F) const;
	FKfRewindFamily FamilyOfRecord(int32 Id) const;
	void ForgetRecord(int32 Id);
	void PruneRecords();
	void TickRewind(float Dt);
	void FinishRewind();
	// the step in flight
	struct FFlight { TWeakObjectPtr<AKfDebris> Piece; FTransform From; int32 Record = 0; int32 Slot = 0; };
	TArray<FFlight> Flights;
	TArray<int32> FlightRecords;
	TWeakObjectPtr<AActor> FlightWhole;   // set when this step ends in a character made whole
	float FlightT = -1.f, FlightLen = 0.45f;
	FVector RewindFocus = FVector::ZeroVector;
	UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> GlowMat;

	TArray<TWeakObjectPtr<AActor>> Sliceables;
	TMap<TObjectKey<AActor>, IKfSliceable*> SliceableOf;
	TArray<FKfSliceJobPtr> Jobs;
	TArray<TWeakObjectPtr<AKfDebris>> Pieces;

	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Materials;
	TArray<int32> InteriorOf;
	TArray<int32> Accessories;
	TMap<TPair<TObjectKey<UMaterialInterface>, TObjectKey<UMaterialInterface>>, int32> MaterialIds;
};
