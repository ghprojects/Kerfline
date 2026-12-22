// Kerfline - playing on a premade map: any map outside /Game/Maps, kept exactly as it was built. By
// default that is the Alien Biomass pack's showcase level (a lab), opened instead of the subway when
// the pack is in the project; without it, or with -KfMegastructure, the Megastructure Sci-Fi World's
// (-KfSubway or -KfStation stays on the built levels).
//
// Nothing of the map is moved, hidden or walled off. What the game adds:
// * Collision that is the visible geometry (complex as simple) on every level mesh that already
//   blocks the player, so every floor, ramp, ledge, arch and doorway you can see can be walked, and no
//   rough collision box closes an opening.
// * A navmesh built while you play, for 60 m around you wherever you go (a bounds volume sized to the
//   level, and a navigation invoker on the player: a whole kilometre-sized structure would take
//   minutes), which the Hollows follow to reach you: round walls, up ramps, along bridges, onto other
//   floors.
// * Hollows spawning near you wherever you are (on the navmesh, reachable, out of sight if possible).
// * Doors that open: a map's door pieces (BP_door actors, plain meshes) slide up out of the way while
//   you or a Hollow is near, and close again after; the navmesh runs through them.
// * A few cuttable props around the start.
// * A safety net only under the whole level: fall off the structure and you are put back on the last
//   solid ground you stood on (the map's kill height is moved below it).
#include "KfGameMode.h"
#include "KfDebris.h"
#include "KfHollow.h"
#include "KfPlayer.h"
#include "KfMeshes.h"
#include "KfHealthComponent.h"
#include "SlicerCore.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationInvokerComponent.h"
#include "Components/BrushComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/ConfigCacheIni.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogKfPremade, Log, All);

using namespace Kf;

const TCHAR* const AKfGameMode::PremadeMap = TEXT("/Game/Alien_Biomass/Level/L_Showcase_level_");
const TCHAR* const AKfGameMode::PremadeFallback = TEXT("/Game/Megastructure_Scifi_World/Level/L_Showcase_level");

const TCHAR* AKfGameMode::ChosenPremadeMap()
{
	const bool bMega = FParse::Param(FCommandLine::Get(), TEXT("KfMegastructure"));
	const TCHAR* const First = bMega ? PremadeFallback : PremadeMap;
	const TCHAR* const Second = bMega ? PremadeMap : PremadeFallback;
	if (FPackageName::DoesPackageExist(First)) return First;
	if (FPackageName::DoesPackageExist(Second)) return Second;
	return nullptr;
}

bool AKfGameMode::IsPremadeMap(const UWorld* World)
{
	if (!World) return false;
	const FString Pkg = World->GetOutermost()->GetName();
	return !Pkg.StartsWith(TEXT("/Game/Maps/")) && !Pkg.StartsWith(TEXT("/Engine/")) && !Pkg.StartsWith(TEXT("/Temp/"));
}

bool AKfGameMode::ShouldOpenPremade() const
{
	const UWorld* W = GetWorld();
	if (!W || W->IsPlayInEditor() || IsPremadeMap(W)) return false;   // Play in the editor plays the open map
	const TCHAR* Cmd = FCommandLine::Get();
	if (FParse::Param(Cmd, TEXT("KfStation")) || FParse::Param(Cmd, TEXT("KfSubway"))) return false;
	if (FCString::Stristr(Cmd, TEXT("/Game/Maps/"))) return false;      // a built level asked for by name
	return ChosenPremadeMap() != nullptr;
}

void AKfGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (SpawnedHandle.IsValid() && GetWorld()) GetWorld()->RemoveOnActorSpawnedHandler(SpawnedHandle);
	SpawnedHandle.Reset();
	Super::EndPlay(Reason);
}

namespace
{
	bool IsLevelGeometry(const AActor* A)
	{
		return A && !A->IsA<APawn>() && !A->IsA<AKfDebris>() && !A->IsA<AController>();
	}

	// the floor under P (within Down below it), or false
	bool FloorUnder(const UWorld* W, const FVector& P, double Down, FHitResult& Hit)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPremadeFloor), true);
		return W->LineTraceSingleByChannel(Hit, P, P - FVector(0, 0, Down), ECC_Pawn, Q) && Hit.ImpactNormal.Z > 0.7;
	}
}

