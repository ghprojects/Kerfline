// Kerfline - game mode: level, materials, waves, automated smoke and stress runs.
#include "KfGameMode.h"
#include "KfProfile.h"
#include "KfDebris.h"
#include "KfHollow.h"
#include "KfPlayer.h"
#include "KfHUD.h"
#include "KfMeshes.h"
#include "KfManny.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "KfSubway.h"
#include "KfSliceLibrary.h"
#include "KfStation.h"
#include "KfSliceSubsystem.h"
#include "KfSlicerSettings.h"
#include "KfSwordWeapon.h"
#include "Engine/DamageEvents.h"
#include "Components/CapsuleComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "NiagaraComponent.h"
#include "UObject/UObjectIterator.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "KfBlood.h"
#include "KfHealthComponent.h"
#include "KfGrabComponent.h"
#include "KfPin.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "KfView.h"
#include "KfComic.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Components/PoseableMeshComponent.h"
#include "UnrealClient.h"
#include "ProceduralMeshComponent.h"
#include "RenderTimer.h"
#include "DynamicRHI.h"

// the player back to full integrity (alive again if a Hollow got through)
static void KfRestore(AKfPlayer* P)
{
	if (!P || !P->Life) return;
	if (P->Life->IsDead()) P->Life->Revive(1.f);
	else P->Life->SetHealth(P->Life->GetMaxHealth());
}


using namespace Kf;

DEFINE_LOG_CATEGORY_STATIC(LogKerfline, Log, All);


static double KfNowMs() { return FPlatformTime::Seconds() * 1000.0; }

AKfGameMode::AKfGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	DefaultPawnClass = AKfPlayer::StaticClass();
	HUDClass = AKfHUD::StaticClass();
}

AKfGameMode* AKfGameMode::Get(const UObject* Ctx)
{
	const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
	return W ? W->GetAuthGameMode<AKfGameMode>() : nullptr;
}

UMaterialInterface* AKfGameMode::MaterialFor(const UObject* Ctx, int32 Mat)
{
	return UKfSliceSubsystem::MaterialFor(Ctx, Mat);
}

IKfSliceable* AKfGameMode::AsSliceable(AActor* A)
{
	const UKfSliceSubsystem* S = UKfSliceSubsystem::Get(A);
	return S ? S->AsSliceable(A) : nullptr;
}

UMaterialInstanceDynamic* AKfGameMode::MakeMaterial(UObject* Outer, int32 Mat)
{
	static const TCHAR* LitPath = TEXT("/Game/Kerfline/M_KfLit.M_KfLit"); // BasicShapeMaterial, also usable on skeletal meshes
	static const TCHAR* LitFallback = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	static const TCHAR* GlowPath = TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial");
	UMaterialInterface* Lit = LoadObject<UMaterialInterface>(nullptr, LitPath);
	if (!Lit) Lit = LoadObject<UMaterialInterface>(nullptr, LitFallback);
	if (!Lit) Lit = UMaterial::GetDefaultMaterial(MD_Surface);
	const KfMat::FInfo& I = KfMat::Get(Mat);
	UMaterialInterface* Parent = I.Asset ? LoadObject<UMaterialInterface>(nullptr, I.Asset) : nullptr;
	UMaterialInterface* Base = Parent;
	if (!Base && I.bGlow) Base = LoadObject<UMaterialInterface>(nullptr, GlowPath);
	if (!Base) Base = Lit;
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Outer);
	MID->SetFlags(RF_Transient);
	if (!Parent) MID->SetVectorParameterValue(TEXT("Color"), I.Color);
	else if (I.bTint) MID->SetVectorParameterValue(TEXT("Paint Tint"), I.Color);
	return MID;
}

void AKfGameMode::BuildMaterials()
{
	// the demo uses one fixed material table (KfMat ids are baked into its code-built meshes): hand it to
	// the slicer, with which material each one shows inside and which ones are thin accessories
	Materials.Reset();
	TArray<UMaterialInterface*> Table;
	for (int32 M = 0; M < KfMat::Count; ++M) Table.Add(Materials.Add_GetRef(MakeMaterial(this, M)));
	if (UKfSliceSubsystem* S = Slicer()) S->SetMaterialTable(Table, KfMat::InteriorTable(), KfMat::AccessoryList());
}

void AKfGameMode::StartPlay()
{
	// the comic look (Kerf Comic) is on from the start; F2 turns it off and on, -KfNoComic starts without it
	static bool bComicSet = false;
	if (!bComicSet) { bComicSet = true; UKfComicLibrary::SetComicEnabled(!FParse::Param(FCommandLine::Get(), TEXT("KfNoComic"))); }
	const bool bEntry = GetWorld() && GetWorld()->GetOutermost()->GetName().StartsWith(TEXT("/Engine/Maps/Entry"));
	if (ShouldOpenPremade() || bEntry)
	{
		// the game starts on the engine's empty entry map (it loads at once) and opens the real level from
		// there: the premade map when its pack is here, else the subway
		bLeaving = true;
		const TCHAR* Map = ShouldOpenPremade() ? ChosenPremadeMap() : TEXT("/Game/Maps/Subway");
		UE_LOG(LogKerfline, Display, TEXT("KFLEVEL opening %s (-KfSubway or -KfStation stays on the built levels, -KfMegastructure picks the megastructure)"), Map);
		UGameplayStatics::OpenLevel(this, FName(Map));
		Super::StartPlay();
		return;
	}
	if (!PendingExec.IsEmpty())
	{
		// a command line command that ran on the entry map: run it here, once this level has started
		const FString Cmd = MoveTemp(PendingExec);
		PendingExec.Reset();
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Cmd]()
		{
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0)) PC->ConsoleCommand(Cmd);
		}), 0.2f, false);
	}
	BuildMaterials();
	BuildLevel();
	SpawnProps();
	// the Hollows' body and borrowed clips (sampled and measured once, a few hundred ms): now, not when
	// the first one walks in
	if (KfMonster::Get().bValid) KfMonster::NumAttacks();
	KfBlood::IsAvailable();   // loads the blood systems now
	if (UKfSliceSubsystem* S = Slicer())
	{
		S->OnSliced.AddDynamic(this, &AKfGameMode::HandleSliced);
		S->OnPieceSpawned.AddDynamic(this, &AKfGameMode::HandlePieceSpawned);
	}
	Super::StartPlay();
}

void AKfGameMode::HandlePieceSpawned(AKfDebris* Piece)
{
	FreshPieces.Add(Piece);
}

void AKfGameMode::HandleSliced(AActor* Target, int32 Pieces, FVector PlaneNormal)
{
	// the subsystem applies a cut (its pieces spawn) and then reports it, in one call: the pieces
	// gathered since the last report are this cut's
	const bool bFlesh = Target && (Target->IsA<AKfHollow>() || Target->ActorHasTag(KfBlood::FleshTag));
	if (bFlesh)
	{
		FVector Mid = FVector::ZeroVector;
		int32 N = 0;
		for (const TWeakObjectPtr<AKfDebris>& W : FreshPieces)
			if (AKfDebris* D = W.Get()) { D->Tags.AddUnique(KfBlood::FleshTag); Mid += D->GetActorLocation(); ++N; }
		// a Hollow bleeds from its own stumps; a severed limb cut again bleeds here
		if (N > 0 && !Target->IsA<AKfHollow>()) KfBlood::Cut(this, Mid / N, PlaneNormal, 0.6f);
	}
	FreshPieces.Reset();
}

// ------------------------------------------------------------------- the level
void AKfGameMode::BuildLevel()
{
	// The level is one actor, placed in its map (so it shows in the editor) or spawned here: the subway
	// (/Game/Maps/Subway) needs the Modular Subway Tunnels pack; without it, or with -KfStation, the
	// code-built relay station stands in.
	AKfSubway* Subway = nullptr;
	AKfStation* Station = nullptr;
	for (TActorIterator<AKfSubway> It(GetWorld()); It; ++It) { Subway = *It; break; }
	for (TActorIterator<AKfStation> It(GetWorld()); It; ++It) { Station = *It; break; }
	if (!Subway && !Station && IsPremadeMap(GetWorld())) { SetupPremadeLevel(); return; }
	const bool bPack = AKfSubway::IsAvailable() && !FParse::Param(FCommandLine::Get(), TEXT("KfStation"));
	bool bMovePlayer = false;
	if (Subway && (!bPack || Station)) { Subway->Destroy(); Subway = nullptr; bMovePlayer = !Station; }
	if (!Subway && !Station)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (bPack) Subway = GetWorld()->SpawnActor<AKfSubway>(AKfSubway::StaticClass(), FTransform::Identity, P);
		else Station = GetWorld()->SpawnActor<AKfStation>(AKfStation::StaticClass(), FTransform::Identity, P);
		bMovePlayer = true;
	}
	TArray<TPair<UPointLightComponent*, float>> Fl;
	FTransform Start(FRotator::ZeroRotator, FVector(-900, 0, 110));
	SpawnPoints.Reset(); EntryPoints.Reset();
	if (Subway)
	{
		bSubway = true;
		LevelHalfLen = AKfSubway::HalfLen; LevelHalfWidth = AKfSubway::HalfWidth;
		BlocksBuilt += Subway->NumPieces();
		Subway->GetFlickers(Fl);
		Subway->GetSpawnPoints(SpawnPoints, EntryPoints);
		Start = Subway->StartTransform();
	}
	else if (Station)
	{
		LevelHalfLen = AKfStation::HX; LevelHalfWidth = AKfStation::HY;
		BlocksBuilt += Station->NumBlocks();
		Station->GetFlickers(Fl);
		const double HX = AKfStation::HX, HY = AKfStation::HY;
		SpawnPoints = { FVector(HX - 200, 280, 100), FVector(HX - 200, -280, 100), FVector(HX - 200, -900, 100), FVector(-HX + 200, 300, 100), FVector(-HX + 200, -700, 100),
			FVector(400, -HY + 200, 100), FVector(-1500, -HY + 200, 100), FVector(0, AKfStation::DeckY - 150, 100), FVector(-600, AKfStation::DeckY + 200, AKfStation::DeckZ + 100) };
		EntryPoints.Init(FVector::ZeroVector, SpawnPoints.Num());
	}
	for (const TPair<UPointLightComponent*, float>& F : Fl) Flickers.Add({ F.Key, F.Value, FMath::FRand() * 10.f });
	bool bHasStart = false;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It) bHasStart = true;
	if (!bHasStart) GetWorld()->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Start);
	// the player was placed before the level was decided (a map without its level actor, or the subway
	// map without the pack): move them to this level's start
	if (bMovePlayer)
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
			if (APawn* Pawn = PC->GetPawn())
			{
				Pawn->SetActorLocationAndRotation(Start.GetLocation(), Start.Rotator(), false, nullptr, ETeleportType::TeleportPhysics);
				PC->SetControlRotation(Start.Rotator());
			}
}

AKfHollow* AKfGameMode::SpawnHollowAt(int32 i, const FVector& Offset)
{
	if (!SpawnPoints.IsValidIndex(i)) return nullptr;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FVector Entry = EntryPoints.IsValidIndex(i) ? EntryPoints[i] : FVector::ZeroVector;
	const FVector P = SpawnPoints[i] + Offset;
	const FRotator Face = Entry.IsZero() ? FRotator(0, FMath::FRandRange(0.f, 360.f), 0) : (Entry - P).GetSafeNormal2D().Rotation();
	AKfHollow* H = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), P, Face, Sp);
	if (H && !Entry.IsZero()) H->SetEntryPoint(Entry + Offset);
	return H;
}

void AKfGameMode::SpawnSubwayProps(const AKfSubway* Sub)
{
	// The pack's own props, made sliceable (Kerf Slicer reads each static mesh into a piece): wooden
	// crates, lockers, benches and a yellow tank wagon on the track - the big cut. Plus a few of the
	// demo's barrels and glowing canisters. World positions, floor at z = 0; the player starts in bay A
	// at the west end, the strip in front of the start is kept clear.
	const FTransform X = Sub->GetActorTransform();
	auto Pack = [](const TCHAR* Rel)
	{
		return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/ModularSubwayTunnels/Meshes/%s.%s"), Rel, *FPaths::GetCleanFilename(Rel)));
	};
	UStaticMesh* Box1 = Pack(TEXT("Wood_box_Workshop/SM_wood_box_1"));
	UStaticMesh* Box2 = Pack(TEXT("Wood_box_Workshop/SM_wood_box_2"));
	UStaticMesh* Box3 = Pack(TEXT("Wood_box_Workshop/SM_wood_box_3"));
	UStaticMesh* Box4 = Pack(TEXT("Wood_box_Workshop/SM_wood_box_4"));
	UStaticMesh* Locker1 = Pack(TEXT("furniture/SM_furniture_locker_1"));
	UStaticMesh* Locker2 = Pack(TEXT("furniture/SM_furniture_locker_2"));
	UStaticMesh* Bench = Pack(TEXT("Train/SM_bench_1"));
	UStaticMesh* Cistern = Pack(TEXT("Tube/SM_cistern_big_cistern1_yellow"));
	int32 Made = 0;
	auto Piece = [&](UStaticMesh* M, double Px, double Py, double Pz, double Yaw, int32 Interior)
	{
		if (!M) return;
		if (UKfSliceLibrary::SpawnSliceableMesh(this, M, FTransform(FRotator(0, Yaw, 0), FVector(Px, Py, Pz + 1)) * X, MaterialFor(this, Interior), true)) ++Made;
	};
	const int32 Wood = KfMat::CrateIn;
	Piece(Cistern, -1300, 420, 0, 90, KfMat::TankIn);                 // tank wagon on bay B's track
	// crate stacks: along the outer walls, by the arches, near the gates
	Piece(Box2, -2700, -705, 0, 90, Wood); Piece(Box3, -2700, -705, 80, 90, Wood); Piece(Box1, -2540, -700, 0, 15, Wood);
	Piece(Box4, -1480, -120, 0, 10, Wood); Piece(Box1, -1480, -120, 80, 35, Wood);
	Piece(Box2, -400, 700, 0, 0, Wood); Piece(Box1, -290, 690, 0, 0, Wood);
	Piece(Box2, 650, -650, 0, 90, Wood); Piece(Box2, 650, -650, 80, 90, Wood); Piece(Box4, 800, -680, 0, 5, Wood);
	Piece(Box3, 2300, 690, 0, 90, Wood); Piece(Box1, 2450, 700, 0, 0, Wood); Piece(Box4, 2300, 690, 80, 80, Wood);
	Piece(Box1, 3600, -300, 0, 20, Wood); Piece(Box4, 3700, -320, 0, 0, Wood); Piece(Box1, 3650, -310, 80, 45, Wood);
	Piece(Box4, 4200, 200, 0, 30, Wood); Piece(Box2, -4300, 640, 0, 90, Wood); Piece(Box1, -4150, 650, 0, 10, Wood);
	// lockers against bay A's wall near the start and bay B's wall mid-tunnel, benches along the walls
	for (int32 i = 0; i < 3; ++i) Piece(Locker1, -3100 + i * 80.0, -765, 0, 90, Wood);
	Piece(Locker2, 1200, 765, 0, 0, Wood); Piece(Locker2, 1290, 765, 0, 0, Wood);
	Piece(Bench, -1000, -755, 0, 0, Wood); Piece(Bench, 3000, 755, 0, 180, Wood);
	// the demo's own barrels and canisters, by the gates
	auto Prop = [this, &X](Kf::FSlMesh&& M, const FVector& Pos)
	{
		SpawnPiece(MakeRigidFragment(MoveTemp(M)), FTransform(Pos) * X, FVector::ZeroVector, FVector::ZeroVector, false);
	};
	for (const FVector2D P : { FVector2D(-4300, -720), FVector2D(-4220, -690), FVector2D(4300, 720), FVector2D(-200, -720), FVector2D(4250, -150) })
		Prop(KfMesh::MakeBarrel(30, 92), FVector(P.X, P.Y, 48));
	for (const FVector2D P : { FVector2D(-4380, -660), FVector2D(1500, -720), FVector2D(4100, -650), FVector2D(-900, 720) })
		Prop(KfMesh::MakeCanister(17, 70), FVector(P.X, P.Y, 37));
	UE_LOG(LogKerfline, Display, TEXT("Subway: %d pack props made sliceable"), Made);
}

