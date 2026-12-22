// Kerf Slicer - project-wide settings (Project Settings > Plugins > Kerf Slicer, saved to DefaultGame.ini).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "KfSlicerSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Kerf Slicer"))
class KERFSLICER_API UKfSlicerSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UKfSlicerSettings();
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	static const UKfSlicerSettings& Get() { return *GetDefault<UKfSlicerSettings>(); }

	// ---- pieces
	/** Most loose pieces alive at once. Past this, the smallest and oldest are removed first. */
	UPROPERTY(Config, EditAnywhere, Category = "Pieces", meta = (ClampMin = "1"))
	int32 MaxPieces = 200;

	/** Pieces bigger than this (cm^3) are removed only after every smaller piece. */
	UPROPERTY(Config, EditAnywhere, Category = "Pieces", meta = (ClampMin = "0"))
	float LargePieceVolume = 300000.f;

	/** Crumbs smaller than this (cm^3) disappear after CrumbLifetime seconds. 0 keeps them. */
	UPROPERTY(Config, EditAnywhere, Category = "Pieces", meta = (ClampMin = "0"))
	float CrumbVolume = 15.f;

	UPROPERTY(Config, EditAnywhere, Category = "Pieces", meta = (ClampMin = "0"))
	float CrumbLifetime = 8.f;

	/** Pieces that fall below this height are removed. */
	UPROPERTY(Config, EditAnywhere, Category = "Pieces")
	float KillZ = -3000.f;

	/** Whether loose pieces block pawns (a character can't walk through them). Off by default. With it on,
	 *  a piece held by a UKfGrabComponent passes through its holder until it is clear of them again. */
	UPROPERTY(Config, EditAnywhere, Category = "Pieces")
	bool bPiecesBlockPawns = false;

	// ---- physics
	/** Mass per volume, kg/cm^3 (0.0006 is a light wood or plastic). */
	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float Density = 0.0006f;

	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float MinMass = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float MaxMass = 4000.f;

	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float LinearDamping = 0.05f;

	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float AngularDamping = 0.15f;

	/** Caps how fast overlapping new pieces are pushed apart (cm/s), so a cut never explodes. */
	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float MaxDepenetrationVelocity = 150.f;

	/** Speed (cm/s) at which the two sides of a cut are pushed apart. */
	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (ClampMin = "0"))
	float SeparationSpeed = 60.f;

	/** Give just-cut siblings a short window in which they ignore each other (needs a free object channel). */
	UPROPERTY(Config, EditAnywhere, Category = "Physics")
	bool bUseFreshPieceChannel = false;

	/** An object channel nothing else uses (add one in Project Settings > Collision, e.g. "FreshPiece"). */
	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (EditCondition = "bUseFreshPieceChannel"))
	TEnumAsByte<ECollisionChannel> FreshPieceChannel = ECC_GameTraceChannel1;

	UPROPERTY(Config, EditAnywhere, Category = "Physics", meta = (EditCondition = "bUseFreshPieceChannel", ClampMin = "0"))
	float FreshPieceGrace = 0.25f;

	// ---- slicing
	/** Game-thread time per frame for turning finished cuts into meshes and bodies (at least one per frame). */
	UPROPERTY(Config, EditAnywhere, Category = "Slicing", meta = (ClampMin = "0"))
	float CommitBudgetMs = 4.f;

	/** UV scale of cut faces (world-projected; 1 = one UV unit per cm times this). */
	UPROPERTY(Config, EditAnywhere, Category = "Slicing", meta = (ClampMin = "0"))
	float CapUVScale = 0.01f;

	// ---- rewind
	/** Seconds the pieces of one cut take to fly back and fuse (each older cut takes another). */
	UPROPERTY(Config, EditAnywhere, Category = "Rewind", meta = (ClampMin = "0.05"))
	float RewindSeconds = 0.45f;

	/** How many cuts are remembered for the rewind; past it the oldest are forgotten (their pieces stay as they are). */
	UPROPERTY(Config, EditAnywhere, Category = "Rewind", meta = (ClampMin = "0"))
	int32 MaxCutRecords = 256;

	/** The glow of pieces flying back (emissive colour, HDR). */
	UPROPERTY(Config, EditAnywhere, Category = "Rewind")
	FLinearColor RewindGlow = FLinearColor(9.f, 4.6f, 1.1f);

	/** Draw the outline of each cut for a moment (also: console "Kerf.ShowCuts 1"). */
	UPROPERTY(Config, EditAnywhere, Category = "Debug")
	bool bShowCuts = false;
};