void AKfGameMode::SetupPremadeLevel()
{
	UWorld* W = GetWorld();
	bPremade = true;
	bSubway = false;
	SpawnPoints.Reset(); EntryPoints.Reset();
	LevelBox = FBox(ForceInit);
	PlayBox = FBox(ForceInit);

	// 1. the level's geometry. A mesh that already blocks the player gets collision that is exactly its
	//    triangles; meshes without collision (lamps' glow, decals, the sky) are left as they are.
	TSet<UBodySetup*> Exact;
	TArray<UStaticMeshComponent*> Changed;
	// pieces this map has set to be walked through ([Kerfline.PremadePassThrough] in DefaultGame.ini:
	// the map = actor names, comma separated)
	TSet<FString> PassThrough;
	{
		FString List;
		if (GConfig && GConfig->GetString(TEXT("Kerfline.PremadePassThrough"), *W->GetOutermost()->GetName(), List, GGameIni))
		{
			TArray<FString> Names;
			List.ParseIntoArray(Names, TEXT(","), true);
			for (FString& N : Names) PassThrough.Add(N.TrimStartAndEnd());
		}
	}
	PremadePassThrough = 0;
	// meshes the map simulates (loose props that fall and roll) keep their simple collision: physics
	// cannot simulate exact triangles
	TSet<const UStaticMesh*> Simulated;
	for (TActorIterator<AActor> It(W); It; ++It)
	{
		TInlineComponentArray<UStaticMeshComponent*> Comps(*It);
		for (UStaticMeshComponent* C : Comps) if (C && C->GetStaticMesh() && C->BodyInstance.bSimulatePhysics) Simulated.Add(C->GetStaticMesh());
	}
	for (TActorIterator<AActor> It(W); It; ++It)
	{
		if (!IsLevelGeometry(*It)) continue;
		TInlineComponentArray<UStaticMeshComponent*> Comps(*It);
		for (UStaticMeshComponent* C : Comps)
		{
			UStaticMesh* M = C ? C->GetStaticMesh() : nullptr;
			if (!M) continue;
			++PremadeMeshes;
			if (PassThrough.Contains(It->GetName()))
			{
				// set for this map to be walked through (a growth lying across a walkway): seen, shot at,
				// but not in the way of you or the Hollows, nor of the navmesh
				C->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
				C->SetCanEverAffectNavigation(false);
				++PremadePassThrough;
				continue;
			}
			const FBox B = C->Bounds.GetBox();
			if (!B.IsValid || B.GetSize().GetMax() > 300000.0) continue;   // a sky dome or backdrop is not ground
			if (C->GetCollisionEnabled() == ECollisionEnabled::NoCollision) continue;
			if (C->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block) continue;
			++PremadeSolid;
			// the level's extent: not small loose pieces (a flask that ended up 300 m under the map)
			if (B.GetSize().GetMax() >= 300.0 && C->Mobility != EComponentMobility::Movable) LevelBox += B;
			// where you walk: the floor and stair pieces (not the floor lamps)
			const FString Mn = M->GetName();
			if ((Mn.Contains(TEXT("floor")) || Mn.Contains(TEXT("stair"))) && !Mn.Contains(TEXT("lamp"))) PlayBox += B;
			UBodySetup* BS = M->GetBodySetup();
			if (BS && BS->CollisionTraceFlag != CTF_UseComplexAsSimple && !Exact.Contains(BS) && !Simulated.Contains(M))
			{
				Exact.Add(BS);
				BS->CollisionTraceFlag = CTF_UseComplexAsSimple;
				BS->InvalidatePhysicsData();
				BS->CreatePhysicsMeshes();
			}
			if (BS && Exact.Contains(BS)) Changed.Add(C);
		}
	}
	for (UStaticMeshComponent* C : Changed) C->RecreatePhysicsState();
	if (FParse::Param(FCommandLine::Get(), TEXT("KfLevelReport")))
	{
		// what the map holds: actors by class, meshes by asset (count, where), cameras and lights
		TMap<FString, int32> ByClass;
		TMap<FString, TPair<int32, FBox>> ByMesh;
		for (TActorIterator<AActor> It(W); It; ++It)
		{
			ByClass.FindOrAdd(It->GetClass()->GetName())++;
			const FString Cls = It->GetClass()->GetName();
			if (Cls.Contains(TEXT("Camera")) || Cls.Contains(TEXT("Light")) || Cls.Contains(TEXT("BP_")) || Cls.Contains(TEXT("Volume")) || Cls.Contains(TEXT("Fog")) || Cls.Contains(TEXT("Sky")))
				UE_LOG(LogKfPremade, Display, TEXT("KFREPORT actor %s (%s) at %s rot %s"), *It->GetName(), *Cls, *It->GetActorLocation().ToCompactString(), *It->GetActorRotation().ToCompactString());
			TInlineComponentArray<UStaticMeshComponent*> Comps(*It);
			for (UStaticMeshComponent* C : Comps)
				if (C && C->GetStaticMesh())
				{
					TPair<int32, FBox>& E = ByMesh.FindOrAdd(C->GetStaticMesh()->GetName(), TPair<int32, FBox>(0, FBox(ForceInit)));
					E.Key++; E.Value += C->Bounds.GetBox();
					if (C->GetCollisionEnabled() == ECollisionEnabled::NoCollision) UE_LOG(LogKfPremade, Display, TEXT("KFREPORT no collision: %s %s"), *C->GetStaticMesh()->GetName(), *C->Bounds.GetBox().ToString());
				}
		}
		for (const auto& E : ByClass) UE_LOG(LogKfPremade, Display, TEXT("KFREPORT class %s x%d"), *E.Key, E.Value);
		for (const auto& E : ByMesh)
		{
			UE_LOG(LogKfPremade, Display, TEXT("KFREPORT mesh %s x%d  size %s  span %s"), *E.Key, E.Value.Key,
				*E.Value.Value.GetSize().ToCompactString(), *E.Value.Value.ToString());
		}
	}
	PremadeExact = Exact.Num();

	// 2. where you start: the map's own player start; else open, flat floor on the map's floor pieces
	//    (meshes named "floor", or anything solid without them), nearest where the map was framed from
	//    (its post-process volume or a camera), facing into the level
	FTransform Start(FRotator::ZeroRotator, LevelBox.IsValid ? LevelBox.GetCenter() : FVector(0, 0, 200));
	APlayerStart* PS = nullptr;
	for (TActorIterator<APlayerStart> It(W); It; ++It) { PS = *It; break; }
	FTransform Set;
	bool bSaved = false;
	const bool bSet = !PS && PremadeStartFor(Set, bSaved);
	if (PS) Start = FTransform(FRotator(0, PS->GetActorRotation().Yaw, 0), PS->GetActorLocation());
	else if (bSet && bSaved)
	{
		// where you stood when you saved it: on the floor under that spot
		FHitResult Hit;
		const FVector At = Set.GetLocation();
		Start = FTransform(FRotator(0, Set.Rotator().Yaw, 0), FloorUnder(W, At + FVector(0, 0, 150), 450.0, Hit) ? Hit.ImpactPoint + FVector(0, 0, 120) : At);
		W->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Start);
	}
	else if (LevelBox.IsValid)
	{
		FBox FloorBox(ForceInit);
		for (TActorIterator<AActor> It(W); It; ++It)
		{
			if (!IsLevelGeometry(*It)) continue;
			TInlineComponentArray<UStaticMeshComponent*> Comps(*It);
			for (UStaticMeshComponent* C : Comps)
				if (C && C->GetStaticMesh() && C->GetStaticMesh()->GetName().Contains(TEXT("floor")) && C->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
					FloorBox += C->Bounds.GetBox();
		}
		FBox Area = FloorBox.IsValid ? FloorBox : LevelBox;
		FVector Frame = Area.GetCenter();
		if (bSet)
		{
			// the project's start for this map: the open floor nearest it, within 12 m round it and up to
			// 3.5 m under it (traced from just above it, so never on a roof or a table top)
			Frame = Set.GetLocation();
			Area = FBox(Frame - FVector(1200.0, 1200.0, 250.0), Frame + FVector(1200.0, 1200.0, -100.0));
		}
		for (TActorIterator<AActor> It(W); It && !bSet; ++It)
		{
			const FString Cls = It->GetClass()->GetName();
			if ((Cls.Contains(TEXT("PostProcessVolume")) || Cls.Contains(TEXT("CameraActor"))) && Area.ExpandBy(2000.0).IsInside(It->GetActorLocation())) { Frame = It->GetActorLocation(); break; }
		}
		// open floor: a floor hit with floor all round it at the same height, and room to stand
		auto Open = [W](const FVector& Hit)
		{
			FHitResult H;
			for (int32 k = 0; k < 8; ++k)
			{
				const double A = k * UE_PI / 4;
				if (!FloorUnder(W, Hit + FVector(FMath::Cos(A) * 250.0, FMath::Sin(A) * 250.0, 100.0), 160.0, H) || FMath::Abs(H.ImpactPoint.Z - Hit.Z) > 25.0) return false;
			}
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPremadeRoom), false);
			return !W->OverlapAnyTestByChannel(Hit + FVector(0, 0, 110), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(60.f, 90.f), Q);
		};
		FRandomStream R(4242);
		double Best = 1e18;
		FVector BestP = FVector::ZeroVector;
		for (int32 Try = 0; Try < 600; ++Try)
		{
			const FVector P(R.FRandRange(Area.Min.X, Area.Max.X), R.FRandRange(Area.Min.Y, Area.Max.Y), Area.Max.Z + 200.0);
			FHitResult Hit;
			if (!FloorUnder(W, P, Area.GetSize().Z + 400.0, Hit)) continue;
			if (!bSet && FloorBox.IsValid && !(Hit.GetComponent() && Hit.GetComponent()->IsA<UStaticMeshComponent>()
				&& Cast<UStaticMeshComponent>(Hit.GetComponent())->GetStaticMesh() && Cast<UStaticMeshComponent>(Hit.GetComponent())->GetStaticMesh()->GetName().Contains(TEXT("floor")))) continue;
			const double D = FVector::DistSquared(Hit.ImpactPoint, Frame);
			if (D < Best && Open(Hit.ImpactPoint)) { Best = D; BestP = Hit.ImpactPoint; }
		}
		if (Best < 1e18)
		{
			const FVector Look = (Area.GetCenter() - BestP).GetSafeNormal2D();
			const double Yaw = bSet ? Set.Rotator().Yaw : Look.IsNearlyZero() ? 0.0 : Look.Rotation().Yaw;
			Start = FTransform(FRotator(0, Yaw, 0), BestP + FVector(0, 0, 120));
		}
		W->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Start);
	}
	SafeSpot = Start.GetLocation();
	PremadeStartSpot = Start.GetLocation();
	// a map without a player start: the engine tried to put you at the map's origin, which on most maps is
	// inside a wall or a floor, and gave up. Spawn you at the start found above.
	if (APlayerController* PC0 = UGameplayStatics::GetPlayerController(this, 0); PC0 && !PC0->GetPawn())
	{
		RestartPlayerAtTransform(PC0, Start);
		UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL no pawn yet (no room at the map's origin): spawned at the start, %s"), PC0->GetPawn() ? TEXT("ok") : TEXT("FAILED"));
	}
	// a lit map: the shoulder lamp (for the dark subway) only glares on the gun under its bloom
	if (AKfPlayer* KP = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0)); KP && KP->Lamp) KP->Lamp->SetVisibility(false);
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
		if (APawn* Pawn = PC->GetPawn(); Pawn && !PS)   // (a start set for the map, or one found on a floor)
		{
			Pawn->SetActorLocationAndRotation(Start.GetLocation(), Start.Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation(Start.Rotator());
		}

	// 3. the safety net sits under the whole level, so the map's own kill height must not come first
	if (AWorldSettings* WS = W->GetWorldSettings(); WS && LevelBox.IsValid) WS->KillZ = FMath::Min((double)WS->KillZ, LevelBox.Min.Z - 30000.0);

	// 4. nothing the game spawns (you, Hollows, pieces, bodies) reshapes the navmesh while it is used
	SpawnedHandle = W->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda([](AActor* A)
	{
		if (!A || A->IsA<ANavMeshBoundsVolume>()) return;
		TInlineComponentArray<UPrimitiveComponent*> Prims(A);
		for (UPrimitiveComponent* P : Prims) P->SetCanEverAffectNavigation(false);
	}));

	// 4b. doors that open (before the navmesh, which then runs through the doorways)
	SetupPremadeDoors();

	// 5. a navmesh around you, built while you play (the Hollows come from within it)
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W); Nav && LevelBox.IsValid)
	{
		if (APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			UNavigationInvokerComponent* Inv = NewObject<UNavigationInvokerComponent>(Pawn, TEXT("KfNavInvoker"));
			Inv->SetGenerationRadii(6000.f, 8000.f);
			Inv->RegisterComponent();
		}
		Nav->GetDefaultNavDataInstance(FNavigationSystem::Create);
		// only round the floors and stairs (with a margin): the rocks and growths of a cave around a lab
		// reach hundreds of metres up and down, and voxelising all that height kept the navmesh from
		// ever finishing
		const FBox NB = PlayBox.IsValid ? FBox(PlayBox.Min - FVector(2000.0, 2000.0, 200.0), PlayBox.Max + FVector(2000.0, 2000.0, 600.0)) : LevelBox.ExpandBy(FVector(400.0));
		FActorSpawnParameters P;
		P.bDeferConstruction = true;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FTransform At(NB.GetCenter());
		if (ANavMeshBoundsVolume* V = W->SpawnActor<ANavMeshBoundsVolume>(ANavMeshBoundsVolume::StaticClass(), At, P))
		{
			UBrushComponent* BC = V->GetBrushComponent();
			UBodySetup* BS = NewObject<UBodySetup>(BC);
			BS->AggGeom.BoxElems.Add(FKBoxElem(NB.GetSize().X, NB.GetSize().Y, NB.GetSize().Z));
			BC->BrushBodySetup = BS;
			V->FinishSpawning(At);
			BC->UpdateBounds();                 // registered while it was still empty: report its real size
			Nav->OnNavigationBoundsUpdated(V);
		}
	}
	else UE_LOG(LogKfPremade, Warning, TEXT("no navigation system: the Hollows walk straight at you"));
	UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL premade map %s: %d meshes, %d solid, %d made exact, %d walk-through; level %s; start %s (%s)"),
		*W->GetOutermost()->GetName(), PremadeMeshes, PremadeSolid, PremadeExact, PremadePassThrough, *LevelBox.ToString(), *Start.GetLocation().ToCompactString(),
		PS ? TEXT("the map's player start") : bSet ? TEXT("set for this map") : TEXT("found on a floor"));
}