void AKfGameMode::SpawnProps()
{
	if (bPremade) { SpawnPremadeProps(); return; }
	for (TActorIterator<AKfSubway> It(GetWorld()); It; ++It) { SpawnSubwayProps(*It); return; }
	FRandomStream R(7331);
	auto Prop = [this](FSlMesh&& M, const FVector& Pos, double Yaw)
	{
		const FFragment Fr = MakeRigidFragment(MoveTemp(M));
		SpawnPiece(Fr, FTransform(FRotator(0, Yaw, 0), Pos - FVector(0, 0, 0)), FVector::ZeroVector, FVector::ZeroVector, false);
	};
	const double HX = AKfStation::HX, HY = AKfStation::HY;
	// large props first: things worth cutting in half. Each reserves its footprint so the small props
	// scattered afterwards never spawn inside one (they would be shoved out and knock it over).
	TArray<FVector4> Taken; // x, y, radius
	auto Big = [&](FSlMesh&& M, const FVector& Pos, double Yaw)
	{
		const FBounds Bb = ComputeBounds(M.A[A_Pos]);
		Taken.Add(FVector4(Pos.X, Pos.Y, FVector2D(Bb.Max.X - Bb.Min.X, Bb.Max.Y - Bb.Min.Y).Size() / 2 + 60, 0));
		Prop(MoveTemp(M), Pos, Yaw);
	};
	Big(KfMesh::MakeContainer(FVector3d(300, 122, 130)), FVector(2500, -1650, 70 + 130 + 2), 0);      // on the far dock
	Big(KfMesh::MakeContainer(FVector3d(300, 122, 130)), FVector(1500, -1500, 132), 8);
	Big(KfMesh::MakeContainer(FVector3d(300, 122, 130)), FVector(1500, -1500, 132 + 262), 8);          // stacked
	Big(KfMesh::MakeContainer(FVector3d(300, 122, 130)), FVector(-1800, 1050, 132), 90);
	Big(KfMesh::MakeContainer(FVector3d(220, 110, 120)), FVector(-400, -1000, 122), 35);
	for (int32 i = 0; i < 3; ++i) Big(KfMesh::MakeTank(110, 340), FVector(2650, 900 + i * 260.0 - 260.0, 172), 0); // tank farm
	Big(KfMesh::MakeTank(80, 260), FVector(-2700, 900, 132), 0);
	Big(KfMesh::MakeTank(80, 260), FVector(-2700, 1100, 132), 0);
	for (int32 i = 0; i < 4; ++i) Big(KfMesh::MakeSlab(FVector3d(25, 160, 110)), FVector(-1100 + i * 700.0, 950, 112), R.FRandRange(-12.0, 12.0)); // barriers
	Big(KfMesh::MakeSlab(FVector3d(25, 160, 110)), FVector(600, -700, 112), 90);
	Big(KfMesh::MakeSlab(FVector3d(25, 160, 110)), FVector(950, -700, 112), 90);
	for (const FVector2D C : { FVector2D(-2250, -400), FVector2D(2200, 300), FVector2D(-300, 1250) }) Big(KfMesh::MakeColumn(60, 420), FVector(C.X, C.Y, 212), 0);
	for (int32 i = 0; i < 4; ++i) Big(KfMesh::MakeCrate(R.FRandRange(140.0, 180.0)), FVector(-2300 + i * 210.0, -1000, 92), R.FRandRange(0.0, 30.0)); // big crates
	// the open floor: inside the walls, clear of the catwalk along +Y
	const double X0 = -HX + 350, X1 = HX - 350, Y0 = -HY + 300, Y1 = AKfStation::DeckY - 200;
	for (int32 Ix = -3; Ix <= 3; ++Ix) for (const double Y : { 470.0, -470.0, -1350.0 }) Taken.Add(FVector4(Ix * 900.0, Y, 120, 0)); // pillars
	auto Spot = [&]()
	{
		for (int32 Try = 0;; ++Try)
		{
			const FVector2D P(R.FRandRange(X0, X1), R.FRandRange(Y0, Y1));
			bool bFree = Try > 40;
			if (!bFree) { bFree = true; for (const FVector4& T : Taken) if (FVector2D::Distance(P, FVector2D(T.X, T.Y)) < T.Z) { bFree = false; break; } }
			if (bFree) { Taken.Add(FVector4(P.X, P.Y, 80, 0)); return P; }
		}
	};
	for (int32 i = 0; i < 22; ++i)
	{
		const double S = R.FRandRange(55.0, 90.0);
		const FVector2D P = Spot();
		Prop(KfMesh::MakeCrate(S), FVector(P.X, P.Y, S / 2 + 2), R.FRandRange(0.0, 90.0));
	}
	for (int32 i = 0; i < 3; ++i) Prop(KfMesh::MakeCrate(70), FVector(-2700 + i * 90.0, -1700, 70 + 35 + 2), R.FRandRange(-10.0, 10.0)); // on a dock
	Prop(KfMesh::MakeCrate(60), FVector(-2655, -1700, 140 + 30 + 4), 20);
	for (int32 i = 0; i < 14; ++i) { const FVector2D P = Spot(); Prop(KfMesh::MakeBarrel(30, 92), FVector(P.X, P.Y, 48), R.FRandRange(0.0, 360.0)); }
	for (int32 i = 0; i < 10; ++i) { const FVector2D P = Spot(); Prop(KfMesh::MakeCanister(17, 70), FVector(P.X, P.Y, 37), 0); }

}

// ------------------------------------------------------------------- slicing
// ---- slicing: the Kerf Slicer plugin's world subsystem does it; these forward to it
UKfSliceSubsystem* AKfGameMode::Slicer() const { return UKfSliceSubsystem::Get(this); }
FKfSliceStats& AKfGameMode::Stats() const
{
	static FKfSliceStats None;
	UKfSliceSubsystem* S = Slicer();
	return S ? S->Stats : None;
}
const TArray<TWeakObjectPtr<AActor>>& AKfGameMode::GetSliceables() const
{
	static const TArray<TWeakObjectPtr<AActor>> None;
	UKfSliceSubsystem* S = Slicer();
	return S ? S->GetSliceables() : None;
}
AKfDebris* AKfGameMode::SpawnPiece(const FFragment& Fr, const FTransform& CutToWorld, const FVector& Velocity, const FVector& AngularVelocity, bool bFresh)
{
	UKfSliceSubsystem* S = Slicer();
	return S ? S->SpawnPiece(Fr, CutToWorld, Velocity, AngularVelocity, bFresh) : nullptr;
}

bool AKfGameMode::RequestSlice(AActor* Target, const FVector& N, double D)
{
	UKfSliceSubsystem* S = Slicer();
	return S && S->RequestSlice(Target, N, D);
}

void AKfGameMode::Tick(float Dt)
{
	FreshPieces.Reset();   // pieces spawned outside a cut (props, baked bodies) belong to no cut
	if (bLeaving) { Super::Tick(Dt); return; }
	if (bPremade) TickPremade(Dt);
	KfBlood::Tick();
	// the blood's shaders, warmed on the first frame there's a camera (drawn just in front of it)
	if (!KfBlood::IsWarm() && KfBlood::IsAvailable())
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
			KfBlood::Prewarm(this, PC->PlayerCameraManager->GetCameraLocation() + PC->PlayerCameraManager->GetCameraRotation().Vector() * 80.0);
	Super::Tick(Dt);
	Time += Dt;
	for (FFlicker& F : Flickers)
	{
		if (!F.Light.IsValid()) continue;
		const float N = FMath::PerlinNoise1D((float)Time * 3.f + F.Phase);
		F.Light->SetIntensity(F.Base * FMath::Clamp(0.55f + N * 1.4f, 0.05f, 1.2f));
	}
	WaveBanner = FMath::Max(0.f, WaveBanner - Dt);
	// -KfReloads=N: reopen the level N times in one process (the restart path, which also runs a
	// full garbage collection between loads), then carry on normally / quit with -KfAutoQuit
	{
		static int32 ReloadsDone = 0;
		int32 Reloads = 0;
		if (!bReloadHandled && FParse::Value(FCommandLine::Get(), TEXT("KfReloads="), Reloads) && Time > 1.0)
		{
			bReloadHandled = true;
			UE_LOG(LogKerfline, Display, TEXT("KFRELOAD level built %d time(s), %d blocks"), ReloadsDone + 1, BlocksBuilt);
			if (ReloadsDone < Reloads)
			{
				++ReloadsDone;
				UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
				return;
			}
			UE_LOG(LogKerfline, Display, TEXT("KFRELOAD done"));
			if (SmokeStep < 0 && FParse::Param(FCommandLine::Get(), TEXT("KfAutoQuit")))
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0)) PC->ConsoleCommand(TEXT("quit"));
		}
	}
	if (SmokeStep >= 0) { if (bPremade) PremadeSmokeTick(Dt); else SmokeTick(Dt); }
	else if (StressPhase >= 0) StressTick(Dt);
	else UpdateWaves(Dt);
}

void AKfGameMode::UpdateWaves(float Dt)
{
	if (bPremade && !bNavReady) return;      // the first wave waits for the navmesh (a few seconds)
	int32 Alive = 0;
	for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (!It->IsDead()) ++Alive;
	// on a premade map the waves are bigger, come faster, and the next one starts while the last two
	// or three stragglers of this one are still about
	if (ToSpawn == 0 && (Alive == 0 || (bPremade && Wave > 0 && Alive <= 3)))
	{
		WaveTimer -= Dt;
		if (WaveTimer <= 0)
		{
			++Wave; ToSpawn = bPremade ? 6 + 3 * Wave : 2 + Wave;
			UE_LOG(LogKerfline, Display, TEXT("KFWAVE wave %d: %d Hollows"), Wave, ToSpawn); WaveBanner = 2.5f; WaveTimer = bPremade ? 4.f : 6.f; SpawnTimer = 0;
			// a fresh supply of spare rounds for each wave
			if (AKfPlayer* P = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0)))
			{
				P->Cutter->AddAmmo(P->Cutter->MaxReserve);
				P->Rifle->AddAmmo(P->Rifle->MaxReserve);
			}
		}
	}
	if (ToSpawn > 0 && Alive < (bPremade ? 18 : 8))
	{
		SpawnTimer -= Dt;
		if (SpawnTimer <= 0)
		{
			if (bPremade)
			{
				// a fresh spot each time: somewhere you can be reached from, out of sight if possible
				FVector S;
				SpawnPoints.Reset(); EntryPoints.Reset();
				if (PickPremadeSpawn(S)) SpawnPoints.Add(S);
				if (SpawnPoints.Num() && FParse::Param(FCommandLine::Get(), TEXT("KfWaveTest")))
					if (const APawn* Pl = UGameplayStatics::GetPlayerPawn(this, 0))
						UE_LOG(LogKerfline, Display, TEXT("KFWAVE spawn at %s, %.0f m from you"), *S.ToCompactString(), FVector::Dist(S, Pl->GetActorLocation()) / 100.0);
			}
			if (SpawnHollowAt(FMath::RandRange(0, SpawnPoints.Num() - 1))) --ToSpawn;
			// premade: often a second one out of the same spot, close behind the first
			if (bPremade && ToSpawn > 0 && SpawnPoints.Num() > 0 && FMath::FRand() < 0.6f
				&& SpawnHollowAt(SpawnPoints.Num() - 1, FVector(FMath::FRandRange(-140.0, 140.0), FMath::FRandRange(-140.0, 140.0), 0.0))) --ToSpawn;
			SpawnTimer = bPremade ? 0.7f : 1.4f;
		}
	}
}

void AKfGameMode::KfSpawnHollow()
{
	APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!P) return;
	FActorSpawnParameters Sp;
	Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), P->GetActorLocation() + P->GetActorForwardVector() * 600.0, (-P->GetActorForwardVector()).Rotation(), Sp);
}

void AKfGameMode::KfKillAll()
{
	if (bLeaving) { PendingExec = TEXT("KfKillAll"); return; }
	int32 N = 0;
	for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (!It->IsDead()) { It->Hurt(10000.f, FVector(0, 0, 100)); ++N; }
	UE_LOG(LogKerfline, Display, TEXT("KFWAVE KfKillAll: %d Hollows killed, wave %d, %d still to come"), N, Wave, ToSpawn);
}

void AKfGameMode::KfNextWave() { ToSpawn = 0; WaveTimer = 0; for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) It->Destroy(); }

// ------------------------------------------------------------------- stress run
// -ExecCmds="KfStress": 8 enemies chasing an invulnerable player, debris topped up to the cap, then
// three timed phases (walking, aiming, aiming + firing every 0.35 s). Each phase logs frame, game
// thread, render thread and GPU times and the game-thread cost of each instrumented section.
FString AKfGameMode::PendingExec;

void AKfGameMode::KfBloodGallery()
{
	if (bLeaving) { PendingExec = TEXT("KfBloodGallery"); return; }
	ToSpawn = 0; WaveTimer = 1e9f;   // no waves meanwhile
	// rounds at 6, 9 and 12 s (the first ones may still be compiling shaders), screenshots after each
	for (int32 Round = 0; Round < 3; ++Round)
	{
		const float T0 = 6.f + 3.f * Round;
		FTimerHandle H;
		GetWorldTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			static const TCHAR* Names[] = { TEXT("NS_Blood_Splat_01_Floor_Once"), TEXT("NS_Blood_Splat_01_Floor_Rot_Once"), TEXT("NS_Blood_Splat_02_Floor_Rot_Once"),
				TEXT("NS_Blood_Splat_01_Floor_Rot_Extra_Once"), TEXT("NS_Blood_Splat_Directional_01_Floor_Once"), TEXT("NS_Blood_Splat_Directional_01_Floor_Extra_Once"),
				TEXT("NS_Blood_Splat_Directional_01_Floor_Bunch_Once") };
			APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
			if (!PC || !PC->PlayerCameraManager) return;
			ToSpawn = 0; WaveTimer = 1e9f;
			for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) It->Destroy();
			const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
			const FRotator Rot = PC->PlayerCameraManager->GetCameraRotation();
			const FVector F = FRotator(0, Rot.Yaw, 0).Vector(), R = FRotationMatrix(FRotator(0, Rot.Yaw, 0)).GetUnitAxis(EAxis::Y);
			const int32 N = UE_ARRAY_COUNT(Names);
			for (int32 i = 0; i < N; ++i)
			{
				UNiagaraSystem* Sys = LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/Vefects/VFX_Free_Blood/VFX/Particles/Once/%s.%s"), Names[i], Names[i]));
				const FVector At = Cam + F * 900.0 + R * (150.0 * (i - (N - 1) * 0.5)) - FVector(0, 0, 20);
				if (Sys) UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Sys, At, FRotationMatrix::MakeFromZX(-F, FVector::UpVector).Rotator());   // splat plane facing the camera, its X up
			}
		}), T0, false);
		for (float T : { 0.06f, 0.15f, 0.35f, 1.5f })
		{
			FTimerHandle H2;
			const FString Name = FString::Printf(TEXT("Kerfline_blood_r%d_%04d.png"), Round, FMath::RoundToInt(T * 1000));
			GetWorldTimerManager().SetTimer(H2, FTimerDelegate::CreateLambda([Name]() { FScreenshotRequest::RequestScreenshot(Name, false, false); }), T0 + T, false);
		}
	}
}

void AKfGameMode::KfStress()
{
	if (bLeaving) { PendingExec = TEXT("KfStress"); return; }
	StressPhase = 0; StressTimer = 0;
	UE_LOG(LogKerfline, Display, TEXT("KFSTRESS start"));
}

void AKfGameMode::StressReport(const TCHAR* Phase)
{
	auto Stat = [](TArray<double> V, double& Avg, double& P95, double& Max)
	{
		Avg = P95 = Max = 0;
		if (V.Num() == 0) return;
		V.Sort();
		for (double X : V) Avg += X;
		Avg /= V.Num();
		P95 = V[FMath::Min(V.Num() - 1, (int32)(V.Num() * 0.95))];
		Max = V.Last();
	};
	double FA, FP, FM, GA, GP, GM, RA, RP, RM, UA, UP, UM;
	Stat(StressFrameMs, FA, FP, FM); Stat(StressGameMs, GA, GP, GM); Stat(StressRenderMs, RA, RP, RM); Stat(StressGpuMs, UA, UP, UM);
	const int32 N = FMath::Max(1, StressFrameMs.Num());
	int32 Alive = 0;
	for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (!It->IsDead()) ++Alive;
	UE_LOG(LogKerfline, Display, TEXT("KFSTRESS [%s] %d frames, %d enemies, %d debris, %d sliceables, %d cuts"), Phase, StressFrameMs.Num(), Alive, Slicer()->NumPieces(), GetSliceables().Num(), Stats().Cuts - StressCuts0);
	UE_LOG(LogKerfline, Display, TEXT("KFSTRESS [%s] frame %.2f ms avg, %.2f p95, %.2f max | game thread %.2f avg, %.2f p95, %.2f max | render thread %.2f avg | GPU %.2f avg"), Phase, FA, FP, FM, GA, GP, GM, RA, UA);
	for (int32 S = 0; S < KfProf::Count; ++S)
		UE_LOG(LogKerfline, Display, TEXT("KFSTRESS [%s]   %-22s %7.3f ms/frame  (%.1f calls/frame, longest %.2f ms)"), Phase, KfProf::Name(S), KfProf::GMs[S] / N, (double)KfProf::GCalls[S] / N, KfProf::GMax[S]);
	if (KfBlood::IsAvailable()) UE_LOG(LogKerfline, Display, TEXT("KFSTRESS [%s]   %s"), Phase, *KfBlood::CostReport(true));
	if (Stats().Cuts > StressCuts0) UE_LOG(LogKerfline, Display, TEXT("KFSTRESS [%s]   last cut: worker %.2f ms, commit %.2f ms, latency %.1f ms"), Phase, Stats().LastSliceMs, Stats().LastCommitMs, Stats().LastLatencyMs);
}