double AKfGameMode::PremadeFallZ() const
{
	// 30 m under the lowest floor (or 15 m under everything, without floor pieces)
	return PlayBox.IsValid ? PlayBox.Min.Z - 3000.0 : LevelBox.Min.Z - 1500.0;
}

namespace
{
	const TCHAR* const StartSection = TEXT("Kerfline.PremadeStarts");
	// "X=.. Y=.. Z=.. Yaw=.." <-> a transform
	bool ParseStart(const FString& S, FTransform& Out)
	{
		FVector P;
		float Yaw = 0;
		if (!FParse::Value(*S, TEXT("X="), P.X) || !FParse::Value(*S, TEXT("Y="), P.Y) || !FParse::Value(*S, TEXT("Z="), P.Z)) return false;
		FParse::Value(*S, TEXT("Yaw="), Yaw);
		Out = FTransform(FRotator(0, Yaw, 0), P);
		return true;
	}
}

bool AKfGameMode::PremadeStartFor(FTransform& Out, bool& bSaved) const
{
	bSaved = false;
	// one saved with KfSaveStart (Saved/Config/.../Game.ini) wins over the project's (Config/DefaultGame.ini)
	if (!GConfig) return false;
	const FString Map = GetWorld()->GetOutermost()->GetName();
	FString S;
	if (GConfig->GetString(StartSection, *(TEXT("Saved:") + Map), S, GGameIni) && ParseStart(S, Out)) { bSaved = true; return true; }
	return GConfig->GetString(StartSection, *Map, S, GGameIni) && ParseStart(S, Out);
}

void AKfGameMode::KfSaveStart()
{
	const APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!P || !PC || !bPremade || !GConfig) return;
	const FVector L = P->GetActorLocation();
	const FString S = FString::Printf(TEXT("X=%.0f Y=%.0f Z=%.0f Yaw=%.0f"), L.X, L.Y, L.Z, PC->GetControlRotation().Yaw);
	GConfig->SetString(StartSection, *(TEXT("Saved:") + GetWorld()->GetOutermost()->GetName()), *S, GGameIni);
	GConfig->Flush(false, GGameIni);
	UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL start saved for this map: %s"), *S);
	if (AKfPlayer* KP = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0))) KP->LastAction = TEXT("Start point saved: you begin here next time");
}

void AKfGameMode::KfClearStart()
{
	if (!GConfig) return;
	GConfig->RemoveKey(StartSection, *(TEXT("Saved:") + GetWorld()->GetOutermost()->GetName()), GGameIni);
	GConfig->Flush(false, GGameIni);
	if (AKfPlayer* KP = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0))) KP->LastAction = TEXT("Start point cleared: the map's default next time");
}

void AKfGameMode::SetupPremadeDoors()
{
	// a map's doors (BP_door actors: a panel and a handle, no logic of their own) would stay shut and
	// wall rooms off. Each slides up by its own height while anyone is near (it goes into the wall over
	// the doorway), which needs no idea of which side its hinge is on.
	Doors.Reset();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* A = *It;
		if (!A->GetClass()->GetName().StartsWith(TEXT("BP_door"), ESearchCase::IgnoreCase) || !A->GetRootComponent()) continue;
		const FBox Lb = A->CalculateComponentsBoundingBoxInLocalSpace(true);
		if (!Lb.IsValid) continue;
		TInlineComponentArray<USceneComponent*> Comps(A);
		for (USceneComponent* C : Comps) C->SetMobility(EComponentMobility::Movable);
		TInlineComponentArray<UPrimitiveComponent*> Prims(A);
		for (UPrimitiveComponent* P : Prims) P->SetCanEverAffectNavigation(false);   // the navmesh sees an open doorway
		const FVector Sc = A->GetActorScale3D().GetAbs();
		const FVector Size = Lb.GetSize() * Sc;
		FKfDoor D;
		D.Door = A;
		D.Closed = A->GetActorLocation();
		D.Open = D.Closed + A->GetActorUpVector() * (Size.Z * 0.96);
		D.Centre = A->GetActorTransform().TransformPosition(Lb.GetCenter());
		D.Reach = FMath::Max(350.0, FMath::Max(Size.X, Size.Y) * 1.2);
		Doors.Add(D);
	}
	UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL %d doors open as you come near"), Doors.Num());
}

void AKfGameMode::TickPremadeDoors(float Dt)
{
	if (Doors.Num() == 0) return;
	TArray<FVector, TInlineAllocator<32>> Who;
	if (const APawn* Pl = UGameplayStatics::GetPlayerPawn(this, 0)) Who.Add(Pl->GetActorLocation());
	for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (!It->IsDead()) Who.Add(It->GetActorLocation());
	for (FKfDoor& D : Doors)
	{
		AActor* A = D.Door.Get();
		if (!A) continue;
		bool bNear = false;
		for (const FVector& P : Who) if (FVector::DistSquared(P, D.Centre) < D.Reach * D.Reach) { bNear = true; break; }
		const float Target = bNear ? 1.f : 0.f;
		if (D.T == Target) continue;
		D.T = FMath::FInterpConstantTo(D.T, Target, Dt, bNear ? 2.8f : 1.2f);   // opens fast, closes slowly
		const double E = D.T * D.T * (3.0 - 2.0 * D.T);
		A->SetActorLocation(FMath::Lerp(D.Closed, D.Open, E));
	}
}