void AKfGameMode::StressTick(float Dt)
{
	AKfPlayer* P = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!P) return;
	KfRestore(P); // invulnerable: the run measures cost, not survival
	StressTimer += Dt;
	auto Begin = [this](int32 Phase)
	{
		StressPhase = Phase; StressTimer = 0; StressFire = 0;
		StressFrameMs.Reset(); StressGameMs.Reset(); StressRenderMs.Reset(); StressGpuMs.Reset();
		StressCuts0 = Stats().Cuts;
		KfProf::Reset();
	};
	auto KeepEnemies = [this]()
	{
		int32 Alive = 0;
		for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (!It->IsDead()) ++Alive;
		for (int32 i = Alive; i < 8; ++i) SpawnHollowAt(i % SpawnPoints.Num(), FVector((i / SpawnPoints.Num()) * 120.0, 0, 0));
	};
	if (StressPhase >= 2)
	{
		StressFrameMs.Add(Dt * 1000.0);
		if (Dt > 0.025f)   // a hitch: what was going on
		{
			static int32 LastSplats = 0;
			UE_LOG(LogKerfline, Display, TEXT("KFSTRESS hitch %.1f ms (game %.1f, render %.1f): %d stains showing, %d laid since the last hitch"),
				Dt * 1000.0, FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
				KfBlood::LiveCount(), KfBlood::SplatCount() - LastSplats);
			LastSplats = KfBlood::SplatCount();
		}
		StressGameMs.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
		StressRenderMs.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
		StressGpuMs.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)));
	}
	switch (StressPhase)
	{
	case 0:
	{
		for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) It->Destroy();
		KeepEnemies();
		FRandomStream R(99);
		// debris around the player, inside the level
		const double Cx = FMath::Clamp(P->GetActorLocation().X, -LevelHalfLen + 1600, LevelHalfLen - 1600);
		const double Hy = FMath::Min(850.0, LevelHalfWidth - 150);
		for (int32 i = Slicer()->NumPieces(); i < UKfSlicerSettings::Get().MaxPieces; ++i)
		{
			const double S = R.FRandRange(20.0, 45.0);
			SpawnPiece(MakeRigidFragment(KfMesh::MakeCrate(S)), FTransform(FRotator(0, R.FRandRange(0.0, 90.0), 0), FVector(Cx + R.FRandRange(-1400.0, 1400.0), R.FRandRange(-Hy, Hy), R.FRandRange(60.0, 400.0))), FVector::ZeroVector, FVector::ZeroVector, false);
		}
		Begin(1);
		return;
	}
	case 1: // warm-up: debris settles, shaders and caches warm
		if (StressTimer > 5.f) Begin(2);
		return;
	case 2:
		KeepEnemies();
		if (StressTimer > 6.f) { StressReport(TEXT("walking")); P->Cutter->bForceAim = true; Begin(3); }
		return;
	case 3:
		KeepEnemies();
		if (StressTimer > 6.f) { StressReport(TEXT("aiming")); Begin(4); }
		return;
	case 4:
		KeepEnemies();
		StressFire -= Dt;
		if (StressFire <= 0)
		{
			StressFire = 0.35f;
			// turn to the nearest live enemy's chest and fire
			APlayerController* PC = Cast<APlayerController>(P->GetController());
			const FVector Cam = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : P->GetActorLocation();
			AKfHollow* Best = nullptr; double BestD = DBL_MAX;
			for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It)
				if (!It->IsDead() && FVector::DistSquared(It->GetActorLocation(), Cam) < BestD) { Best = *It; BestD = FVector::DistSquared(It->GetActorLocation(), Cam); }
			if (Best && PC) PC->SetControlRotation((Best->GetActorLocation() + FVector(0, 0, 40) - Cam).Rotation());
			P->FireCutter();
		}
		if (StressTimer > 6.f)
		{
			StressReport(TEXT("aim + fire"));
			P->Cutter->bForceAim = false;
			StressPhase = -1;
			UE_LOG(LogKerfline, Display, TEXT("KFSTRESS done"));
			if (FParse::Param(FCommandLine::Get(), TEXT("KfAutoQuit")))
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0)) PC->ConsoleCommand(TEXT("quit"));
		}
		return;
	default:
		return;
	}
}

// ------------------------------------------------------------------- smoke test
// Exercises the whole runtime path (async slicing, commits, skinned anchor swap, topple rule,
// rigid re-slicing, cutter ray sampling, sword plane) and logs KFSMOKE lines. -KfAutoQuit exits.
void AKfGameMode::KfSmoke()
{
	if (bLeaving) { PendingExec = TEXT("KfSmoke"); return; }
	SmokeStep = 0; SmokeTimer = 0; SmokeLog.Reset(); SmokeFailures = 0;
	for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) It->Destroy();
	UE_LOG(LogKerfline, Display, TEXT("KFSMOKE start"));
}

// feed a key event to the player controller as if it came from the keyboard
static void KfSmokeKey(APawn* Pawn, const FKey& Key, EInputEvent Event)
{
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC) return;
	PC->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key, Event, FPlatformTime::Cycles64()));
}

// mouse motion, as the viewport would send it (raw counts)
static void KfSmokeAxis(APawn* Pawn, const FKey& Key, float Delta)
{
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC) return;
	PC->InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key, Delta, 1.f / 60.f, 1, FPlatformTime::Cycles64()));
}