void AKfGameMode::SpawnPremadeProps()
{
	// crates, barrels and canisters on the floor around the start, clear of walls and of each other
	UWorld* W = GetWorld();
	const FVector C = SafeSpot;
	FRandomStream R(9127);
	TArray<FVector> Taken;
	auto Spot = [&](double Clear, FVector& Out)
	{
		for (int32 Try = 0; Try < 60; ++Try)
		{
			const double A = R.FRandRange(0.0, UE_TWO_PI), D = R.FRandRange(350.0, 2000.0);
			const FVector P = C + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 150.0);
			FHitResult Hit;
			if (!FloorUnder(W, P, 450.0, Hit) || FMath::Abs(Hit.ImpactPoint.Z - (C.Z - 90.0)) > 160.0) continue;
			bool bFree = true;
			for (const FVector& T : Taken) if (FVector::Dist2D(T, Hit.ImpactPoint) < Clear + 60.0) { bFree = false; break; }
			// room around it: nothing within Clear at waist height
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPremadeProp), false);
			if (bFree && W->OverlapAnyTestByChannel(Hit.ImpactPoint + FVector(0, 0, Clear + 10.0), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(Clear), Q)) bFree = false;
			if (!bFree) continue;
			Taken.Add(Hit.ImpactPoint);
			Out = Hit.ImpactPoint;
			return true;
		}
		return false;
	};
	auto Prop = [this](FSlMesh&& M, const FVector& Pos, double Yaw)
	{
		SpawnPiece(MakeRigidFragment(MoveTemp(M)), FTransform(FRotator(0, Yaw, 0), Pos), FVector::ZeroVector, FVector::ZeroVector, false);
	};
	int32 N = 0;
	FVector P;
	for (int32 i = 0; i < 12; ++i) { const double S = R.FRandRange(55.0, 90.0); if (Spot(S * 0.75, P)) { Prop(KfMesh::MakeCrate(S), P + FVector(0, 0, S / 2 + 2), R.FRandRange(0.0, 90.0)); ++N; } }
	for (int32 i = 0; i < 3; ++i) { const double S = R.FRandRange(140.0, 170.0); if (Spot(S * 0.75, P)) { Prop(KfMesh::MakeCrate(S), P + FVector(0, 0, S / 2 + 2), R.FRandRange(0.0, 90.0)); ++N; } }
	for (int32 i = 0; i < 6; ++i) if (Spot(40.0, P)) { Prop(KfMesh::MakeBarrel(30, 92), P + FVector(0, 0, 48), R.FRandRange(0.0, 360.0)); ++N; }
	for (int32 i = 0; i < 5; ++i) if (Spot(30.0, P)) { Prop(KfMesh::MakeCanister(17, 70), P + FVector(0, 0, 37), 0); ++N; }
	UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL %d props around the start"), N);
}

bool AKfGameMode::PickPremadeSpawn(FVector& Out) const
{
	UWorld* W = GetWorld();
	const APawn* Pl = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pl) return false;
	const ACharacter* Ch = Cast<ACharacter>(Pl);
	FVector Feet = Pl->GetActorLocation() - FVector(0, 0, Ch ? Ch->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0);
	// flying (the jetpack) or falling: from the last ground you stood on
	if (Ch && Ch->GetCharacterMovement() && Ch->GetCharacterMovement()->IsFalling() && !SafeSpot.IsZero()) Feet = SafeSpot - FVector(0, 0, 90.0);
	// a spot on the level's floors, not down in the rocks and growths round it, and within a storey or
	// two of you (else the Hollow would spend the wave finding its way up)
	auto Walkable = [&](const FVector& P, bool bStrict)
	{
		if (PlayBox.IsValid && (P.Z < PlayBox.Min.Z - 100.0 || P.Z > PlayBox.Max.Z + 100.0)) return false;
		if (bStrict && FMath::Abs(P.Z - Feet.Z) > 700.0) return false;
		FHitResult Hit;
		if (!FloorUnder(W, P + FVector(0, 0, 100), 300.0, Hit)) return false;
		const UStaticMeshComponent* Sm = Cast<UStaticMeshComponent>(Hit.GetComponent());
		const FString Mn = Sm && Sm->GetStaticMesh() ? Sm->GetStaticMesh()->GetName() : FString();
		return !Mn.Contains(TEXT("rock")) && !Mn.Contains(TEXT("organism")) && !Mn.Contains(TEXT("cliff"));
	};
	FVector Eye = Pl->GetActorLocation();
	if (const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0); PC && PC->PlayerCameraManager) Eye = PC->PlayerCameraManager->GetCameraLocation();
	auto Hidden = [&](const FVector& P)
	{
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPremadeSight), false, Pl);
		return W->LineTraceSingleByChannel(Hit, Eye, P + FVector(0, 0, 120), ECC_Visibility, Q);
	};
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W);
	FNavLocation From;
	if (Nav && Nav->GetDefaultNavDataInstance() && Nav->ProjectPointToNavigation(Feet, From, FVector(300, 300, 400)))
	{
		// far off: at least 30 m from you and from where you started (then less, if the level is small),
		// up to 90 m, out of sight first
		for (int32 Try = 0; Try < 80; ++Try)
		{
			FNavLocation R;
			if (!Nav->GetRandomReachablePointInRadius(From.Location, 9000.f, R)) continue;
			const double D = FVector::Dist(R.Location, From.Location);
			const double Min = Try < 50 ? 3000.0 : Try < 70 ? 2000.0 : 1200.0;
			if (D < Min) continue;
			if (Try < 50 && FVector::Dist(R.Location, PremadeStartSpot) < 3000.0) continue;
			if (!Walkable(R.Location, Try < 70)) continue;
			if (Try < 35 && !Hidden(R.Location)) continue;
			Out = R.Location + FVector(0, 0, 140);
			return true;
		}
	}
	// no navmesh (yet): a floor at about your height, somewhere around you
	for (int32 Try = 0; Try < 40; ++Try)
	{
		const double A = FMath::FRandRange(0.0, UE_TWO_PI), D = FMath::FRandRange(3000.0, 5000.0);
		FHitResult Hit;
		if (FloorUnder(W, Feet + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 250.0), 700.0, Hit) && Walkable(Hit.ImpactPoint, true)) { Out = Hit.ImpactPoint + FVector(0, 0, 140); return true; }
	}
	return false;
}

void AKfGameMode::TickPremade(float Dt)
{
	TickPremadeDoors(Dt);
	UWorld* W = GetWorld();
	if (!bNavReady)
	{
		NavWait += Dt;
		UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W);
		FNavLocation Any;
		const ACharacter* Pl = Cast<ACharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
		if (Nav && Nav->GetDefaultNavDataInstance() && Pl && NavWait > 0.5f   // (tiles round you come first; the rest may still be building)
			&& Nav->ProjectPointToNavigation(Pl->GetActorLocation() - FVector(0, 0, Pl->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), Any, FVector(200, 200, 300)))
		{
			bNavReady = true;
			UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL navmesh ready after %.1f s"), NavWait);
		}
		else if (FMath::FloorToInt(NavWait / 3.f) != FMath::FloorToInt((NavWait - Dt) / 3.f))
		{
			if (!Nav || !Pl) UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL waiting for the navmesh: %.0f s, no %s"), NavWait, !Nav ? TEXT("navigation system") : TEXT("player"));
		}
		if (!bNavReady && Nav && Pl && FMath::FloorToInt(NavWait / 3.f) != FMath::FloorToInt((NavWait - Dt) / 3.f))
		{
			// every 3 s while waiting: how far the build has got (the log says why the Hollows are late)
			const ARecastNavMesh* Rn = Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance());
			FNavLocation Far;
			const bool bFar = Nav->ProjectPointToNavigation(Pl->GetActorLocation(), Far, FVector(3000, 3000, 3000));
			UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL waiting for the navmesh: %.0f s, building %d, tiles %d, nearest navmesh %s"), NavWait,
				Nav->IsNavigationBuildInProgress() ? 1 : 0, Rn ? Rn->GetNavMeshTilesCount() : -1, bFar ? *Far.Location.ToCompactString() : TEXT("none within 30 m"));
		}
		if (!bNavReady && NavWait > 12.f)
		{
			bNavReady = true;   // never came: spawn on floors found by traces, and walk straight
			UE_LOG(LogKfPremade, Warning, TEXT("KFLEVEL no navmesh under you after %.0f s: the first Hollows spawn on floors found by traces"), NavWait);
		}
	}
	if (!LevelBox.IsValid) return;
	const double Floor = PremadeFallZ();
	if (AKfPlayer* P = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		UCharacterMovementComponent* Move = P->GetCharacterMovement();
		SafeTimer -= Dt;
		if (Move && Move->IsMovingOnGround() && !Cast<AKfDebris>(Move->CurrentFloor.HitResult.GetActor()) && SafeTimer <= 0)
		{
			SafeSpot = P->GetActorLocation();
			SafeTimer = 0.5f;
		}
		if (P->GetActorLocation().Z < Floor)
		{
			// fell off the structure: back on the last solid ground
			P->SetActorLocation(SafeSpot + FVector(0, 0, 30), false, nullptr, ETeleportType::TeleportPhysics);
			if (Move) Move->StopMovementImmediately();
			P->LastAction = TEXT("Fell off the structure: back on solid ground");
			++PremadeRescues;
		}
	}
	for (TActorIterator<AKfHollow> It(W); It; ++It)
		if (It->GetActorLocation().Z < Floor - 2000.0 && !It->IsDead()) { It->Destroy(); if (ToSpawn >= 0) ++ToSpawn; }   // fell off: sent again, not a kill
	RecycleStuckHollows(Dt);
	if (FParse::Param(FCommandLine::Get(), TEXT("KfWaveTest")))
	{
		// dev: every 25 s whatever stands dies, so the waves go on by themselves; a summary at 150 s
		static float T = 0.f;
		const float T0 = T;
		T += Dt;
		if (AKfPlayer* KP = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0)); KP && KP->Life && !KP->IsDead()) KP->Life->SetHealth(KP->Life->GetMaxHealth());   // you stand and take it
		if (FMath::FloorToInt(T0 / 25.f) != FMath::FloorToInt(T / 25.f))
		{
			const AKfPlayer* KP = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
			UE_LOG(LogKfPremade, Display, TEXT("KFWAVE at %.0f s: your health %.0f"), T, KP ? KP->GetHealth() : -1.f);
			KfKillAll();
		}
		if (T0 < 150.f && T >= 150.f)
		{
			const AKfPlayer* KP = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
			UE_LOG(LogKfPremade, Display, TEXT("KFWAVE test done: reached wave %d, %d Hollows sent again, your health %.0f"), Wave, PremadeRecycled, KP ? KP->GetHealth() : -1.f);
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0)) PC->ConsoleCommand(TEXT("quit"));
		}
	}
}

void AKfGameMode::RecycleStuckHollows(float Dt)
{
	// A Hollow that has not moved 1.5 m in 6 s while you are more than 6 m off is stuck, or waiting where
	// no path leads to you. If no full path leads from it to you (or it has stood 15 s anyway), it goes,
	// and the wave sends another from a good spot. Without this, the stragglers of a wave keep the next
	// one from ever coming.
	UWorld* W = GetWorld();
	const ACharacter* Pl = Cast<ACharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!W || !Pl || !bNavReady) return;
	if (const AKfPlayer* KP = Cast<AKfPlayer>(Pl); KP && KP->IsDead()) { HollowWatch.Reset(); return; }   // they stand over you: not stuck
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W);
	const FVector Me = Pl->GetActorLocation();
	const bool bGrounded = Pl->GetCharacterMovement() && !Pl->GetCharacterMovement()->IsFalling();
	for (auto It = HollowWatch.CreateIterator(); It; ++It) if (!It.Key().IsValid() || It.Key()->IsDead()) It.RemoveCurrent();
	for (TActorIterator<AKfHollow> It(W); It; ++It)
	{
		AKfHollow* H = *It;
		if (H->IsDead()) continue;
		FKfHollowWatch& Wt = HollowWatch.FindOrAdd(H);
		const FVector P = H->GetActorLocation();
		if (!Wt.bSeen || FVector::DistSquared(P, Wt.Pos) > 150.0 * 150.0) { Wt.bSeen = true; Wt.Pos = P; Wt.Still = Wt.Total = 0.f; continue; }
		if (FVector::Dist(P, Me) < 600.0 || !bGrounded) { Wt.Still = Wt.Total = 0.f; continue; }   // at you, or you are in the air
		Wt.Still += Dt;
		Wt.Total += Dt;
		if (Wt.Still < 6.f) continue;
		bool bNoPath = !Nav;
		if (Nav && Wt.Total < 15.f)
		{
			const UNavigationPath* Path = Nav->FindPathToLocationSynchronously(W, P - FVector(0, 0, 90.0), Me - FVector(0, 0, 90.0));
			bNoPath = !Path || !Path->IsValid() || Path->IsPartial();
			if (!bNoPath) { Wt.Still = 4.f; continue; }   // a way exists: give it a little longer, then look again
		}
		UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL a Hollow stuck at %s (%s) is sent again"), *P.ToCompactString(), bNoPath ? TEXT("no path to you") : TEXT("not moving"));
		H->Destroy();
		++ToSpawn;
		++PremadeRecycled;
	}
}