void AKfGameMode::SmokeTick(float Dt)
{
	SmokeTimer += Dt;
	auto Check = [this](bool bOk, const FString& What)
	{
		if (!bOk) ++SmokeFailures;
		UE_LOG(LogKerfline, Display, TEXT("KFSMOKE %s: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *What);
	};
	AKfPlayer* P = Cast<AKfPlayer>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!P) { if (SmokeTimer > 5.f) { Check(false, TEXT("no player pawn")); SmokeStep = 99; } return; }
	static TWeakObjectPtr<AKfHollow> Hollow, Walker;
	static int32 SmokeSwing = -2;
	static double SmokeFloor = 0, SmokePelvis0 = 0, SmokePelvisMin = 0;
	static bool bSmokeFallChecked = false;
	static bool bSmokeLimp = false;
	static int32 SmokeBlood0 = 0;
	const bool bBlood = KfBlood::IsAvailable();
	static int32 SmokeSub = 0, SmokeBodies0 = 0, SmokeLimbs0 = 0;
	static float SmokeSubT = 0;
	static FVector SmokeMark = FVector::ZeroVector, SmokePush = FVector::ZeroVector;
	static double SmokeHeld0 = 0;
	static TArray<TWeakObjectPtr<AKfHollow>> SmokeExtras;
	// where the player stood when the test began (open floor: the first Hollow is spawned in front of it).
	// A later step that needs room and finds walls all round goes back there once and looks again.
	static FVector SmokeHome = FVector::ZeroVector;
	auto GoHome = [P]()
	{
		if (SmokeHome.IsZero() || FVector::Dist2D(P->GetActorLocation(), SmokeHome) < 100.0) return false;
		P->SetActorLocation(SmokeHome, false, nullptr, ETeleportType::TeleportPhysics);
		P->GetCharacterMovement()->StopMovementImmediately();
		UE_LOG(LogKerfline, Display, TEXT("KFSMOKE note: no room here, back to where the test began"));
		return true;
	};
	static TWeakObjectPtr<AKfDebris> Crate, Aside, Behind;
	auto SmokeCrate = [this](const FVector& Pos)
	{
		AKfDebris* D = SpawnPiece(MakeRigidFragment(KfMesh::MakeCrate(60)), FTransform(Pos), FVector::ZeroVector, FVector::ZeroVector, false);
		if (D) D->Mesh->SetSimulatePhysics(false); // hold still on the line of sight
		return TWeakObjectPtr<AKfDebris>(D);
	};
	auto GetCutterView = [this](AKfPlayer* Pl)
	{
		FVector Axis; double TanHalf;
		Pl->Cutter->GetCutterView(SmokeO, SmokeC, Axis, TanHalf);
		SmokeN = FVector::CrossProduct(SmokeC, Axis).GetSafeNormal();
		SmokeViewRot = SmokeC.Rotation();
	};
	static int32 CutsBefore = 0, DebrisBefore = 0;
	const bool bIdle = !Slicer() || Slicer()->NumPending() == 0;
	// -KfShots: capture the scene at key moments (visual check of lighting, winding and caps)
	auto Shot = [](const TCHAR* Name)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("KfShots"))) FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Kerfline_%s.png"), Name), false, false);
	};
	const FVector Fwd = P->GetActorForwardVector();
	switch (SmokeStep)
	{
	case 0:
		if (SmokeTimer < (FParse::Param(FCommandLine::Get(), TEXT("KfShots")) ? 4.f : 0.5f)) return;
		SmokeHome = P->GetActorLocation();
		Shot(TEXT("0_hall"));
		{
			FActorSpawnParameters Sp;
			Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			Hollow = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), P->GetActorLocation() + Fwd * 450.0, (-Fwd).Rotation(), Sp);
			Check(Hollow.IsValid(), TEXT("spawn a Hollow"));
			if (Hollow.IsValid()) { Hollow->bFrozen = true; Hollow->bArmOutTest = true; }
		}
		SmokeStep = 1; SmokeTimer = 0; return;
	case 1: // sever the Hollow's right arm at the shoulder (vertical plane along its right side)
		if (SmokeTimer > 0.3f && SmokeTimer - Dt <= 0.3f) Shot(TEXT("1_intact"));
		if (SmokeTimer < 0.6f || !Hollow.IsValid()) { if (SmokeTimer > 3.f) { Check(false, TEXT("hollow vanished")); SmokeStep = 4; } return; }
		{
			// the right arm is held straight out: a vertical plane 14 cm outside the shoulder takes only it
			const FTransform Xf = Hollow->BodyTransform();
			const FVector ShR = Xf.TransformPosition(Hollow->Rig.BonePos(Hollow->Rig.Bone(TEXT("upperarm_r"))));
			const FVector ShL = Xf.TransformPosition(Hollow->Rig.BonePos(Hollow->Rig.Bone(TEXT("upperarm_l"))));
			const FVector N = (ShR - ShL).GetSafeNormal2D();
			CutsBefore = Stats().Cuts; DebrisBefore = Slicer()->NumPieces();
			SmokeBlood0 = KfBlood::SplatCount();
			Check(!N.IsNearlyZero() && RequestSlice(Hollow.Get(), N, FVector::DotProduct(N, ShR + N * 14.0)), TEXT("queue arm cut"));
		}
		SmokeStep = 2; SmokeTimer = 0; return;
	case 2:
		if (!bIdle && SmokeTimer < 5.f) return;
		Check(Stats().Cuts == CutsBefore + 1, FString::Printf(TEXT("arm cut committed (slice %.2f ms, %d pieces, %d loops)"), Stats().LastSliceMs, Stats().LastFragments, Stats().LastLoops));
		Check(Hollow.IsValid() && !Hollow->IsDead(), TEXT("Hollow survives losing an arm (anchor keeps animating)"));
		if (Hollow.IsValid() && !FParse::Param(FCommandLine::Get(), TEXT("KfCpuBody")))
		{
			Check(Hollow->IsGpuBody(), TEXT("wounded body is a GPU-skinned skeletal mesh"));
			const double Err = Hollow->GpuPoseError();
			Check(Err >= 0.0 && Err < 0.5, FString::Printf(TEXT("GPU pose matches the CPU palette (worst %.4f cm)"), Err));
		}
		if (Hollow.IsValid())
		{
			Check(Hollow->LimbsLost() >= 1 && Hollow->CanAttack(), FString::Printf(TEXT("limb lost (%d), still armed with the other arm"), Hollow->LimbsLost()));
			Check(Hollow->Life->CountLostParts(TEXT("Arm")) == 1 && Hollow->Life->CountParts(TEXT("Arm")) == 1, TEXT("its health component lost one arm and keeps the other"));
			if (bBlood)
			{
				Check(KfBlood::IsWarm(), TEXT("the blood's shaders were warmed when the level started"));
				FString Under;   // for the log: what lies under it (blood only lands on ground flatter than 53 degrees)
				{
					FHitResult H;
					FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeUnder), false, Hollow.Get());
					const FVector C = Hollow->GetActorLocation();
					Under = GetWorld()->LineTraceSingleByObjectType(H, C, C - FVector(0, 0, 600), FCollisionObjectQueryParams(ECC_WorldStatic), Q)
						? FString::Printf(TEXT("%s, normal z %.2f"), H.GetActor() ? *H.GetActor()->GetName() : TEXT("?"), H.ImpactNormal.Z) : TEXT("no floor");
				}
				Check(KfBlood::SplatCount() > SmokeBlood0 && Hollow->BleedingStumps() > 0,
					FString::Printf(TEXT("the cut pools on the floor (%d stains) and the stump keeps dripping (%d stumps; under it: %s)"),
						KfBlood::SplatCount() - SmokeBlood0, Hollow->BleedingStumps(), *Under));
				int32 Flesh = 0;
				for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It) Flesh += It->ActorHasTag(KfBlood::FleshTag) ? 1 : 0;
				Check(Flesh >= 1, FString::Printf(TEXT("the severed arm is flesh: shooting or cutting it bleeds (%d pieces)"), Flesh));
			}
			const KfMonster::FData& MD = KfMonster::Get();
			Check(Hollow->Rig.Skel.Num() < MD.Skel.Num(), FString::Printf(TEXT("trimmed skeleton has %d of %d bones"), Hollow->Rig.Skel.Num(), MD.Skel.Num()));
			Check(!Hollow->IsIntact() && (Hollow->IsGpuBody() ? Hollow->Puppet->IsVisible() && !Hollow->Body->IsVisible() : Hollow->Body->IsVisible()),
				Hollow->IsGpuBody() ? TEXT("wounded Hollow drawn by its runtime skeletal mesh") : TEXT("wounded Hollow switched to the CPU-skinned body"));
			const FWatertight Wt = WatertightReport(*Hollow->Rig.Mesh);
			// A watertight body (Manny) must stay watertight. A body modelled as separate shells meeting at
			// open seams (the reptile) keeps those seams; a cut that crosses one may leave a few edges open
			// where it does, depending on the pose, so it gets a small margin.
			const int32 Margin = MD.Boundary == 0 ? 0 : FMath::Max(8, MD.Boundary / 20);
			Check(Wt.Boundary <= MD.Boundary + Margin && Wt.NonManifold == 0, FString::Printf(TEXT("cut opened no new holes in the anchor (%s; whole body had %d open edges, margin %d)"), *Wt.ToString(), MD.Boundary, Margin));
		}
		SmokeStep = 3; SmokeTimer = 0; return;
	case 3: // cut through both shins: the Hollow lives on, on the floor, crawling
		if (SmokeTimer > 0.2f && SmokeTimer - Dt <= 0.2f) Shot(TEXT("2_armless"));
		if (SmokeTimer < 0.4f) return;
		if (!Hollow.IsValid()) { Check(false, TEXT("hollow missing before leg cut")); SmokeStep = 4; SmokeTimer = 0; return; }
		{
			const FTransform Xf = Hollow->BodyTransform();
			const FVector Up = Xf.GetRotation().GetUpVector();
			CutsBefore = Stats().Cuts;
			Check(RequestSlice(Hollow.Get(), Up, FVector::DotProduct(Up, Xf.GetLocation() + Up * 30.0)), TEXT("queue leg cut"));
		}
		SmokeStep = 31; SmokeTimer = 0; return;
	case 31:
		if (!bIdle && SmokeTimer < 5.f) return;
		Check(Stats().Cuts == CutsBefore + 1, FString::Printf(TEXT("leg cut committed (%d pieces)"), Stats().LastFragments));
		Check(Hollow.IsValid() && !Hollow->IsDead(), TEXT("losing both legs does not kill the Hollow"));
		if (Hollow.IsValid())
		{
			Check(!Hollow->HasLegs() && Hollow->IsCrawling(), TEXT("legless Hollow crawls"));
			Check(Hollow->Life->CountLostParts(TEXT("Leg")) == 2, FString::Printf(TEXT("its health component lost both legs (%d)"), Hollow->Life->CountLostParts(TEXT("Leg"))));
			Check(Hollow->GetHealth() > 0.f && Hollow->GetHealth() < AKfHollow::MaxHealth,
				FString::Printf(TEXT("cuts cost health, not life (%.0f of %.0f left)"), Hollow->GetHealth(), AKfHollow::MaxHealth));
		}
		SmokeStep = 32; SmokeTimer = 0; return;
	case 32: // let it fall onto the floor, look, then finish it off with blows until its life runs out
		if (SmokeTimer > 0.9f && SmokeTimer - Dt <= 0.9f) Shot(TEXT("3_crawler"));
		if (SmokeTimer < 1.2f) return;
		if (Hollow.IsValid())
		{
			const FTransform Xf = Hollow->BodyTransform();
			const FVector Pelvis = Xf.TransformPosition(Hollow->Rig.BonePos(Hollow->Rig.Bone(TEXT("pelvis"))));
			const FVector Head = Hollow->HeadWorld();
			const double Sc = Hollow->BodyScale();
			Check(Pelvis.Z < 45.0 * Sc && Head.Z < 80.0 * Sc, FString::Printf(TEXT("crawler lies on the floor (pelvis %.0f cm, head %.0f cm above it)"), Pelvis.Z, Head.Z));
			int32 Blows = 0;
			while (Hollow.IsValid() && !Hollow->IsDead() && Blows < 20) { Hollow->Hurt(15.f, FVector::ZeroVector); ++Blows; }
			Check(!Hollow.IsValid() || Hollow->IsDead(), FString::Printf(TEXT("it dies when its life runs out (%d blows)"), Blows));
		}
		SmokeStep = 4; SmokeTimer = 0; return;
	case 4: // rigid prop: cut a crate twice
		{
			const FFragment Fr = MakeRigidFragment(KfMesh::MakeCrate(80));
			Crate = SpawnPiece(Fr, FTransform(P->GetActorLocation() + Fwd * 300.0 + FVector(0, 0, -50)), FVector::ZeroVector, FVector::ZeroVector, false);
			Check(Crate.IsValid(), TEXT("spawn a crate"));
			if (Crate.IsValid())
			{
				CutsBefore = Stats().Cuts; DebrisBefore = Slicer()->NumPieces();
				const FVector N = FVector(0.3, 0.2, 1.0).GetSafeNormal();
				Check(RequestSlice(Crate.Get(), N, FVector::DotProduct(N, Crate->GetActorLocation())), TEXT("queue crate cut"));
			}
		}
		SmokeStep = 5; SmokeTimer = 0; return;
	case 5:
		if (!bIdle && SmokeTimer < 5.f) return;
		Check(Stats().Cuts == CutsBefore + 1 && Stats().LastFragments == 2, FString::Printf(TEXT("crate cut in two (%d pieces, %d loops)"), Stats().LastFragments, Stats().LastLoops));
		{
			// the biggest prop in the hall (a cargo container), cut straight down through its middle
			AKfDebris* Biggest = nullptr;
			for (const TWeakObjectPtr<AKfDebris>& W : Slicer()->GetPieces()) if (W.IsValid() && (!Biggest || W->GetVolume() > Biggest->GetVolume())) Biggest = W.Get();
			Check(Biggest && Biggest->GetVolume() > 1e7, FString::Printf(TEXT("the hall has large props (largest %.1f m3)"), Biggest ? Biggest->GetVolume() / 1e6 : 0.0));
			Crate = Biggest;
			if (Biggest)
			{
				CutsBefore = Stats().Cuts;
				const FVector N = Biggest->GetActorRotation().RotateVector(FVector(1, 0, 0.15)).GetSafeNormal();
				Check(RequestSlice(Biggest, N, FVector::DotProduct(N, Biggest->GetActorLocation())), TEXT("queue large prop cut"));
			}
		}
		SmokeStep = 33; SmokeTimer = 0; return;
	case 33:
		if (!bIdle && SmokeTimer < 5.f) return;
		Check(Stats().Cuts == CutsBefore + 1 && Stats().LastFragments == 2 && !Crate.IsValid(),
			FString::Printf(TEXT("large prop cut in two (%d pieces, slice %.1f ms on the worker, commit %.1f ms)"), Stats().LastFragments, Stats().LastSliceMs, Stats().LastCommitMs));
		SmokeStep = 6; SmokeTimer = 0; return;
	case 6: // Kerf Cutter through the real view: only what is under the reticle line is cut
		if (SmokeTimer > 0.3f && SmokeTimer - Dt <= 0.3f) Shot(TEXT("3_debris"));
		if (SmokeTimer < 1.0f) return;
		{
			P->Cutter->FanRoll = 0;
			GetCutterView(P);
			const FVector Right = FRotationMatrix(SmokeViewRot).GetUnitAxis(EAxis::Y);
			Crate = SmokeCrate(SmokeO + SmokeC * 700.0);                       // on the reticle
			Aside = SmokeCrate(SmokeO + SmokeC * 700.0 + Right * 130.0);       // beside it
			Behind = SmokeCrate(SmokeO + SmokeC * 1000.0);                     // hidden behind the first
			double T = -1;
			const bool bRay = Crate.IsValid() && Crate->KfRayHit(SmokeO, SmokeC, 3000.0, T);
			Check(bRay && T > 650.0 && T < 700.0, FString::Printf(TEXT("mesh ray finds the crate front face (t %.1f)"), T));
			CutsBefore = Stats().Cuts;
			const int32 Targets = P->FireCutter();
			Check(Targets == 1, FString::Printf(TEXT("horizontal fan: 1 target under the reticle (%d)"), Targets));
			if (P->HasRifle())
			{
				double ToHand = -1;
				const double Err = P->RifleAimErrorDeg(ToHand);
				Check(Err >= 0 && Err < 3.0, FString::Printf(TEXT("Wraith's rifle barrel points at the aim point (%.2f deg off)"), Err));
				Check(ToHand > 0 && ToHand < 110.0, FString::Printf(TEXT("the beam leaves the rifle muzzle, by his hands (%.0f cm from the right hand)"), ToHand));
			}
		}
		SmokeStep = 61; SmokeTimer = 0; return;
	case 61:
		if (SmokeTimer < 0.2f || (!bIdle && SmokeTimer < 5.f)) return;
		Check(!Crate.IsValid() && Stats().Cuts == CutsBefore + 1, TEXT("crate under the reticle was cut"));
		Check(Aside.IsValid(), TEXT("crate beside the reticle was NOT cut"));
		Check(Behind.IsValid(), TEXT("crate hidden behind the target was NOT cut"));
		Check(FMath::Abs(FVector::DotProduct(Slicer()->LastCutWorldN, SmokeN)) > 0.999, TEXT("cut plane is the reticle plane (horizontal)"));
		if (Aside.IsValid()) Aside->Destroy();
		if (Behind.IsValid()) Behind->Destroy();
		// rotate: R gives a quarter turn, the wheel keeps going past vertical and wraps
		P->RollFan(6);
		Check(FMath::IsNearlyEqual(FMath::RadiansToDegrees(P->Cutter->FanRoll), 90.f, 0.1f), FString::Printf(TEXT("R: fan vertical (%.1f deg)"), FMath::RadiansToDegrees(P->Cutter->FanRoll)));
		P->RollFan(1);
		Check(FMath::IsNearlyEqual(FMath::RadiansToDegrees(P->Cutter->FanRoll), -75.f, 0.1f), FString::Printf(TEXT("wheel past vertical wraps round (%.1f deg)"), FMath::RadiansToDegrees(P->Cutter->FanRoll)));
		P->RollFan(-1);
		{
			GetCutterView(P);
			const FVector Right = FRotationMatrix(SmokeViewRot).GetUnitAxis(EAxis::Y);
			// closer than the halves of the last crate, which are still falling behind it on the line
			Crate = SmokeCrate(SmokeO + SmokeC * 450.0);
			Aside = SmokeCrate(SmokeO + SmokeC * 450.0 + Right * 130.0);
			CutsBefore = Stats().Cuts;
			const int32 Targets = P->FireCutter();
			Check(Targets == 1, FString::Printf(TEXT("vertical fan: 1 target, the halves hidden behind it untouched (%d)"), Targets));
		}
		SmokeStep = 62; SmokeTimer = 0; return;
	case 62:
		if (SmokeTimer < 0.2f || (!bIdle && SmokeTimer < 5.f)) return;
		Check(!Crate.IsValid() && Stats().Cuts == CutsBefore + 1, TEXT("vertical fan cut its crate"));
		Check(Aside.IsValid(), TEXT("vertical fan left the crate beside it alone"));
		Check(FMath::Abs(FVector::DotProduct(Slicer()->LastCutWorldN, SmokeN)) > 0.999 && FMath::Abs(Slicer()->LastCutWorldN.Z) < 0.05, TEXT("vertical fan cuts a vertical plane"));
		if (Aside.IsValid()) Aside->Destroy();
		// turn all the way round
		if (APlayerController* PC = Cast<APlayerController>(P->GetController()))
		{
			const FRotator R = PC->GetControlRotation();
			PC->SetControlRotation(FRotator(0, R.Yaw + 180.0, 0));
		}
		SmokeStep = 63; SmokeTimer = 0; return;
	case 63:
		if (SmokeTimer < 1.2f) return; // camera lag settles
		P->RollFan(-3);                 // 45 degrees
		{
			GetCutterView(P);
			Crate = SmokeCrate(SmokeO + SmokeC * 700.0);
			CutsBefore = Stats().Cuts;
			const int32 Targets = P->FireCutter();
			Check(Targets == 1, FString::Printf(TEXT("turned round, 45 deg fan: 1 target (%d, fan %.0f deg)"), Targets, FMath::RadiansToDegrees(P->Cutter->FanRoll)));
			Shot(TEXT("5_diagonal_cut"));
		}
		SmokeStep = 64; SmokeTimer = 0; return;
	case 64:
		if (SmokeTimer < 0.2f || (!bIdle && SmokeTimer < 5.f)) return;
		Check(!Crate.IsValid() && Stats().Cuts == CutsBefore + 1, TEXT("cut after turning round"));
		Check(FMath::Abs(FVector::DotProduct(Slicer()->LastCutWorldN, SmokeN)) > 0.999, TEXT("diagonal cut follows the rotated reticle"));
		P->Cutter->FanRoll = 0;
		SmokeStep = 7; SmokeTimer = 0; return;
	case 7:
		if (SmokeTimer < 0.3f) return;
		{
			const FVector Target = P->GetActorLocation() + Fwd * 130.0 + FVector(0, 0, 45); // centred on the blade plane
			const FFragment Fr = MakeRigidFragment(KfMesh::MakeCrate(70));
			Crate = SpawnPiece(Fr, FTransform(Target), FVector::ZeroVector, FVector::ZeroVector, false);
			if (Crate.IsValid()) Crate->Mesh->SetSimulatePhysics(false);
			CutsBefore = Stats().Cuts;
			P->SelectWeapon(EKfWeapon::Sword);   // Wraith puts the rifle away (its sections are hidden)
			P->SwingSwordWorld(Fwd, P->GetActorRightVector());
			SmokeSwing = P->CurrentSwing();
		}
		SmokeStep = 8; SmokeTimer = 0; return;
	case 8:
		if (SmokeTimer > 0.05f && SmokeTimer - Dt <= 0.05f) Shot(TEXT("4_sword"));
		if (SmokeTimer > 0.2f && SmokeTimer - Dt <= 0.2f) Shot(TEXT("4b_strike"));
		if (SmokeTimer < 0.6f || (!bIdle && SmokeTimer < 5.f)) return;
		Check(Stats().Cuts >= CutsBefore + 1, FString::Printf(TEXT("sword slash cut (%s)"), *P->LastAction));
		if (P->HasRifle() && KfMinion::IsAvailable())
			Check(SmokeSwing >= 0, FString::Printf(TEXT("the slash played a minion sword strike (%d of %d)"), SmokeSwing, KfWraith::Swings().Num()));
		SmokeStep = 9; SmokeTimer = 0; return;
	case 9: // the weapon manager: slots, cycling, last weapon, aim + wheel, alt-mode, melee, grab ability
		if (SmokeTimer < 0.5f) return;
		{
			UKfWeaponManagerComponent* M = P->Weapons;
			Check(M->GetWeapons().Num() == 3 && M->GetCurrentWeapon() == P->SwordWeapon, TEXT("manager: 3 weapons, sword out"));
			M->EquipSlot(1);
			Check(M->GetCurrentWeapon() == P->Cutter && P->Weapon == EKfWeapon::Cutter && P->Cutter->IsActive(), TEXT("1: Kerf Cutter equipped and active"));
			M->SwapToLastWeapon();
			Check(M->GetCurrentWeapon() == P->SwordWeapon && !P->Cutter->IsActive(), TEXT("Q: back to the last weapon (cutter put away)"));
			M->WheelInput(-1);
			Check(M->GetCurrentWeapon() == P->Cutter, TEXT("wheel down: next weapon, wrapping round"));
			P->Cutter->SetCutAngle(0.f);
			M->AimInput(true);
			M->WheelInput(1);
			Check(M->GetCurrentWeapon() == P->Cutter && FMath::IsNearlyEqual(P->Cutter->GetCutAngle(), 15.f, 0.1f),
				FString::Printf(TEXT("aiming: wheel turns the cut instead of switching (%.1f deg)"), P->Cutter->GetCutAngle()));
			M->AltModeInput();
			Check(FMath::IsNearlyEqual(P->Cutter->GetCutAngle(), -75.f, 0.1f), FString::Printf(TEXT("middle mouse flips the cut 90 deg (%.1f deg)"), P->Cutter->GetCutAngle()));
			M->AimInput(false);
			P->Cutter->SetCutAngle(0.f);
			M->MeleeInput();
			Check(P->IsSwinging() && M->GetCurrentWeapon() == P->Cutter, TEXT("V: quick melee with the cutter out"));
			// a crate on the crosshair, then the grab key
			APlayerController* PC = Cast<APlayerController>(P->GetController());
			const FVector CamL = PC->PlayerCameraManager->GetCameraLocation(), CamF = PC->PlayerCameraManager->GetCameraRotation().Vector();
			Crate = SpawnPiece(MakeRigidFragment(KfMesh::MakeCrate(40)), FTransform(CamL + CamF * 700.0), FVector::ZeroVector, FVector::ZeroVector, false);
			if (Crate.IsValid()) Crate->Mesh->SetSimulatePhysics(false);
			SmokeO = Crate.IsValid() ? Crate->GetActorLocation() : FVector::ZeroVector;
			M->GrabInput(true);
			Check(P->Grabber->IsHolding() && P->Grabber->GetHeld() == Crate.Get(), TEXT("hold E: grabs the crate on the crosshair (cutter still out)"));
		}
		SmokeStep = 10; SmokeTimer = 0; return;
	case 10:
		if (SmokeTimer > 0.6f && SmokeTimer - Dt <= 0.6f) Shot(TEXT("6_grab"));
		if (SmokeTimer < 0.8f) return;
		{
			UKfWeaponManagerComponent* M = P->Weapons;
			const double Pulled = Crate.IsValid() ? FVector::Dist(SmokeO, Crate->GetActorLocation()) : 0.0;
			Check(P->Grabber->IsHolding() && Pulled > 150.0, FString::Printf(TEXT("held crate is pulled in (%.0f cm)"), Pulled));
			CutsBefore = Stats().Cuts;
			M->FireInput(true);   // with something held, the click throws it...
			M->FireInput(false);
			Check(!P->Grabber->IsHolding(), TEXT("LMB while holding: thrown"));
		}
		SmokeStep = 11; SmokeTimer = 0; return;
	case 11:
		if (SmokeTimer < 0.15f) return;
		{
			UKfWeaponManagerComponent* M = P->Weapons;
			const double V = Crate.IsValid() ? Crate->Mesh->GetPhysicsLinearVelocity().Size() : 0.0;
			Check(V > 1000.0, FString::Printf(TEXT("thrown crate flies (%.0f cm/s)"), V));
			Check(P->Cutter->GetHeat() == 0.f && Stats().Cuts == CutsBefore, TEXT("...and the cutter did not fire on that click"));
			M->WeaponWheelInput(true);
			Check(M->IsWeaponWheelOpen(), TEXT("hold Tab: weapon wheel open"));
		}
		SmokeStep = 12; SmokeTimer = 0; return;
	case 12:
	{
		const float Dil = GetWorldSettings()->TimeDilation;
		if (SmokeTimer - Dt <= 0.f) Check(Dil < 0.3f, FString::Printf(TEXT("time slows while the wheel is open (x%.2f)"), Dil));
		if (SmokeTimer < 0.1f) return;
		P->Weapons->WeaponWheelInput(false);
		Check(!P->Weapons->IsWeaponWheelOpen() && P->Weapons->GetCurrentWeapon() == P->Cutter, TEXT("Tab released without picking: same weapon"));
		Check(GetWorldSettings()->TimeDilation > 0.99f, TEXT("...and time runs normally again"));
		P->Weapons->WeaponWheelInput(true);
		SmokeFrames = 0;
		SmokeStep = 50; SmokeTimer = 0; return;
	}
	case 50:
	{
		// real mouse motion, down and to the right, towards the rifle's slice (the second of three)
		UKfWeaponManagerComponent* M = P->Weapons;
		if (SmokeFrames == 0) { SmokeHover0 = M->WheelHoverSounds(); SmokePick0 = M->WheelPickSounds(); }
		if (++SmokeFrames <= 12) { KfSmokeAxis(P, EKeys::MouseX, 25.f); KfSmokeAxis(P, EKeys::MouseY, -15.f); return; }
		if (SmokeFrames == 20) Shot(TEXT("7_weapon_wheel"));
		if (SmokeFrames < 30) return;
		Check(M->GetWheelHover() == P->Rifle, FString::Printf(TEXT("moving the mouse down-right points the wheel at the assault rifle (%s)"), M->GetWheelHover() ? *M->GetWheelHover()->GetDisplayName().ToString() : TEXT("nothing")));
		Check(M->WheelHoverSounds() > SmokeHover0, FString::Printf(TEXT("the wheel ticks as the pointer reaches a slice (%d ticks)"), M->WheelHoverSounds() - SmokeHover0));
		M->WeaponWheelInput(false);
		Check(!M->IsWeaponWheelOpen() && M->GetCurrentWeapon() == P->Rifle, TEXT("release Tab: the rifle is taken"));
		Check(M->WheelPickSounds() == SmokePick0 + 1, TEXT("...with the pick chime"));
		// a click takes it at once
		M->WeaponWheelInput(true);
		M->PointWheelAt(P->SwordWeapon);
		M->FireInput(true);
		Check(!M->IsWeaponWheelOpen() && M->GetCurrentWeapon() == P->SwordWeapon, TEXT("pointing at the sword and clicking takes it and closes the wheel"));
		M->FireInput(false);
		M->WeaponWheelInput(false);
		Check(M->GetCurrentWeapon() == P->SwordWeapon, TEXT("...and letting go of Tab after changes nothing"));
		// right mouse cancels
		M->WeaponWheelInput(true);
		M->PointWheelAt(P->Cutter);
		M->AimInput(true);
		Check(!M->IsWeaponWheelOpen() && M->GetCurrentWeapon() == P->SwordWeapon && !M->IsAiming(), TEXT("right click closes the wheel without changing weapon"));
		M->AimInput(false);
		M->WeaponWheelInput(false);
		Check(M->GetCurrentWeapon() == P->SwordWeapon && GetWorldSettings()->TimeDilation > 0.99f, TEXT("...still the sword, at normal speed"));
		M->WeaponWheelInput(true);
		M->PointWheelAt(P->Cutter);
		M->WeaponWheelInput(false);
		Check(M->GetCurrentWeapon() == P->Cutter && P->Cutter->GetHeat() == 0.f, TEXT("back to the cutter by the wheel, without firing it"));
		KfSmokeKey(P, EKeys::Two, IE_Pressed); // a real key press, through the player's input (Enhanced Input here)
		SmokeStep = 13; SmokeTimer = 0; return;
	}
	case 13:
		if (SmokeTimer < 0.1f) return;
		KfSmokeKey(P, EKeys::Two, IE_Released);
		Check(P->Weapons->GetCurrentWeapon() == P->SwordWeapon, FString::Printf(TEXT("key 2 pressed: sword equipped (via %s)"), P->Weapons->IsUsingEnhancedInput() ? TEXT("Enhanced Input") : TEXT("direct keys")));
		KfSmokeKey(P, EKeys::Q, IE_Pressed);
		SmokeStep = 14; SmokeTimer = 0; return;
	case 14:
		if (SmokeTimer < 0.1f) return;
		KfSmokeKey(P, EKeys::Q, IE_Released);
		Check(P->Weapons->GetCurrentWeapon() == P->Cutter, TEXT("key Q pressed: back to the cutter"));
		SmokeStep = 15; SmokeTimer = 0; return;
	case 15: // one gun, two modes; then ammo and reload on the cutter
		if (SmokeTimer < 0.2f) return;
		{
			UKfWeaponManagerComponent* M = P->Weapons;
			M->EquipSlot(1);
			Check(M->GetCurrentWeapon() == P->Rifle && P->Weapon == EKfWeapon::Rifle && !P->Cutter->IsActive(), TEXT("1 again: the gun switches to the assault rifle"));
			M->SwitchModeInput();
			Check(M->GetCurrentWeapon() == P->Cutter, TEXT("B: back to the cutter mode"));
			M->SwitchModeInput();
			M->EquipSlot(2);
			M->EquipSlot(1);
			Check(M->GetCurrentWeapon() == P->Rifle, TEXT("2 then 1: the gun comes back in the mode last used (rifle)"));
			M->EquipSlot(1);
			// cutter: the last round goes, then it reloads by itself
			CutsBefore = Stats().Cuts;
			P->Cutter->SetAmmo(1, 5);
			M->FireInput(true);
			M->FireInput(false);
		}
		SmokeStep = 16; SmokeTimer = 0; return;
	case 16:
		if (SmokeTimer < 0.2f) return;
		if (SmokeTimer - Dt < 0.2f)
			Check(P->Cutter->GetAmmo() == 0 && P->Cutter->IsReloading() && Stats().Cuts >= CutsBefore, FString::Printf(TEXT("cutter: last round fired, reloading by itself (%d left)"), P->Cutter->GetAmmo()));
		if (SmokeTimer < P->Cutter->ReloadTime + 0.3f) return;
		Check(P->Cutter->GetAmmo() == 5 && P->Cutter->GetReserve() == 0 && !P->Cutter->IsReloading(),
			FString::Printf(TEXT("cutter reload: the reserve's 5 rounds moved to the magazine (%d | %d)"), P->Cutter->GetAmmo(), P->Cutter->GetReserve()));
		{
			P->Cutter->SetAmmo(0, 0);
			const int32 Cuts = Stats().Cuts;
			P->Weapons->FireInput(true);
			P->Weapons->FireInput(false);
			Check(!P->Cutter->IsReloading() && P->Cutter->GetHeat() == 0.f && Stats().Cuts == Cuts, TEXT("empty with no reserve: a dry click, no shot, no reload"));
			P->Cutter->RefillAmmo();
			P->Weapons->ReloadInput();
			Check(!P->Cutter->IsReloading(), TEXT("R with a full magazine does nothing"));
			P->Cutter->SetAmmo(4, 60);
			P->Weapons->ReloadInput();
			Check(P->Cutter->IsReloading(), TEXT("R: reload starts"));
			P->Weapons->SwitchModeInput();   // putting it away cancels the reload
			Check(!P->Cutter->IsReloading() && P->Cutter->GetAmmo() == 4, TEXT("switching away cancels the reload"));
		}
		SmokeStep = 17; SmokeTimer = 0; return;
	case 17: // the rifle: a Hollow in front, aim at its chest
		if (SmokeTimer < 0.2f) return;
		{
			FActorSpawnParameters Sp;
			Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			const FVector Fwd2 = P->GetActorForwardVector().GetSafeNormal2D();
			Hollow = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), P->GetActorLocation() + Fwd2 * 600.0, (-Fwd2).Rotation(), Sp);
			if (Hollow.IsValid()) Hollow->bFrozen = true;
			Check(P->Weapons->GetCurrentWeapon() == P->Rifle, TEXT("rifle out"));
			P->Rifle->bForceAim = true;
		}
		SmokeStep = 18; SmokeTimer = 0; return;
	case 18:
		if (!Hollow.IsValid()) { Check(false, TEXT("rifle target vanished")); SmokeStep = 99; return; }
		{
			// keep the crosshair on its chest (the camera follows a frame later)
			APlayerController* PC = Cast<APlayerController>(P->GetController());
			const FVector Chest = Hollow->GetActorLocation() + FVector(0, 0, 30);
			PC->SetControlRotation((Chest - PC->PlayerCameraManager->GetCameraLocation()).Rotation());
		}
		if (SmokeTimer < 0.5f) return;
		{
			const float H0 = Hollow->GetHealth();
			P->Rifle->SetAmmo(30, 210);
			AActor* Hit = P->Rifle->FireShot();
			P->Rifle->ConsumeAmmo();
			Check(Hit == Hollow.Get() && Hollow->GetHealth() < H0, FString::Printf(TEXT("rifle bullet hits the Hollow: health %.0f -> %.0f"), H0, Hollow->GetHealth()));
			SmokeO = FVector((double)P->Rifle->GetShotsFired(), 0, 0);
			P->Weapons->FireInput(true);   // hold the trigger
		}
		SmokeStep = 19; SmokeTimer = 0; return;
	case 19:
		if (SmokeTimer > 0.21f && SmokeTimer - Dt <= 0.21f) Shot(TEXT("8_rifle"));
		if (SmokeTimer < 0.5f) return;
		P->Weapons->FireInput(false);
		{
			const int32 Shots = P->Rifle->GetShotsFired() - (int32)SmokeO.X;
			// 10 shots a second from the first frame on. The trigger is let go in this tick, which may come
			// before the rifle's in this frame: a long frame here (a first-use hitch) costs the shots it
			// owed, so the lower bound counts only the time up to the previous frame.
			const int32 Lo = FMath::Max(1, FMath::FloorToInt((SmokeTimer - Dt) * 10.f)), Hi = 2 + FMath::CeilToInt(SmokeTimer * 10.f);
			Check(Shots >= Lo && Shots <= Hi && P->Rifle->GetAmmo() == 29 - Shots, FString::Printf(TEXT("full auto: %d shots in %.2f s at 600 rpm (%d..%d), magazine %d"), Shots, SmokeTimer, Lo, Hi, P->Rifle->GetAmmo()));
			P->Weapons->AltModeInput();
			Check(!P->Rifle->IsFullAuto(), TEXT("middle mouse: single shots"));
			SmokeO = FVector((double)P->Rifle->GetShotsFired(), 0, 0);
			P->Weapons->FireInput(true);
		}
		SmokeStep = 20; SmokeTimer = 0; return;
	case 20:
		if (SmokeO.Y == 0)
		{
			// the single shot's muzzle flash: the frame it fires (it lives only a few frames)
			int32 Flashes = 0;
			for (TObjectIterator<UNiagaraComponent> It; It; ++It)
				if (It->GetWorld() == GetWorld() && It->GetAsset() == P->Rifle->GetTuning().MuzzleFlash && It->IsActive()) ++Flashes;
			if (P->Rifle->GetTuning().MuzzleFlash && P->Rifle->GetShotsFired() > (int32)SmokeO.X && SmokeO.Y == 0)
			{
				SmokeO.Y = 1;
				Shot(TEXT("9_muzzle_flash"));
				Check(Flashes >= 1, FString::Printf(TEXT("muzzle flash effect playing at the shot (%d)"), Flashes));
			}
		}
		if (SmokeTimer < 0.4f) return;
		P->Weapons->FireInput(false);
		Check(P->Rifle->GetShotsFired() - (int32)SmokeO.X == 1, FString::Printf(TEXT("single shot mode: one shot per press (%d)"), P->Rifle->GetShotsFired() - (int32)SmokeO.X));
		P->Weapons->AltModeInput();
		P->Rifle->SetAmmo(3, 100);
		P->Weapons->ReloadInput();
		Check(P->Rifle->IsReloading(), TEXT("rifle: R reloads"));
		SmokeStep = 21; SmokeTimer = 0; return;
	case 21:
		if (SmokeTimer < P->Rifle->ReloadTime + 0.2f) return;
		Check(P->Rifle->GetAmmo() == 30 && P->Rifle->GetReserve() == 73, FString::Printf(TEXT("rifle reload: 27 rounds from the reserve (%d | %d)"), P->Rifle->GetAmmo(), P->Rifle->GetReserve()));
		P->Rifle->bForceAim = false;
		if (Hollow.IsValid()) Hollow->Destroy();
		if (APlayerController* PC = Cast<APlayerController>(P->GetController())) PC->SetControlRotation(FRotator(-4, 0, 0));
		SmokeStep = 22; SmokeTimer = 0; return;
	case 22: // the level: floor, walls and arches where they should be; the view down the tunnel
		if (SmokeTimer < 0.6f) return;
		Shot(TEXT("10_tunnel"));
		{
			FHitResult H;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeLevel), false, P);
			const FVector At = P->GetActorLocation();
			const bool bFloor = GetWorld()->LineTraceSingleByChannel(H, At, At - FVector(0, 0, 400), ECC_Visibility, Q);
			Check(bFloor && FMath::Abs(H.ImpactPoint.Z) < 3.0, FString::Printf(TEXT("level: floor under the player at z = %.1f"), bFloor ? H.ImpactPoint.Z : -999.0));
			if (bSubway)
			{
				const bool bWall = GetWorld()->LineTraceSingleByChannel(H, At + FVector(0, 0, 80), At + FVector(0, -3000, 80), ECC_Visibility, Q);
				Check(bWall && FMath::Abs(H.ImpactPoint.Y + AKfSubway::HalfWidth) < 3.0, FString::Printf(TEXT("subway: outer wall at y = %.1f"), bWall ? H.ImpactPoint.Y : 0.0));
				const double Xp = -AKfSubway::HalfLen + 4 * AKfSubway::SegLen;   // an arch pier
				const bool bPier = GetWorld()->LineTraceSingleByChannel(H, FVector(Xp, -300, 250), FVector(Xp, 300, 250), ECC_Visibility, Q);
				Check(bPier && FMath::Abs(H.ImpactPoint.Y + 41.5) < 3.0, FString::Printf(TEXT("subway: arch pier between the bays at y = %.1f"), bPier ? H.ImpactPoint.Y : 0.0));
				const bool bGap = !GetWorld()->LineTraceSingleByChannel(H, FVector(Xp + 500, -300, 250), FVector(Xp + 500, 300, 250), ECC_Visibility, Q);
				Check(bGap, TEXT("subway: the arches between the bays are open"));
			}
		}
		SmokeStep = 23; SmokeTimer = 0; return;
	case 23: // a monster comes in through the open west gate and attacks
		if (SmokeTimer < 0.3f) return;
		Walker = SpawnHollowAt(0);
		Check(Walker.IsValid(), TEXT("spawn a monster at the first spawn point"));
		if (APlayerController* PC = Cast<APlayerController>(P->GetController())) PC->SetControlRotation(FRotator(-6, 180, 0));
		SmokeO = FVector::ZeroVector;
		SmokeStep = 24; SmokeTimer = 0; return;
	case 24:
		KfRestore(P);
		if (!Walker.IsValid()) { Check(false, TEXT("the walking monster vanished")); SmokeStep = 99; return; }
		{
			const double D = FVector::Dist2D(Walker->GetActorLocation(), P->GetActorLocation());
			if (SmokeO.X == 0 && D < 1100.0) { SmokeO.X = 1; Shot(TEXT("11_monster")); }
			if (SmokeO.Y == 0 && Walker->AttackProgress() >= 0.45f)
			{
				SmokeO.Y = 1; SmokeO.Z = SmokeTimer;
				Shot(TEXT("12_attack"));
				Check(true, FString::Printf(TEXT("monster walked in from its spawn point and attacks (%.1f s)"), SmokeTimer));
			}
			if ((SmokeO.Y == 1 && SmokeTimer > SmokeO.Z + 0.3f) || SmokeTimer > 25.f)
			{
				if (SmokeO.Y == 0) Check(false, FString::Printf(TEXT("monster from the first spawn point reached the player (still %.0f cm away)"), D));
				Walker->Destroy();
				SmokeStep = 25; SmokeTimer = 0;
			}
		}
		return;
	case 25: // borrowed clips: the pose transfer, a flinch, a death fall
		KfRestore(P);
		if (SmokeTimer < 0.3f) return;
		{
			const double Err = KfMonster::RetargetIdleError();
			Check(Err >= 0 && Err < 2.0, FString::Printf(TEXT("Hollow actions from %s: the idle carries over within %.2f deg"), KfMonster::ActionSource(), Err));
			Check(KfMonster::NumAttacks() >= 3 && KfMonster::HasReacts() && (KfMonster::NumDeaths() >= 2 || !KfMinion::IsAvailable()),
				FString::Printf(TEXT("monster actions: %d attacks, flinches %s, %d deaths that end on the floor"), KfMonster::NumAttacks(), KfMonster::HasReacts() ? TEXT("yes") : TEXT("no"), KfMonster::NumDeaths()));
			if (P->HasRifle() && KfMinion::IsAvailable()) Check(KfWraith::Swings().Num() >= 3, FString::Printf(TEXT("Wraith has %d minion sword strikes"), KfWraith::Swings().Num()));
			FActorSpawnParameters Sp;
			Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			// clear loose props off the spot, so the death fall and the ragdoll land on the floor, not on crates
			const FVector Spot = P->GetActorLocation() + Fwd * 420.0;
			for (TActorIterator<AActor> It(GetWorld()); It; ++It)
				if (It->IsA<AKfDebris>() && FVector::Dist2D(It->GetActorLocation(), Spot) < 320.0)
					It->Destroy();
			Hollow = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), Spot, (-Fwd).Rotation(), Sp);
			Check(Hollow.IsValid(), TEXT("spawn a Hollow for the flinch and death clips"));
			if (!Hollow.IsValid()) { SmokeStep = 99; return; }
			SmokeO = FVector::ZeroVector;
		}
		SmokeStep = 26; SmokeTimer = 0; return;
	case 26: // a bullet in the chest: it flinches
		KfRestore(P);
		if (!Hollow.IsValid()) { Check(false, TEXT("the flinch test Hollow vanished")); SmokeStep = 99; return; }
		if (SmokeTimer >= 0.5f && SmokeO.X == 0)
		{
			SmokeO.X = 1;
			FPointDamageEvent Ev(4.f, FHitResult(), (Hollow->GetActorLocation() - P->GetActorLocation()).GetSafeNormal2D(), nullptr);
			const int32 B0 = KfBlood::SplatCount();
			Hollow->TakeDamage(4.f, Ev, P->GetController(), P);
			Check(Hollow->IsReacting(), TEXT("a shot Hollow flinches"));
			if (bBlood) Check(KfBlood::SplatCount() > B0, FString::Printf(TEXT("a shot Hollow bleeds onto the floor (%d stains)"), KfBlood::SplatCount() - B0));
		}
		if (SmokeTimer >= 0.56f && SmokeTimer - Dt < 0.56f)
		{
			if (bBlood) Check(KfBlood::LiveCount() > 0, FString::Printf(TEXT("and the stains show on the floor a moment later (%d showing)"), KfBlood::LiveCount()));
			Shot(TEXT("19_blood_hit"));
		}
		if (SmokeTimer >= 0.7f)
		{
			Shot(TEXT("13_flinch"));
			// killed by a blow from the front: it falls (backwards, the way the blow pushed it)
			const FVector Push = (Hollow->GetActorLocation() - P->GetActorLocation()).GetSafeNormal2D();
			SmokeFloor = Hollow->GetActorLocation().Z - Hollow->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			SmokeMark = Hollow->PelvisWorld();
			SmokePelvis0 = SmokePelvisMin = SmokeMark.Z - SmokeFloor;
			SmokePush = Push;
			Hollow->GetCharacterMovement()->StopMovementImmediately();   // standing still: the blow alone decides the fall
			Hollow->Hurt(500.f, Push * 250.0);
			bSmokeLimp = KfMonster::PhysicsAsset() && !FParse::Param(FCommandLine::Get(), TEXT("KfNoRagdoll"));
			if (bSmokeLimp) Check(Hollow->IsDead() && Hollow->IsRagdoll(), FString::Printf(TEXT("a killed Hollow goes limp at once: a ragdoll of %d bodies"), Hollow->RagdollBodies()));
			else if (KfMonster::NumDeaths() > 0) Check(Hollow->IsDead() && Hollow->IsDying(), FString::Printf(TEXT("no ragdoll: a killed Hollow plays a death fall (clip %d)"), Hollow->DeathClip()));
			else Check(Hollow->IsDead() && !Hollow->IsDying(), TEXT("no ragdoll or death clip: the body falls as a rigid piece at once"));
			bSmokeFallChecked = false;
			SmokeSub = 0; SmokeSubT = 0;
			SmokeExtras.Reset();
			SmokeStep = 27; SmokeTimer = 0;
		}
		return;
	case 27: // dead: limp onto the floor and stays a ragdoll you can shoot, cut, grab and throw
	{
		KfRestore(P);
		if (!bSmokeLimp)
		{
			// no ragdoll: the death fall, then a rigid piece where it lands
			if (Hollow.IsValid() && Hollow->IsDying())
			{
				SmokePelvisMin = FMath::Min(SmokePelvisMin, Hollow->PelvisWorld().Z - SmokeFloor);
				if (SmokeTimer > 0.35f && SmokeTimer - Dt <= 0.35f) Shot(TEXT("14_death"));
				if (SmokeTimer < 8.f) return;
			}
			if (!bSmokeFallChecked && KfMonster::NumDeaths() > 0)
			{
				bSmokeFallChecked = true;
				Check(SmokePelvisMin < SmokePelvis0 * 0.65, FString::Printf(TEXT("the death fall ends low (pelvis %.0f -> %.0f cm above the floor)"), SmokePelvis0, SmokePelvisMin));
			}
			if (Hollow.IsValid() && SmokeTimer < 10.f) return;
			Check(!Hollow.IsValid(), TEXT("the fallen body becomes a rigid piece"));
		}
		else
		{
			SmokeSubT += Dt;
			auto Next = [&](int32 S) { SmokeSub = S; SmokeSubT = 0; };
			if (SmokeSub < 6 && (!Hollow.IsValid() || !Hollow->IsRagdoll()))
			{
				Check(false, FString::Printf(TEXT("the corpse is gone or stiff (stage %d)"), SmokeSub));
				SmokeSub = 7;
			}
			APlayerController* PC = Cast<APlayerController>(P->GetController());
			switch (SmokeSub)
			{
			case 0: // falling
				SmokePelvisMin = FMath::Min(SmokePelvisMin, Hollow->PelvisWorld().Z - SmokeFloor);
				if (SmokeSubT > 0.35f && SmokeSubT - Dt <= 0.35f) Shot(TEXT("14_death"));
				if (SmokeSubT > 1.0f && SmokeSubT - Dt <= 1.0f) Shot(TEXT("16_ragdoll"));
				if ((SmokeSubT < 1.5f || Hollow->Ragdoll->IsAnyRigidBodyAwake()) && SmokeSubT < 7.f) return;
				{
					const double Along = FVector::DotProduct(Hollow->PelvisWorld() - SmokeMark, SmokePush);
					Check(SmokePelvisMin < SmokePelvis0 * 0.45, FString::Printf(TEXT("it falls limp to the floor (pelvis %.0f -> %.0f cm above it)"), SmokePelvis0, SmokePelvisMin));
					Check(Along > 10.0, FString::Printf(TEXT("it falls the way the blow pushed it (pelvis %.0f cm along the push)"), Along));
					Check(Hollow->IsRagdoll(), FString::Printf(TEXT("it comes to rest (%.1f s) and stays a ragdoll"), SmokeSubT));
					// a bullet in the corpse's arm
					FHitResult H;
					H.bBlockingHit = true;
					H.ImpactPoint = Hollow->Ragdoll->GetBoneLocation(TEXT("lowerarm_r"));
					FPointDamageEvent Ev(10.f, H, SmokePush, nullptr);
					SmokeMark = H.ImpactPoint;
					SmokeHeld0 = 0;
					SmokeBlood0 = KfBlood::SplatCount();
					Hollow->TakeDamage(10.f, Ev, P->GetController(), P);
					if (bBlood) Check(KfBlood::SplatCount() > SmokeBlood0, TEXT("a shot corpse bleeds"));
				}
				Next(1); return;
			case 1:
				SmokeHeld0 = FMath::Max(SmokeHeld0, FVector::Dist(Hollow->Ragdoll->GetBoneLocation(TEXT("lowerarm_r")), SmokeMark));   // the furthest it jerked
				if (SmokeSubT < 0.4f) return;
				{
					const double Moved = SmokeHeld0;
					Check(Moved > 6.0, FString::Printf(TEXT("a bullet shoves the corpse's arm (%.0f cm)"), Moved));
					// cut off a leg, across the thigh
					USkeletalMeshComponent* R = Hollow->Ragdoll;
					const FVector Th = R->GetBoneLocation(TEXT("thigh_l")), Ca = R->GetBoneLocation(TEXT("calf_l"));
					const FVector N = (Ca - Th).GetSafeNormal();
					SmokeBodies0 = Hollow->RagdollBodies();
					SmokeLimbs0 = Hollow->LimbsLost();
					SmokeBlood0 = KfBlood::SplatCount();
					Check(!N.IsNearlyZero() && RequestSlice(Hollow.Get(), N, FVector::DotProduct(N, (Th + Ca) * 0.5)), TEXT("queue a cut through the corpse's thigh"));
				}
				Next(2); return;
			case 2:
				if (Hollow->LimbsLost() == SmokeLimbs0 && SmokeSubT < 2.f) return;
				if (SmokeSubT < 0.5f || (!Hollow->Ragdoll->IsVisible() && SmokeSubT < 2.f)) return;     // the new ragdoll takes a frame to show
				Check(Hollow->LimbsLost() > SmokeLimbs0 && Hollow->RagdollBodies() < SmokeBodies0 && Hollow->Ragdoll->IsVisible(),
					FString::Printf(TEXT("a corpse can be cut: the leg comes off, the rest stays a ragdoll (%d -> %d bodies, limbs %d -> %d, shown %d)"),
						SmokeBodies0, Hollow->RagdollBodies(), SmokeLimbs0, Hollow->LimbsLost(), (int32)Hollow->Ragdoll->IsVisible()));
				if (bBlood) Check(KfBlood::SplatCount() > SmokeBlood0 && Hollow->BleedingStumps() > 0, FString::Printf(TEXT("the cut corpse bleeds onto the floor (%d stains), its stump dripping"), KfBlood::SplatCount() - SmokeBlood0));
				Shot(TEXT("17_corpse_cut"));
				Next(3); return;
			case 3: // look at its chest, then the grab key
				if (SmokeSubT <= Dt)                         // the first frame of this step
				{
					// the leg just cut off can lie between the camera and the chest (a corpse that fell away
					// from you has its feet towards you), and the grab would take the leg: clear the cut pieces
					const FVector At = Hollow->Ragdoll->GetBoneLocation(TEXT("pelvis"));
					for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It)
						if (!It->IsActorBeingDestroyed() && It->ActorHasTag(KfBlood::FleshTag) && FVector::Dist(It->GetActorLocation(), At) < 400.0) It->Destroy();
				}
				if (PC && PC->PlayerCameraManager)
				{
					const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
					PC->SetControlRotation((Hollow->Ragdoll->GetBoneLocation(TEXT("spine_03")) - Cam).Rotation());
				}
				if (SmokeSubT < 0.25f) return;
				P->Weapons->GrabInput(true);
				{
					// what lies on the line from the camera to its chest, for the log if the grab misses
					FString Seen = TEXT("nothing");
					if (PC && PC->PlayerCameraManager)
					{
						const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(), Chest = Hollow->Ragdoll->GetBoneLocation(TEXT("spine_03"));
						FHitResult H;
						FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeGrabLine), true, P);
						if (GetWorld()->LineTraceSingleByChannel(H, Cam, Chest + (Chest - Cam).GetSafeNormal() * 50.0, ECC_Visibility, Q))
							Seen = FString::Printf(TEXT("%s %.0f cm along, chest %.0f cm"), H.GetActor() ? *H.GetActor()->GetName() : TEXT("?"), H.Distance, FVector::Dist(Cam, Chest));
					}
					const AActor* Held = P->Grabber->IsHolding() ? P->Grabber->GetHeld() : nullptr;
					Check(Held && Held == Hollow.Get(), FString::Printf(TEXT("hold E on a corpse: grabs it by the limb under the crosshair (holding %s; the line to its chest meets %s)"),
						Held ? *Held->GetName() : TEXT("nothing"), *Seen));
				}
				SmokeHeld0 = FVector::Dist(P->Grabber->GetHeldLocation(), P->GetActorLocation());
				Next(4); return;
			case 4:
				if (SmokeSubT < 0.8f) return;
				{
					// the limb held comes to the hold point, out along the view (which looks down at the corpse)
					const FVector Off = P->Grabber->GetTuning().HoldOffset;
					const FRotationMatrix Rv(KfView::Get(P).Rotation);
					const FVector Hold = P->GetActorLocation() + FVector(0, 0, Off.Z) + Rv.GetUnitAxis(EAxis::X) * Off.X + Rv.GetUnitAxis(EAxis::Y) * Off.Y;
					const double Miss = FVector::Dist(Hold, P->Grabber->GetHeldLocation());
					if (Miss >= 50.0 && P->Grabber->IsHolding() && SmokeSubT < 2.5f) return;   // still on its way in
					const double D1 = FVector::Dist(P->Grabber->GetHeldLocation(), P->GetActorLocation());
					Shot(TEXT("18_corpse_grab"));
					Check(P->Grabber->IsHolding() && D1 < FMath::Max(SmokeHeld0 - 80.0, 260.0) && Miss < 50.0,
						FString::Printf(TEXT("the held corpse is pulled in to the hold point (%.0f -> %.0f cm away, the limb %.0f cm from the hold point)"), SmokeHeld0, D1, Miss));
					SmokeMark = Hollow->PelvisWorld();
					P->Grabber->Throw();
					P->Weapons->GrabInput(false);
				}
				Next(5); return;
			case 5:
				if (SmokeSubT < 0.3f) return;
				{
					const double Flew = FVector::Dist(Hollow->PelvisWorld(), SmokeMark);
					Check(!P->Grabber->IsHolding() && Flew > 40.0, FString::Printf(TEXT("thrown: the corpse flies (%.0f cm in 0.3 s)"), Flew));
				}
				// the cap: this many more deaths, and the oldest corpses stiffen into rigid pieces
				for (int32 i = 0; i < MaxRagdolls; ++i)
				{
					FActorSpawnParameters Sp;
					Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					const FVector At = P->GetActorLocation() + P->GetActorRightVector() * (300.0 + 90.0 * i) + FVector(0, 0, 40);
					if (AKfHollow* E = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), At, FRotator::ZeroRotator, Sp)) { SmokeExtras.Add(E); E->Hurt(500.f, FVector::ZeroVector); }
				}
				Next(6); return;
			case 6:
				if (SmokeSubT < 0.2f) return;
				{
					int32 Corpses = 0;
					for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) Corpses += It->IsRagdoll() ? 1 : 0;
					Check(ActiveRagdolls == MaxRagdolls && Corpses == MaxRagdolls && (!Hollow.IsValid() || !Hollow->IsRagdoll()),
						FString::Printf(TEXT("at most %d ragdoll corpses: the oldest becomes a rigid piece (%d limp)"), MaxRagdolls, Corpses));
				}
				Next(7); return;
			default:
				if (SmokeSubT < 1.0f) return;
				for (const TWeakObjectPtr<AKfHollow>& E : SmokeExtras) if (E.IsValid()) E->Destroy();
				SmokeExtras.Reset();
				break;
			}
		}
		P->Jump();
		SmokeO = FVector::ZeroVector;
		SmokeStep = 28; SmokeTimer = 0; return;
	}
	case 28: // Wraith: jump clips, then a flinch (another body: just the blow on the health component)
		KfRestore(P);
		if (P->HasRifle())
		{
			if (P->IsInAirPose() && SmokeO.X == 0) { SmokeO.X = 1; Shot(TEXT("15_jump")); }
			if (P->IsLanding()) SmokeO.Y = 1;
			if (SmokeTimer < 1.2f || (SmokeO.Y == 0 && SmokeTimer < 3.f)) return;
			Check(SmokeO.X == 1, TEXT("a jump plays Wraith's take-off and apex clips"));
			Check(SmokeO.Y == 1, TEXT("and his landing clip"));
		}
		else if (SmokeTimer < 1.2f) return;   // let the jump land
		SmokeBlood0 = KfBlood::SplatCount();
		P->TakeHit(1.f, P->GetActorLocation() + P->GetActorForwardVector() * 200.0);
		if (P->HasRifle()) Check(P->IsFlinching(), TEXT("a blow makes Wraith flinch"));
		if (bBlood) Check(KfBlood::SplatCount() > SmokeBlood0, TEXT("and draws blood"));
		Check(FMath::IsNearlyEqual(P->GetHealth(), 99.f), FString::Printf(TEXT("the blow comes off his health component (%.0f)"), P->GetHealth()));
		P->Life->Regenerate(5.f);   // as if 5 s went by without a hit
		Check(P->GetHealth() >= 100.f, TEXT("and it regenerates after a quiet spell"));
		KfRestore(P);
		SmokeStep = 29; SmokeTimer = 0; return;
	case 29:
		if (SmokeTimer < 0.08f) return;
		Shot(TEXT("20_player_blood"));
		SmokeStep = 30; SmokeTimer = 0; SmokeSub = 0; return;
	case 30: // cut pieces are solid: walk into a crate cut in half and stop at it
	{
		static FVector WalkDir = FVector::ZeroVector, WalkStart = FVector::ZeroVector;
		static double Deepest = -1e9;
		static int32 Cuts0 = 0;
		static TArray<TWeakObjectPtr<AKfDebris>> WalkPieces;
		KfRestore(P);
		const double R = P->GetCapsuleComponent()->GetScaledCapsuleRadius();
		if (SmokeSub == 0)
		{
			if (!UKfSlicerSettings::Get().bPiecesBlockPawns) { SmokeStep = 99; return; }
			if (SmokeTimer < 0.6f) return;   // let the flinch settle
			// a clear stretch of floor ahead (turning until there is one)
			const FVector From = P->GetActorLocation();
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeWalk), false, P);
			FVector Dir = FVector::ZeroVector;
			for (int32 k = 0; k < 8 && Dir.IsZero(); ++k)
			{
				const FVector D = P->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(45.0 * k, FVector::UpVector);
				if (!GetWorld()->SweepTestByObjectType(From, From + D * 450.0, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(70.f), Q)) Dir = D;
			}
			if (Dir.IsZero()) { Check(false, TEXT("found a clear stretch of floor for the walk test")); SmokeStep = 99; return; }
			for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (!It->IsDead() && FVector::Dist(It->GetActorLocation(), From) < 900.0) It->Destroy();
			// earlier steps' pieces out of the corridor
			for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It)
				if (FMath::PointDistToSegment(It->GetActorLocation(), From, From + Dir * 450.0) < 160.0) It->Destroy();
			FHitResult H;
			const FVector Spot = From + Dir * 260.0;
			const double FloorZ = GetWorld()->LineTraceSingleByChannel(H, Spot + FVector(0, 0, 100), Spot - FVector(0, 0, 400), ECC_WorldStatic, Q) ? H.ImpactPoint.Z : From.Z - P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const FVector Center(Spot.X, Spot.Y, FloorZ + 62.0);
			AKfDebris* D = SpawnPiece(MakeRigidFragment(KfMesh::MakeCrate(120)), FTransform(Dir.Rotation(), Center), FVector::ZeroVector, FVector::ZeroVector, false);
			Check(D && D->Mesh->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block, TEXT("a prop blocks the player"));
			Cuts0 = Stats().Cuts;
			// cut across, half way up: the top half sits on the bottom one, both in the way
			if (!D || !RequestSlice(D, FVector::UpVector, Center.Z)) { Check(false, TEXT("queue the crate cut")); SmokeStep = 99; return; }
			WalkDir = Dir; WalkStart = From;
			P->SetActorRotation(Dir.Rotation());
			SmokeSub = 1; SmokeTimer = 0;
			return;
		}
		if (SmokeSub == 1)
		{
			if (Stats().Cuts == Cuts0 && SmokeTimer < 3.f) return;
			WalkPieces.Reset();
			for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It)
				if (FVector::Dist2D(It->GetActorLocation(), WalkStart + WalkDir * 260.0) < 120.0) WalkPieces.Add(*It);
			bool bSolid = WalkPieces.Num() >= 2;
			for (const TWeakObjectPtr<AKfDebris>& W : WalkPieces) if (W.IsValid()) bSolid &= W->Mesh->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
			Check(Stats().Cuts > Cuts0 && bSolid, FString::Printf(TEXT("the crate is cut (%d pieces) and its pieces block the player"), WalkPieces.Num()));
			Deepest = -1e9;
			SmokeMark = FVector::ZeroVector;
			for (const TWeakObjectPtr<AKfDebris>& W : WalkPieces) if (W.IsValid()) SmokeMark += W->GetActorLocation() / WalkPieces.Num();
			SmokeSub = 2; SmokeTimer = 0;
			return;
		}
		if (SmokeSub == 2)
		{
			// walk straight into them for two seconds; the player's body (a capsule a little smaller than its
			// collision, so touching doesn't count) must never be inside a piece
			P->AddMovementInput(WalkDir, 1.f);
			const UCapsuleComponent* Cap = P->GetCapsuleComponent();
			const FCollisionShape Core = FCollisionShape::MakeCapsule((float)(R * 0.6), Cap->GetScaledCapsuleHalfHeight() * 0.85f);
			for (const TWeakObjectPtr<AKfDebris>& W : WalkPieces)
				if (W.IsValid() && W->Mesh->OverlapComponent(P->GetActorLocation(), Cap->GetComponentQuat(), Core)) Deepest = FMath::Max(Deepest, SmokeTimer);
			if (SmokeTimer > 0.9f && SmokeTimer - Dt <= 0.9f) Shot(TEXT("21_walk_into_pieces"));
			if (SmokeTimer < 2.f) return;
			const double Walked = FVector::DotProduct(P->GetActorLocation() - WalkStart, WalkDir);
			Check(Walked > 80.0, FString::Printf(TEXT("the player walked up to the pieces (%.0f cm)"), Walked));
			FVector Now = FVector::ZeroVector;
			for (const TWeakObjectPtr<AKfDebris>& W : WalkPieces) if (W.IsValid()) Now += W->GetActorLocation() / WalkPieces.Num();
			Check(Deepest < 0.0, Deepest < 0.0 ? FString::Printf(TEXT("and never got inside them (they were shoved %.0f cm)"), FVector::Dist2D(Now, SmokeMark))
				: FString::Printf(TEXT("and never got inside them (inside one %.2f s in)"), Deepest));
			for (const TWeakObjectPtr<AKfDebris>& W : WalkPieces) if (W.IsValid()) W->Destroy();
			SmokeStep = 40; SmokeTimer = 0; SmokeSub = 0;
			return;
		}
		return;
	}
	case 40: // a corpse in the way is shoved along by walking into it
	{
		static FVector ShoveDir = FVector::ZeroVector, ShoveStart = FVector::ZeroVector, Pelvis0 = FVector::ZeroVector;
		static TWeakObjectPtr<AKfHollow> Corpse;
		static int32 Shoves0 = 0;
		KfRestore(P);
		if (SmokeSub == 0)
		{
			if (!KfMonster::PhysicsAsset() || FParse::Param(FCommandLine::Get(), TEXT("KfNoRagdoll"))) { SmokeStep = 41; SmokeSub = 0; SmokeTimer = 0; return; }
			const FVector From = P->GetActorLocation();
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeShove), false, P);
			ShoveDir = FVector::ZeroVector;
			for (int32 k = 0; k < 8 && ShoveDir.IsZero(); ++k)
			{
				const FVector D = P->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(45.0 * k, FVector::UpVector);
				if (!GetWorld()->SweepTestByObjectType(From, From + D * 500.0, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(80.f), Q)) ShoveDir = D;
			}
			if (ShoveDir.IsZero()) { Check(false, TEXT("found a clear stretch of floor for the corpse shove test")); SmokeStep = 99; return; }
			for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It)
				if (FMath::PointDistToSegment(It->GetActorLocation(), From, From + ShoveDir * 500.0) < 180.0) It->Destroy();
			for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (FVector::Dist(It->GetActorLocation(), From) < 900.0) It->Destroy();
			FActorSpawnParameters Sp;
			Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			Corpse = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), From + ShoveDir * 200.0, (-ShoveDir).Rotation(), Sp);
			ShoveStart = From;
			P->SetActorRotation(ShoveDir.Rotation());
			SmokeSub = 1; SmokeTimer = 0;
			return;
		}
		if (!Corpse.IsValid()) { Check(false, TEXT("the corpse shove test Hollow vanished")); SmokeStep = 99; return; }
		if (SmokeSub == 1)
		{
			if (SmokeTimer < 0.5f) return;
			Corpse->GetCharacterMovement()->StopMovementImmediately();
			Corpse->Hurt(500.f, ShoveDir * 60.0);   // it drops where it stands
			SmokeSub = 2; SmokeTimer = 0;
			return;
		}
		if (SmokeSub == 2)
		{
			if (SmokeTimer < 2.2f) return;   // lying still
			Check(Corpse->IsRagdoll(), TEXT("a corpse lies in the player's way"));
			UE_LOG(LogKerfline, Display, TEXT("KFSMOKE shove corpse capsule: enabled %d (component %d), actor collision %d, dead %d, at %s, pelvis %s"),
				(int32)Corpse->GetCapsuleComponent()->GetCollisionEnabled(), (int32)Corpse->GetCapsuleComponent()->BodyInstance.GetCollisionEnabled(), Corpse->GetActorEnableCollision() ? 1 : 0,
				Corpse->IsDead() ? 1 : 0, *Corpse->GetActorLocation().ToCompactString(), *Corpse->PelvisWorld().ToCompactString());
			Pelvis0 = Corpse->PelvisWorld();
			Shoves0 = Corpse->ShoveCount();
			ShoveStart = P->GetActorLocation();
			SmokeSub = 3; SmokeTimer = 0;
			return;
		}
		if (SmokeSub == 3)
		{
			P->AddMovementInput(ShoveDir, 1.f);
			if (SmokeTimer > 1.0f && SmokeTimer - Dt <= 1.0f) Shot(TEXT("22_shove_corpse"));
			if (FMath::FloorToInt(SmokeTimer * 2) != FMath::FloorToInt((SmokeTimer - Dt) * 2))
			{
				// what is in the way, if anything
				const UCapsuleComponent* Cap = P->GetCapsuleComponent();
				FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeShoveDbg), false, P);
				FCollisionResponseParams RP; Cap->InitSweepCollisionParams(Q, RP);
				FHitResult H;
				const bool bHit = GetWorld()->SweepSingleByChannel(H, P->GetActorLocation(), P->GetActorLocation() + ShoveDir * 30.0, Cap->GetComponentQuat(), Cap->GetCollisionObjectType(), Cap->GetCollisionShape(), Q, RP);
				UE_LOG(LogKerfline, Display, TEXT("KFSMOKE shove t %.1f: speed %.0f mode %d input %s, blocked by %s / %s (%s)"), SmokeTimer, P->GetVelocity().Size2D(), (int32)P->GetCharacterMovement()->MovementMode.GetValue(),
					*P->GetPendingMovementInputVector().ToCompactString(), bHit && H.GetActor() ? *H.GetActor()->GetName() : TEXT("-"), bHit && H.GetComponent() ? *H.GetComponent()->GetName() : TEXT("-"),
					bHit && H.GetComponent() ? *UEnum::GetValueAsString(H.GetComponent()->GetCollisionObjectType()) : TEXT(""));
			}
			if (SmokeTimer < 2.5f) return;
			const double Moved = FVector::DotProduct(Corpse->PelvisWorld() - Pelvis0, ShoveDir);
			const double Walked = FVector::DotProduct(P->GetActorLocation() - ShoveStart, ShoveDir);
			Check(Corpse->ShoveCount() > Shoves0 && Moved > 25.0,
				FString::Printf(TEXT("walking into the corpse shoves it along (%.0f cm the way you walk, %d frames of contact)"), Moved, Corpse->ShoveCount() - Shoves0));
			Check(Walked > 120.0, FString::Printf(TEXT("and it doesn't stop you dead (you walked %.0f cm)"), Walked));
			Check(Corpse->IsRagdoll(), TEXT("it is still a ragdoll after"));
			Corpse->Destroy();
			SmokeStep = 41; SmokeTimer = 0; SmokeSub = 0;
			return;
		}
		return;
	}
	case 41: // the pin: hurl a corpse at a wall, then at the ground; lightning holds it 10 s, then it drops
	{
		static TWeakObjectPtr<AKfHollow> Body;
		static TWeakObjectPtr<AKfPin> Pin;
		static FVector WallPoint = FVector::ZeroVector, Held0 = FVector::ZeroVector, FloorPoint = FVector::ZeroVector;
		static float PinT = 0;
		static bool bGlowSeen = false;
		KfRestore(P);
		auto AimAt = [P](const FVector& At)
		{
			if (AController* Ctl = P->GetController()) Ctl->SetControlRotation((At - KfView::Get(P).Location).Rotation());
		};
		if (SmokeSub == 0)
		{
			if (!KfMonster::PhysicsAsset() || FParse::Param(FCommandLine::Get(), TEXT("KfNoRagdoll"))) { SmokeStep = 42; SmokeSub = 0; return; }
			// a wall 5 to 14 m away, square on
			const FVector From = P->GetActorLocation() + FVector(0, 0, 40);
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokePin), false, P);
			FVector Dir = FVector::ZeroVector;
			for (int32 k = 0; k < 16 && Dir.IsZero(); ++k)
			{
				const FVector D = FVector::ForwardVector.RotateAngleAxis(22.5 * k, FVector::UpVector);
				FHitResult H;
				if (GetWorld()->LineTraceSingleByObjectType(H, From, From + D * 1400.0, FCollisionObjectQueryParams(ECC_WorldStatic), Q)
					&& H.Distance > 500.0 && FMath::Abs(H.ImpactNormal.Z) < 0.3 && FVector::DotProduct(FVector(H.ImpactNormal), -D) > 0.7) { Dir = D; WallPoint = H.ImpactPoint; }
			}
			if (Dir.IsZero()) { Check(false, TEXT("found a wall to pin a body to")); SmokeStep = 42; SmokeSub = 0; return; }
			for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (FVector::Dist(It->GetActorLocation(), From) < 1500.0) It->Destroy();
			for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It) if (FMath::PointDistToSegment(It->GetActorLocation(), From, WallPoint) < 250.0) It->Destroy();
			FActorSpawnParameters Sp;
			Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			Body = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), P->GetActorLocation() + Dir * 220.0, (-Dir).Rotation(), Sp);
			AimAt(WallPoint);
			SmokeSub = 1; SmokeTimer = 0;
			return;
		}
		if (!Body.IsValid()) { Check(false, TEXT("the pin test body vanished")); SmokeStep = 42; SmokeSub = 0; return; }
		switch (SmokeSub)
		{
		case 1:
			if (SmokeTimer < 0.5f) return;
			Body->GetCharacterMovement()->StopMovementImmediately();
			Body->Hurt(500.f, FVector::ZeroVector);
			SmokeSub = 2; SmokeTimer = 0;
			return;
		case 2:   // it has dropped: pick it up
			if (SmokeTimer < 1.2f) return;
			AimAt(WallPoint);
			Check(Body->IsRagdoll() && P->Grabber && P->Grabber->GrabActor(Body.Get(), Body->PelvisWorld()), TEXT("pin: hold E picks up the corpse"));
			SmokeSub = 3; SmokeTimer = 0;
			return;
		case 3:   // hurled at the wall
			AimAt(WallPoint);
			if (SmokeTimer < 0.8f) return;
			Pin = P->PinThrow();
			Check(Pin.IsValid() && P->Grabber->GetHeld() == nullptr, TEXT("F hurls it at the crosshair"));
			SmokeSub = 4; SmokeTimer = 0;
			return;
		case 4:
			if (Pin.IsValid() && !Pin->IsPinned() && SmokeTimer < 2.5f) return;
			Check(Pin.IsValid() && Pin->IsPinned() && Pin->GetSurface() == EKfPinSurface::Wall,
				FString::Printf(TEXT("it strikes the wall, detected as a wall, and is pinned there (%s)"), Pin.IsValid() ? AKfPin::SurfaceName(Pin->GetSurface()) : TEXT("no pin")));
			if (!Pin.IsValid() || !Pin->IsPinned()) { SmokeStep = 42; SmokeSub = 0; return; }
			Held0 = Body->PelvisWorld();
			bGlowSeen = false;
			SmokeSub = 5; SmokeTimer = 0;
			return;
		case 5:   // held for 10 s, crackling, then dropped
		{
			if (Pin.IsValid()) { PinT = Pin->PinnedFor(); bGlowSeen |= Pin->GlowIntensity() > 0.f; }
			if (SmokeTimer > 1.f && SmokeTimer - Dt <= 1.f)
			{
				Shot(TEXT("23_pinned_wall"));
				Check(Pin.IsValid() && Pin->ArcVertexCount() > 0 && bGlowSeen, FString::Printf(TEXT("lightning crackles around it (%d arc vertices, a flickering light)"), Pin.IsValid() ? Pin->ArcVertexCount() : 0));
			}
			if (SmokeTimer > 9.f && SmokeTimer - Dt <= 9.f)
				Check(Pin.IsValid() && FVector::Dist(Body->PelvisWorld(), Held0) < 30.0,
					FString::Printf(TEXT("9 s on it is still held on the wall (moved %.0f cm, where gravity would have dropped it)"), FVector::Dist(Body->PelvisWorld(), Held0)));
			if (SmokeTimer < 11.f) return;
			const double Drop = Held0.Z - Body->PelvisWorld().Z;
			Check(!Pin.IsValid() && Drop > 25.0, FString::Printf(TEXT("after %.1f s the lightning lets go and it drops (%.0f cm)"), PinT, Drop));
			Shot(TEXT("24_pin_dropped"));
			SmokeSub = 6; SmokeTimer = 0;
			return;
		}
		case 6:   // and at the ground
			if (SmokeTimer < 1.2f) return;
			{
				// open floor a few metres off, with nothing standing between
				FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokePin), false, P);
				Q.AddIgnoredActor(Body.Get());
				const FVector From = P->GetActorLocation() + FVector(0, 0, 40);
				FloorPoint = FVector::ZeroVector;
				for (int32 k = 0; k < 16 && FloorPoint.IsZero(); ++k)
				{
					const FVector D = FVector::ForwardVector.RotateAngleAxis(22.5 * k, FVector::UpVector);
					if (GetWorld()->SweepTestByObjectType(From, From + D * 500.0, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(90.f), Q)) continue;
					FHitResult H;
					const FVector Spot = From + D * 350.0;
					if (GetWorld()->LineTraceSingleByObjectType(H, Spot, Spot - FVector(0, 0, 400), FCollisionObjectQueryParams(ECC_WorldStatic), Q) && H.ImpactNormal.Z > 0.9) FloorPoint = H.ImpactPoint;
				}
				if (FloorPoint.IsZero() && GoHome()) { SmokeTimer = 0; return; }   // look again from there
				if (FloorPoint.IsZero()) { Check(false, TEXT("found open floor to pin a body to")); SmokeStep = 42; SmokeSub = 0; return; }
			}
			AimAt(FloorPoint);
			Check(P->Grabber->GrabActor(Body.Get(), Body->PelvisWorld()), TEXT("picked up again"));
			SmokeSub = 7; SmokeTimer = 0;
			return;
		case 7:
			AimAt(FloorPoint);
			if (SmokeTimer < 0.8f) return;
			Pin = P->PinThrow();
			SmokeSub = 8; SmokeTimer = 0;
			return;
		case 8:
			if (Pin.IsValid() && !Pin->IsPinned() && SmokeTimer < 2.5f) return;
			Check(Pin.IsValid() && Pin->IsPinned() && Pin->GetSurface() == EKfPinSurface::Ground,
				FString::Printf(TEXT("hurled down, it is pinned to the ground, detected as ground (%s)"), Pin.IsValid() ? AKfPin::SurfaceName(Pin->GetSurface()) : TEXT("no pin")));
			SmokeSub = 9; SmokeTimer = 0;
			return;
		case 9:
			if (SmokeTimer < 0.6f) return;
			Shot(TEXT("25_pinned_ground"));
			if (Pin.IsValid()) Pin->Destroy();
			Body->Destroy();
			SmokeStep = 42; SmokeSub = 0; SmokeTimer = 0;
			return;
		}
		return;
	}
	case 42: // the rewind: a crate cut twice flies back together, whole, where it stood; a Hollow gets its arm back
	{
		static TWeakObjectPtr<AKfHollow> RwHollow;
		static FVector RwAt = FVector::ZeroVector, RwDir = FVector::ZeroVector, RwHollowAt = FVector::ZeroVector;
		static double RwVolume = 0;
		static float RwTook = 0;
		UKfSliceSubsystem* Sub = Slicer();
		auto PiecesNear = [this](const FVector& At, double R)
		{
			TArray<AKfDebris*> Out;
			for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It) if (!It->IsActorBeingDestroyed() && FVector::Dist(It->GetActorLocation(), At) < R) Out.Add(*It);
			return Out;
		};
		switch (SmokeSub)
		{
		case 0:
		{
			if (!Sub) { Check(false, TEXT("the slice subsystem is there for the rewind")); SmokeStep = 43; SmokeSub = 0; SmokeTimer = 0; return; }
			const FVector From = P->GetActorLocation();
			FCollisionQueryParams Q(SCENE_QUERY_STAT(KfSmokeRewind), false, P);
			FVector Dir = FVector::ZeroVector;
			for (int32 k = 0; k < 8 && Dir.IsZero(); ++k)
			{
				const FVector D = P->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(45.0 * k, FVector::UpVector);
				if (!GetWorld()->SweepTestByObjectType(From, From + D * 600.0, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(70.f), Q)) Dir = D;
			}
			if (Dir.IsZero() && GoHome()) return;                             // look again from there next frame
			if (Dir.IsZero()) { Check(false, TEXT("found a clear stretch of floor for the rewind test")); SmokeStep = 43; SmokeSub = 0; SmokeTimer = 0; return; }
			for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It) if (FVector::Dist(It->GetActorLocation(), From) < 1000.0) It->Destroy();
			for (TActorIterator<AKfDebris> It(GetWorld()); It; ++It)
				if (FMath::PointDistToSegment(It->GetActorLocation(), From, From + Dir * 700.0) < 320.0) It->Destroy();
			FHitResult H;
			const FVector Spot = From + Dir * 300.0;
			const double FloorZ = GetWorld()->LineTraceSingleByChannel(H, Spot + FVector(0, 0, 100), Spot - FVector(0, 0, 400), ECC_WorldStatic, Q) ? H.ImpactPoint.Z : From.Z - P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			RwAt = FVector(Spot.X, Spot.Y, FloorZ + 62.0);
			RwDir = Dir;
			P->SetActorRotation(Dir.Rotation());
			AKfDebris* D = SpawnPiece(MakeRigidFragment(KfMesh::MakeCrate(120)), FTransform(Dir.Rotation(), RwAt), FVector::ZeroVector, FVector::ZeroVector, false);
			if (D) { D->Mesh->SetSimulatePhysics(false); RwVolume = D->GetVolume(); }
			const FVector N = FVector(0.35, -0.2, 1.0).GetSafeNormal();
			Check(D && RequestSlice(D, N, FVector::DotProduct(N, RwAt)), TEXT("queue the first cut of the rewind crate"));
			SmokeSub = 1; SmokeTimer = 0;
			return;
		}
		case 1:   // the bigger half, cut again
			if (!bIdle && SmokeTimer < 5.f) return;
			{
				AKfDebris* Big = nullptr;
				for (AKfDebris* D : PiecesNear(RwAt, 250.0)) if (!Big || D->GetVolume() > Big->GetVolume()) Big = D;
				Check(Big && Sub->RewindFamilyOf(Big).IsSet(), TEXT("a cut piece remembers what it was cut from"));
				const FVector N = FVector(1.0, 0.3, 0.1).GetSafeNormal();
				if (!Big || !RequestSlice(Big, N, FVector::DotProduct(N, Big->GetActorLocation()))) { Check(false, TEXT("queue the second cut of the rewind crate")); SmokeStep = 43; SmokeSub = 0; SmokeTimer = 0; return; }
			}
			SmokeSub = 2; SmokeTimer = 0;
			return;
		case 2:   // let the pieces fall, then hold G with the crosshair on them
			if ((!bIdle && SmokeTimer < 5.f) || SmokeTimer < 1.f) return;
			{
				const TArray<AKfDebris*> Near = PiecesNear(RwAt, 300.0);
				const FKfRewindFamily F = Near.Num() > 0 ? Sub->RewindFamilyOf(Near[0]) : FKfRewindFamily();
				Check(Near.Num() == 3 && F.IsSet() && Sub->RewindCutsLeft(F) == 2, FString::Printf(TEXT("three pieces, two cuts to undo (%d pieces, %d cuts)"), Near.Num(), Sub->RewindCutsLeft(F)));
				if (APlayerController* PC = Cast<APlayerController>(P->GetController()))
				{
					const KfView::FView V = KfView::Get(P);
					PC->SetControlRotation((RwAt - FVector(0, 0, 30) - V.Location).Rotation());
				}
				KfSmokeKey(P, EKeys::G, IE_Pressed);
			}
			SmokeSub = 3; SmokeTimer = 0;
			return;
		case 3:
			if (SmokeTimer > 0.1f && SmokeTimer - Dt <= 0.1f)
				Check(Sub->IsRewinding() && P->Rewind->GetState() == EKfRewindState::Rewinding, TEXT("holding G sends the pieces flying back"));
			if (SmokeTimer > 0.3f && SmokeTimer - Dt <= 0.3f) Shot(TEXT("26_rewind"));
			if (P->Rewind->GetState() != EKfRewindState::Done && SmokeTimer < 5.f) return;
			RwTook = SmokeTimer;
			Check(P->Rewind->GetState() == EKfRewindState::Done, FString::Printf(TEXT("the rewind finished: whole again (%.1f s)"), RwTook));
			KfSmokeKey(P, EKeys::G, IE_Released);
			{
				const TArray<AKfDebris*> Near = PiecesNear(RwAt, 300.0);
				AKfDebris* Whole = Near.Num() == 1 ? Near[0] : nullptr;
				Check(Whole && FVector::Dist(Whole->GetActorLocation(), RwAt) < 2.0 && FMath::Abs(Whole->GetVolume() - RwVolume) < RwVolume * 0.001,
					FString::Printf(TEXT("the crate stands whole where it was cut (%d pieces there, %.1f cm off, %.0f of %.0f cm3)"), Near.Num(),
						Whole ? FVector::Dist(Whole->GetActorLocation(), RwAt) : -1.0, Whole ? Whole->GetVolume() : 0.0, RwVolume));
				Check(Whole && !Whole->Mesh->IsSimulatingPhysics() && !Sub->RewindFamilyOf(Whole).IsSet(), TEXT("it is as it was before the first cut: standing still, nothing left to undo"));
				const FVector N = FVector(0, 1, 0.2).GetSafeNormal();
				CutsBefore = Stats().Cuts;
				Check(Whole && RequestSlice(Whole, N, FVector::DotProduct(N, RwAt)), TEXT("queue a cut of the rewound crate"));
			}
			SmokeSub = 4; SmokeTimer = 0;
			return;
		case 4:
			// the cut to finish, and a few frames for the component to see that G is up
			if ((!bIdle || SmokeTimer < 0.15f) && SmokeTimer < 5.f) return;
			Check(Stats().Cuts == CutsBefore + 1 && Stats().LastFragments == 2, TEXT("the rewound crate cuts like new"));
			Check(P->Rewind->GetState() == EKfRewindState::Idle && !P->Rewind->IsHeld(), TEXT("the rewind stops when G is let go"));
			if (!KfMonster::Get().bValid) { UE_LOG(LogKerfline, Display, TEXT("KFSMOKE skip: Hollow rewind (no Hollow body in this project)")); SmokeStep = 43; SmokeSub = 0; SmokeTimer = 0; return; }
			{
				for (AKfDebris* D : PiecesNear(RwAt, 300.0)) D->Destroy();
				// a clean slate where it stands: any severed piece found there afterwards is from its own cut
				const FVector At = P->GetActorLocation() + RwDir * 400.0;
				for (AKfDebris* D : PiecesNear(At, 600.0)) if (D->ActorHasTag(KfBlood::FleshTag)) D->Destroy();
				FActorSpawnParameters Sp;
				Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
				RwHollow = GetWorld()->SpawnActor<AKfHollow>(AKfHollow::StaticClass(), At, (-RwDir).Rotation(), Sp);
				Check(RwHollow.IsValid(), TEXT("spawn a Hollow for the rewind"));
				if (RwHollow.IsValid()) { RwHollow->bFrozen = true; RwHollow->bArmOutTest = true; }
			}
			SmokeSub = 5; SmokeTimer = 0;
			return;
		case 5:   // its right arm off
			if (SmokeTimer < 0.6f) return;
			if (!RwHollow.IsValid()) { Check(false, TEXT("the rewind Hollow vanished")); SmokeStep = 43; SmokeSub = 0; SmokeTimer = 0; return; }
			{
				const FTransform Xf = RwHollow->BodyTransform();
				const FVector ShR = Xf.TransformPosition(RwHollow->Rig.BonePos(RwHollow->Rig.Bone(TEXT("upperarm_r"))));
				const FVector ShL = Xf.TransformPosition(RwHollow->Rig.BonePos(RwHollow->Rig.Bone(TEXT("upperarm_l"))));
				const FVector N = (ShR - ShL).GetSafeNormal2D();
				Check(!N.IsNearlyZero() && RequestSlice(RwHollow.Get(), N, FVector::DotProduct(N, ShR + N * 14.0)), TEXT("queue the rewind Hollow's arm cut"));
			}
			SmokeSub = 6; SmokeTimer = 0;
			return;
		case 6:
			if ((!bIdle && SmokeTimer < 5.f) || SmokeTimer < 0.8f) return;   // the arm drops
			{
				const FKfRewindFamily F = RwHollow.IsValid() ? Sub->RewindFamilyOf(RwHollow.Get()) : FKfRewindFamily();
				Check(RwHollow.IsValid() && !RwHollow->IsIntact() && RwHollow->GetHealth() < AKfHollow::MaxHealth, TEXT("the rewind Hollow lost its arm (and some health)"));
				Check(F.IsSet() && Sub->RewindCutsLeft(F) == 1, TEXT("it remembers what it lost"));
				RwHollowAt = RwHollow.IsValid() ? RwHollow->GetActorLocation() : FVector::ZeroVector;
				Check(F.IsSet() && Sub->RewindStep(F), TEXT("start the Hollow's rewind"));
			}
			SmokeSub = 7; SmokeTimer = 0;
			return;
		case 7:
			if (SmokeTimer > 0.25f && SmokeTimer - Dt <= 0.25f) Shot(TEXT("27_rewind_hollow"));
			if (Sub->IsRewinding() && SmokeTimer < 3.f) return;
			{
				AKfHollow* NewH = nullptr;
				for (TActorIterator<AKfHollow> It(GetWorld()); It; ++It)
					if (!It->IsActorBeingDestroyed() && FVector::Dist2D(It->GetActorLocation(), RwHollowAt) < 300.0) NewH = *It;
				int32 Flesh = 0;
				FString Ages;
				for (AKfDebris* D : PiecesNear(RwHollowAt, 400.0))
					if (D->ActorHasTag(KfBlood::FleshTag)) { ++Flesh; Ages += FString::Printf(TEXT(" %.1fs old"), D->GetGameTimeSinceCreation()); }
				Check(!RwHollow.IsValid() && NewH && NewH->IsIntact() && !NewH->IsDead() && NewH->GetHealth() >= AKfHollow::MaxHealth,
					TEXT("a whole Hollow stands where the cut one was, at full health"));
				Check(Flesh == 0, FString::Printf(TEXT("its arm flew back: no severed piece is left (%d%s)"), Flesh, *Ages));
				if (NewH) NewH->Destroy();
			}
			SmokeStep = 43; SmokeSub = 0; SmokeTimer = 0;
			return;
		}
		return;
	}
	case 43: // the comic look (Kerf Comic): on from the start, F2 turns it off and on again
	{
		const bool bWantComic = !FParse::Param(FCommandLine::Get(), TEXT("KfNoComic"));
		if (SmokeSub == 0)
		{
			Check(UKfComicLibrary::IsComicEnabled() == bWantComic, bWantComic ? TEXT("the comic look is on from the start") : TEXT("-KfNoComic starts without the comic look"));
			KfSmokeKey(P, EKeys::F2, IE_Pressed);
			SmokeSub = 1; SmokeTimer = 0;
		}
		else if (SmokeSub == 1 && SmokeTimer > 0.15f) { KfSmokeKey(P, EKeys::F2, IE_Released); SmokeSub = 2; SmokeTimer = 0; }
		else if (SmokeSub == 2 && SmokeTimer > 0.15f)
		{
			Check(UKfComicLibrary::IsComicEnabled() != bWantComic, TEXT("F2 flips the comic look"));
			KfSmokeKey(P, EKeys::F2, IE_Pressed);
			SmokeSub = 3; SmokeTimer = 0;
		}
		else if (SmokeSub == 3 && SmokeTimer > 0.15f) { KfSmokeKey(P, EKeys::F2, IE_Released); SmokeSub = 4; SmokeTimer = 0; }
		else if (SmokeSub == 4 && SmokeTimer > 0.15f)
		{
			Check(UKfComicLibrary::IsComicEnabled() == bWantComic, TEXT("F2 again brings it back"));
			IConsoleVariable* Bands = IConsoleManager::Get().FindConsoleVariable(TEXT("r.KerfComic.Bands"));
			IConsoleVariable* Outline = IConsoleManager::Get().FindConsoleVariable(TEXT("r.KerfComic.Outline"));
			Check(Bands && Outline && Bands->GetInt() > 0 && Outline->GetFloat() > 0.f, TEXT("the comic settings are there: ink lines and cel bands"));
			// the open character ships with the repository: it must load and stand like a person
			const KfOpenMan::FData& O = KfOpenMan::Get();
			Check(KfOpenMan::IsAvailable() && O.bValid, FString::Printf(TEXT("the open character loads (%s)"), O.bValid ? TEXT("ok") : *O.Error));
			if (O.bValid)
			{
				Check(O.Height > 150.0 && O.Height < 200.0 && O.Skel.Num() >= 24, FString::Printf(TEXT("it stands %.0f cm tall on %d bones"), O.Height, O.Skel.Num()));
				Check(O.GroundSpeed[KfOpenMan::Run] > 200.f && O.GroundSpeed[KfOpenMan::Walk] > 60.f,
					FString::Printf(TEXT("its feet move at a walk (%.0f cm/s) and a run (%.0f cm/s)"), O.GroundSpeed[KfOpenMan::Walk], O.GroundSpeed[KfOpenMan::Run]));
				bool bClips = true;
				for (int32 c = 0; c < KfOpenMan::ClipCount; ++c) bClips &= O.Clips.IsValidIndex(c) && O.Clips[c] != nullptr;
				Check(bClips, TEXT("all its clips are there"));
			}
			if (KfOpenMan::IsForced())
			{
				Check(KfMonster::IsOpenMan(), TEXT("-KfOpenBody: the Hollows wear the open character"));
				const UPhysicsAsset* PA = KfMonster::PhysicsAsset();
				Check(PA && PA->SkeletalBodySetups.Num() >= 10, FString::Printf(TEXT("its ragdoll has %d bodies"), PA ? PA->SkeletalBodySetups.Num() : 0));
			}
			SmokeStep = 99; SmokeTimer = 0;
		}
		return;
	}
	default:
		if (SmokeStep == 99)
		{
			UE_LOG(LogKerfline, Display, TEXT("KFSMOKE done: %d failure(s)"), SmokeFailures);
			SmokeStep = 100;
			if (FParse::Param(FCommandLine::Get(), TEXT("KfAutoQuit")))
			{
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0)) PC->ConsoleCommand(TEXT("quit"));
			}
		}
		return;
	}
}