// --------------------------------------------------------------------------------- smoke test
// KfSmoke on a premade map: the level's checks (the built levels' long test needs their layout).
void AKfGameMode::PremadeSmokeTick(float Dt)
{
	SmokeTimer += Dt;
	UWorld* W = GetWorld();
	auto Check = [this](bool bOk, const FString& What)
	{
		if (!bOk) ++SmokeFailures;
		UE_LOG(LogKfPremade, Display, TEXT("KFSMOKE %s: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
	};
	auto Shot = [](const TCHAR* Name)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("KfShots"))) FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Kerfline_%s.png"), Name), false, false);
	};
	AKfPlayer* P = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!P) { if (SmokeTimer > 5.f) { Check(false, TEXT("no player pawn")); SmokeStep = 99; } return; }
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(W);
	auto Feet = [](const ACharacter* C) { return C->GetActorLocation() - FVector(0, 0, C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()); };
	auto Restore = [P]() { if (P->Life) { if (P->Life->IsDead()) P->Life->Revive(1.f); else P->Life->SetHealth(P->Life->GetMaxHealth()); } };
	static TArray<FVector> Route;
	static int32 RouteIdx = 0, Walks = 0, WalksOk = 0;
	static TWeakObjectPtr<AKfHollow> Chaser;
	static double ChaseStart = 0, ChaseBest = 0;
	static int32 ChasePath = 0, Rescues0 = 0, Hollows0 = 0;
	switch (SmokeStep)
	{
	case 0:
		// the level, then the navmesh
		if (SmokeTimer < 3.f || (!bNavReady && SmokeTimer < 50.f)) return;
		Shot(TEXT("M0_start"));
		Check(PremadeSolid > 20 && LevelBox.IsValid, FString::Printf(TEXT("the map's geometry: %d solid meshes of %d, level %.0f x %.0f x %.0f m"),
			PremadeSolid, PremadeMeshes, LevelBox.GetSize().X / 100, LevelBox.GetSize().Y / 100, LevelBox.GetSize().Z / 100));
		Check(PremadeExact > 0, FString::Printf(TEXT("collision made exact on %d mesh assets"), PremadeExact));
		Check(P->GetCharacterMovement()->IsMovingOnGround(), FString::Printf(TEXT("player standing on the level at %s"), *P->GetActorLocation().ToCompactString()));
		Check(bNavReady && Nav && Nav->GetDefaultNavDataInstance(), FString::Printf(TEXT("navmesh built over the level (%.1f s)"), NavWait));
		{
			// where the Hollows can follow you: open floor on your level (within 2.5 m of your height, inside
			// the navmesh's 60 m), with floor all round it (not the top of a lamp or a railing) and headroom
			// for the 2.3 m reptile. A lower deck you can only drop to, or a nook under a low beam that you
			// fit and they don't, is not counted: you can go there, they can't follow.
			FNavLocation From;
			int32 Samples = 0, Reached = 0;
			const FVector Me = Feet(P);
			if (Nav && Nav->ProjectPointToNavigation(Me, From, FVector(300, 300, 400)))
				for (int32 i = 0; i < 600 && Samples < 200; ++i)
				{
					const double A = FMath::FRandRange(0.0, UE_TWO_PI), D = FMath::FRandRange(400.0, 5200.0);
					FHitResult Hit, H2;
					if (!FloorUnder(W, Me + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 250.0), 500.0, Hit)) continue;
					bool bOpen = true;
					for (int32 k = 0; k < 4 && bOpen; ++k)
						bOpen = FloorUnder(W, Hit.ImpactPoint + FVector(FMath::Cos(k * UE_HALF_PI) * 120.0, FMath::Sin(k * UE_HALF_PI) * 120.0, 60.0), 120.0, H2) && FMath::Abs(H2.ImpactPoint.Z - Hit.ImpactPoint.Z) < 20.0;
					FCollisionQueryParams Q(SCENE_QUERY_STAT(KfPremadeRoom), false);
					if (!bOpen || W->OverlapAnyTestByChannel(Hit.ImpactPoint + FVector(0, 0, 124), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(45.f, 118.f), Q)) continue;
					++Samples;
					FNavLocation To;
					const UNavigationPath* Path = Nav->ProjectPointToNavigation(Hit.ImpactPoint, To, FVector(80, 80, 120))
						? UNavigationSystemV1::FindPathToLocationSynchronously(this, From.Location, To.Location, P) : nullptr;
					// a path that stops short at a lip or a seam still gets them there: from its end they walk
					// straight on, stepping up 45 cm or hopping (KfHollow::ChaseDir)
					const bool bNear = Path && Path->IsValid() && Path->PathPoints.Num() > 0 && FVector::Dist2D(Path->PathPoints.Last(), To.Location) < 300.0
						&& FMath::Abs(Path->PathPoints.Last().Z - To.Location.Z) < 100.0;
					if (Path && Path->IsValid() && (!Path->IsPartial() || bNear)) ++Reached;
					else if (Samples - Reached <= 10) UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL open floor the Hollows cannot reach: %s (%s), on navmesh at %s, path %s ends at %s"), *Hit.ImpactPoint.ToCompactString(),
						Hit.GetComponent() ? *Hit.GetComponent()->GetOwner()->GetName() : TEXT("?"), To.Location.IsZero() ? TEXT("-") : *To.Location.ToCompactString(),
						!Path ? TEXT("none") : Path->IsPartial() ? TEXT("partial") : TEXT("invalid"), Path && Path->PathPoints.Num() ? *Path->PathPoints.Last().ToCompactString() : TEXT("-"));
				}
			Check(Samples > 20 && Reached * 10 >= Samples * 8, FString::Printf(TEXT("open floor on your level within 52 m the Hollows can reach: %d of %d spots (%.0f%%)"),
				Reached, Samples, Samples ? 100.0 * Reached / Samples : 0.0));
		}
		Walks = WalksOk = 0;
		SmokeStep = 1; SmokeTimer = 0; Route.Reset(); return;
	case 1:
	{
		// walk the player (real movement input) along paths to far points: the geometry carries them
		if (Route.Num() == 0)
		{
			if (Walks >= 4) { Check(WalksOk >= 3, FString::Printf(TEXT("player walked %d of %d routes of 12-30 m to the end"), WalksOk, Walks)); SmokeStep = 2; SmokeTimer = 0; return; }
			FNavLocation From, R;
			if (Nav && Nav->ProjectPointToNavigation(Feet(P), From, FVector(300, 300, 400)))
				for (int32 Try = 0; Try < 60 && Route.Num() == 0; ++Try)
					if (Nav->GetRandomReachablePointInRadius(From.Location, 3000.f, R) && FVector::Dist(R.Location, From.Location) > 1200.0)
						if (const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(this, From.Location, R.Location, P); Path && Path->IsValid() && !Path->IsPartial())
							Route = Path->PathPoints;
			++Walks; RouteIdx = 1; SmokeTimer = 0;
			if (Route.Num() == 0) { UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL walk %d: no route found"), Walks); return; }
			return;
		}
		while (Route.IsValidIndex(RouteIdx) && FVector::Dist2D(Feet(P), Route[RouteIdx]) < 50.0) ++RouteIdx;
		if (!Route.IsValidIndex(RouteIdx) || SmokeTimer > 30.f)
		{
			const bool bOk = FVector::Dist(Feet(P), Route.Last()) < 150.0;
			WalksOk += bOk ? 1 : 0;
			UE_LOG(LogKfPremade, Display, TEXT("KFLEVEL walk %d: %s, %.0f cm from the end after %.1f s (rise %.0f cm)"), Walks, bOk ? TEXT("arrived") : TEXT("stuck"),
				FVector::Dist(Feet(P), Route.Last()), SmokeTimer, Route.Last().Z - Route[0].Z);
			Route.Reset();
			return;
		}
		const FVector Dir = (Route[RouteIdx] - Feet(P)).GetSafeNormal2D();
		P->GetController()->SetControlRotation(Dir.Rotation());
		P->AddMovementInput(Dir, 1.f);
		return;
	}
	case 2:
		// a Hollow out of sight finds its way to you
		if (SmokeTimer < 0.5f) return;
		{
			for (TActorIterator<AKfHollow> It(W); It; ++It) It->Destroy();
			FVector S;
			FActorSpawnParameters Sp;
			Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			if (PickPremadeSpawn(S)) Chaser = W->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), S, FRotator::ZeroRotator, Sp);
			Check(Chaser.IsValid(), FString::Printf(TEXT("spawn a Hollow on the navmesh, %.0f m away"), Chaser.IsValid() ? FVector::Dist(S, P->GetActorLocation()) / 100 : 0.0));
			if (!Chaser.IsValid()) { SmokeStep = 4; SmokeTimer = 0; return; }
			ChaseStart = ChaseBest = FVector::Dist(Chaser->GetActorLocation(), P->GetActorLocation());
			ChasePath = 0;
		}
		SmokeStep = 3; SmokeTimer = 0; return;
	case 3:
	{
		Restore();
		if (!Chaser.IsValid()) { Check(false, TEXT("the Hollow vanished on its way")); SmokeStep = 4; SmokeTimer = 0; return; }
		ChasePath = FMath::Max(ChasePath, Chaser->GetPathPoints());
		const double D = FVector::Dist(Chaser->GetActorLocation(), P->GetActorLocation());
		ChaseBest = FMath::Min(ChaseBest, D);
		if (D < 260.0 || SmokeTimer > 40.f)
		{
			Shot(TEXT("M1_hollow"));
			Check(D < 260.0, FString::Printf(TEXT("the Hollow reached you from %.0f m in %.1f s (closest %.1f m, path of %d points)"), ChaseStart / 100, SmokeTimer, ChaseBest / 100, ChasePath));
			Check(ChasePath > 1, TEXT("it followed a navmesh path"));
			Chaser->Destroy();
			SmokeStep = 4; SmokeTimer = 0;
		}
		return;
	}
	case 4:
		// off the edge: back on solid ground
		Restore();
		Rescues0 = PremadeRescues;
		P->SetActorLocation(FVector(SafeSpot.X, SafeSpot.Y, PremadeFallZ() + 300.0), false, nullptr, ETeleportType::TeleportPhysics);
		P->GetCharacterMovement()->Velocity = FVector(0, 0, -1200);
		SmokeStep = 5; SmokeTimer = 0; return;
	case 5:
		if (SmokeTimer < 3.f) return;
		Check(PremadeRescues > Rescues0 && P->GetActorLocation().Z > LevelBox.Min.Z && P->GetCharacterMovement()->IsMovingOnGround(),
			FString::Printf(TEXT("falling off the level puts you back on solid ground (%s)"), *P->GetActorLocation().ToCompactString()));
		// the waves: Hollows come to you wherever you are
		for (TActorIterator<AKfHollow> It(W); It; ++It) It->Destroy();
		Hollows0 = 0;
		WaveTimer = 0; ToSpawn = 0; SpawnTimer = 0;
		SmokeStep = 6; SmokeTimer = 0; return;
	case 6:
	{
		Restore();
		UpdateWaves(Dt);
		int32 N = 0;
		double Near = 1e9;
		for (TActorIterator<AKfHollow> It(W); It; ++It) { ++N; Near = FMath::Min(Near, FVector::Dist(It->GetActorLocation(), P->GetActorLocation())); }
		if (N >= 2 || SmokeTimer > 8.f)
		{
			Shot(TEXT("M2_wave"));
			Check(N >= 2, FString::Printf(TEXT("a wave started: %d Hollows, the nearest %.0f m away"), N, N ? Near / 100 : 0.0));
			SmokeStep = 7; SmokeTimer = 0;
		}
		return;
	}
	case 7:
		Restore();
		UpdateWaves(Dt);
		if (SmokeTimer < 35.f) return;   // (they spawn 30 m off or more)
		{
			double Near = 1e9;
			for (TActorIterator<AKfHollow> It(W); It; ++It) Near = FMath::Min(Near, FVector::Dist(It->GetActorLocation(), P->GetActorLocation()));
			Shot(TEXT("M3_closing"));
			Check(Near < 600.0, FString::Printf(TEXT("the wave closed in: nearest Hollow %.1f m away after 35 s"), Near / 100));
		}
		SmokeStep = 99; return;
	default:
		if (SmokeStep == 99)
		{
			UE_LOG(LogKfPremade, Display, TEXT("KFSMOKE done: %d failure(s)"), SmokeFailures);
			SmokeStep = 100;
			if (FParse::Param(FCommandLine::Get(), TEXT("KfAutoQuit")))
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0)) PC->ConsoleCommand(TEXT("quit"));
		}
		return;
	}
}
