// Kerfline - the subway tunnel (Modular Subway Tunnels pack).
//
// Pieces are placed in "box space": the pack's double-track tunnel box with its origin at a section's
// corner, sections running down -Y, the outer walls at x = 0 and x = 1571, the arches between the bays
// at x = 744 .. 827, its floor at z = 0. The offsets come from the pack's own Metro map (lamp height,
// rail and track bed placement, the gate inside its doorway). BoxToActor turns box space into the
// actor's: the tunnel along +X, centred on the origin, the walking floor (top of the track bed) at z = 0.
#include "KfSubway.h"
#include "KfGameMode.h"
#include "KfMeshes.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogKfSubway, Log, All);

namespace
{
	enum EPart : int32 { Box, Bed, Rail, Strip, Lamp, Pipe, Clamp, Doorway, Gate, Train, Railcar, Panel, PartCount };
	struct FPartInfo { const TCHAR* Name; const TCHAR* Mesh; bool bCollide; };
	const FPartInfo GParts[PartCount] = {
		{ TEXT("Box"),     TEXT("Tunnel/SM_Tunnel_concrete_duble_box"), false },  // the hull collides instead
		{ TEXT("Bed"),     TEXT("Tunnel/SM_Plane_Tunnel_concrete_box"), false },
		{ TEXT("Rail"),    TEXT("Tunnel/SM_Railway"), false },
		{ TEXT("Strip"),   TEXT("Tunnel/SM_Tunnel_concrete_box_light"), false },
		{ TEXT("Lamp"),    TEXT("light/SM_light_light_light_galogen_1_big"), false },
		{ TEXT("Pipe"),    TEXT("Tube/SM_tube_1_2"), false },
		{ TEXT("Clamp"),   TEXT("Tube/SM_tube_1_16"), false },
		{ TEXT("Doorway"), TEXT("Tunnel/SM_Hermetic_Gates_Door_Way"), true },
		{ TEXT("Gate"),    TEXT("Doors/SM_Hermetic_Gates"), true },
		{ TEXT("Train"),   TEXT("Train/SM_train_2"), true },
		{ TEXT("Railcar"), TEXT("Train/SM_MK2-15"), true },
		{ TEXT("Panel"),   TEXT("Electrical_equipment/SM_Electrical_Panel_1"), true },
	};
	const TCHAR* GPackRoot = TEXT("/Game/ModularSubwayTunnels/Meshes/");

	// box space -> actor space
	const FTransform& BoxToActor()
	{
		static const FTransform X(FRotator(0, 90, 0), FVector(-AKfSubway::HalfLen, -AKfSubway::HalfWidth, -AKfSubway::Drop));
		return X;
	}
	constexpr double BoxW = 1571, BayA = 372, BayB = 1199, RailA = 366, RailB = 1206, LampZ = 370;
	double SectionY(int32 k) { return -k * AKfSubway::SegLen; }           // box-space y of section k's start
	double ActorX(double BoxY) { return -BoxY - AKfSubway::HalfLen; }

	// the doorways: the west wall (x = -HalfLen) is open in bay A, the east wall (x = +HalfLen) in bay B
	constexpr double OpenWestY = -AKfSubway::BayY, OpenEastY = AKfSubway::BayY;
	constexpr double DoorHalf = 248, DoorTop = 404;   // opening half width and height over the floor

	struct FLight { FVector Pos; FLinearColor Color; float Lumens; float Radius; bool bShadows; bool bFlicker; };
	TArray<FLight> LightTable()
	{
		using S = AKfSubway;
		TArray<FLight> L;
		const FLinearColor Lamp(1.f, 0.86f, 0.66f);  // old halogen
		for (int32 k = 0; k < S::Segments; ++k)
		{
			const double X = ActorX(SectionY(k) - S::SegLen / 2);
			for (const int32 Side : { -1, 1 })
				L.Add({ FVector(X, Side * (S::HalfWidth - 70), LampZ - S::Drop - 40), Lamp, 9000.f, 1700.f, (k % 3 == 1) && (Side > 0) == (k % 2 == 0), (k == 2 && Side < 0) || (k == 6 && Side > 0) });
		}
		// red emergency lamps over the open doorways, and a dim red glow in the dead ends behind them
		const FLinearColor Red(1.f, 0.1f, 0.06f);
		L.Add({ FVector(-S::HalfLen + 140, OpenWestY, DoorTop + 60), Red, 7000.f, 1500.f, false, true });
		L.Add({ FVector(S::HalfLen - 140, OpenEastY, DoorTop + 60), Red, 7000.f, 1500.f, false, false });
		L.Add({ FVector(-S::HalfLen - 650, OpenWestY, 380), Red, 2200.f, 1100.f, false, false });
		L.Add({ FVector(S::HalfLen + 650, OpenEastY, 380), Red, 2200.f, 1100.f, false, true });
		return L;
	}
}

bool AKfSubway::IsAvailable()
{
	static const bool bHas = FPackageName::DoesPackageExist(FString(GPackRoot) + GParts[Box].Mesh);
	return bHas;
}

AKfSubway::AKfSubway()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	for (int32 p = 0; p < PartCount; ++p)
	{
		UInstancedStaticMeshComponent* C = CreateDefaultSubobject<UInstancedStaticMeshComponent>(*FString::Printf(TEXT("Part_%s"), GParts[p].Name));
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionProfileName(GParts[p].bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		Parts.Add(C);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	Hull = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Root);
	Hull->SetMobility(EComponentMobility::Movable);
	Hull->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Hull->SetVisibility(false);                   // collision only
	Hull->SetCastShadow(false);
	Backing = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Backing"));
	Backing->SetupAttachment(Root);
	Backing->SetMobility(EComponentMobility::Movable);
	Backing->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	if (Cube.Succeeded()) { Hull->SetStaticMesh(Cube.Object); Backing->SetStaticMesh(Cube.Object); }

	const TArray<FLight> LT = LightTable();
	for (int32 i = 0; i < LT.Num(); ++i)
	{
		UPointLightComponent* C = CreateDefaultSubobject<UPointLightComponent>(*FString::Printf(TEXT("Light_%d"), i));
		C->SetupAttachment(Root);
		C->SetMobility(EComponentMobility::Movable);
		C->SetRelativeLocation(LT[i].Pos);
		C->SetIntensityUnits(ELightUnits::Lumens);
		C->SetIntensity(LT[i].Lumens);
		C->SetLightColor(LT[i].Color);
		C->SetAttenuationRadius(LT[i].Radius);
		C->SetCastShadows(LT[i].bShadows);
		Lights.Add(C);
	}
	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Fog->SetupAttachment(Root);
	Fog->SetFogDensity(0.03f);
	Fog->SetFogInscatteringColor(FLinearColor(0.02f, 0.022f, 0.025f));
	Fog->SetStartDistance(600.f);
	Exposure = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Exposure"));
	Exposure->SetupAttachment(Root);
	Exposure->bUnbound = true;
	FPostProcessSettings& S = Exposure->Settings;
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	S.AutoExposureApplyPhysicalCameraExposure = false;
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = -4.f;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0.55f;
	S.bOverride_BloomIntensity = true;
	S.BloomIntensity = 0.8f;
}

void AKfSubway::OnConstruction(const FTransform& Xf)
{
	Super::OnConstruction(Xf);
	Build();
}

void AKfSubway::BeginPlay()
{
	Build();   // a cooked level does not rerun construction scripts
	float Ev = -4.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("KfEV="), Ev)) Exposure->Settings.AutoExposureBias = Ev;
	Super::BeginPlay();
}

void AKfSubway::GetFlickers(TArray<TPair<UPointLightComponent*, float>>& Out) const
{
	const TArray<FLight> LT = LightTable();
	for (int32 i = 0; i < LT.Num() && i < Lights.Num(); ++i)
		if (LT[i].bFlicker && Lights[i]) Out.Add({ Lights[i].Get(), LT[i].Lumens });
}

void AKfSubway::GetSpawnPoints(TArray<FVector>& Out, TArray<FVector>& OutEntry) const
{
	const FTransform& X = GetActorTransform();
	for (const int32 End : { -1, 1 })
	{
		const double Y = End < 0 ? OpenWestY : OpenEastY;
		for (const double Dy : { -110.0, 110.0 })
		{
			Out.Add(X.TransformPosition(FVector(End * (HalfLen + 550), Y + Dy, 130)));
			OutEntry.Add(X.TransformPosition(FVector(End * (HalfLen - 260), Y, 130)));
		}
	}
}

FTransform AKfSubway::StartTransform() const
{
	// bay A, west end, on the flat strip between the track and the arches, facing down the tunnel
	return FTransform(FRotator::ZeroRotator, FVector(-3800, -260, 120)) * GetActorTransform();
}

void AKfSubway::Build()
{
	for (UInstancedStaticMeshComponent* C : Parts) if (C) C->ClearInstances();
	Hull->ClearInstances();
	Backing->ClearInstances();
	PieceCount = 0;
	if (!IsAvailable())
	{
		UE_LOG(LogKfSubway, Warning, TEXT("Modular Subway Tunnels pack not found (%s): the subway is empty"), GPackRoot);
		return;
	}
	for (int32 p = 0; p < PartCount; ++p)
	{
		const FString Path = FString(GPackRoot) + GParts[p].Mesh + TEXT(".") + FPaths::GetCleanFilename(GParts[p].Mesh);
		UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!M) UE_LOG(LogKfSubway, Warning, TEXT("missing %s"), *Path);
		Parts[p]->SetStaticMesh(M);
	}
	if (!BackingMat) BackingMat = AKfGameMode::MakeMaterial(this, KfMat::Wall);
	Backing->SetMaterial(0, BackingMat);

	auto Add = [this](int32 Part, const FVector& P, const FRotator& R = FRotator::ZeroRotator, const FVector& S = FVector::OneVector)
	{
		Parts[Part]->AddInstance(FTransform(R, P, S) * BoxToActor());
		++PieceCount;
	};
	// boxes in actor space (the cube is 100 cm): Min..Max corners
	auto Block = [this](UInstancedStaticMeshComponent* C, const FVector& Min, const FVector& Max)
	{
		C->AddInstance(FTransform(FRotator::ZeroRotator, (Min + Max) * 0.5, (Max - Min) / 100.0));
		++PieceCount;
	};

	// ---- the tunnel: the play area's sections plus one dark section beyond each gate wall
	for (int32 k = -1; k <= Segments; ++k)
	{
		const double Y0 = SectionY(k);
		Add(Box, FVector(0, Y0, 0));
		Add(Bed, FVector(BayA, Y0 - SegLen, 36), FRotator(0, 180, 0));   // mirrored: the raised walkway by the arches
		Add(Bed, FVector(BayB, Y0, 36));
	}
	const double TunnelStart = SectionY(-1), TunnelEnd = SectionY(Segments + 1);
	for (double Y = TunnelStart - 601; Y + 601 > TunnelEnd; Y -= 601)
		for (const double X : { RailA, RailB }) Add(Rail, FVector(X, Y, 38));
	// pipes along both outer walls, with a clamp at every other joint
	for (double Y = TunnelStart; Y > TunnelEnd; Y -= 200)
	{
		const bool bClamp = FMath::RoundToInt((TunnelStart - Y) / 200.0) % 2 == 0;
		for (const double X : { 14.0, BoxW - 14.0 })
			for (const double Z : { 470.0, 500.0 })
			{
				Add(Pipe, FVector(X, Y, Z), FRotator(0, -90, 0));
				if (bClamp) Add(Clamp, FVector(X, Y, Z), FRotator(0, -90, 0));
			}
	}
	// a light strip and a floodlamp on both outer walls of every lit section
	for (int32 k = 0; k < Segments; ++k)
	{
		const double Yc = SectionY(k) - SegLen / 2;
		Add(Strip, FVector(-1, Yc, LampZ));
		Add(Strip, FVector(BoxW + 1, Yc, LampZ), FRotator(0, 180, 0));
		Add(Lamp, FVector(9, Yc, LampZ), FRotator(0, 90, -90), FVector(0.79, 0.92, 0.81));
		Add(Lamp, FVector(BoxW - 9, Yc, LampZ), FRotator(0, -90, -90), FVector(0.79, 0.92, 0.81));
	}
	// the gate walls: a doorway in front of each bay; west: bay A open, bay B shut; east: the reverse
	for (const int32 End : { -1, 1 })
	{
		const double Y = End < 0 ? SectionY(0) : SectionY(Segments);
		const double Yaw = End < 0 ? 0.0 : 180.0;
		for (const double X : { BayA, BayB })
		{
			Add(Doorway, FVector(X, Y, 0), FRotator(0, Yaw, 0));
			const bool bOpen = (End < 0) == (X == BayA);
			if (!bOpen) Add(Gate, FVector(X, Y, 0) + FRotator(0, Yaw, 0).RotateVector(FVector(245, 24, 65)), FRotator(0, Yaw, 0));
		}
	}
	// wreckage on the tracks (cover) and cabinets against the walls
	Add(Train, FVector(RailA, -(2700 + HalfLen), 51));
	Add(Railcar, FVector(RailB, -(600 + HalfLen), 51));
	for (const double Ax : { -2200.0, 1800.0 }) Add(Panel, FVector(9, -(Ax + HalfLen), Drop));
	for (const double Ax : { -700.0, 3300.0 }) Add(Panel, FVector(BoxW - 9, -(Ax + HalfLen), Drop), FRotator(0, 180, 0));

	// ---- concrete behind the gate walls (it shows through the round doorways' corners), and dead ends
	const double T = 30;
	for (const int32 End : { -1, 1 })
	{
		const double X0 = End * (HalfLen + 28), X1 = End * (HalfLen + 28 + T);
		const double Xa = FMath::Min(X0, X1), Xb = FMath::Max(X0, X1);
		const double Oy = End < 0 ? OpenWestY : OpenEastY;     // the open doorway's centre
		Block(Backing, FVector(Xa, -HalfWidth - 20, -Drop), FVector(Xb, FMath::Min(Oy - DoorHalf, Oy + DoorHalf) - 0.0, Height + 20));
		Block(Backing, FVector(Xa, Oy + DoorHalf, -Drop), FVector(Xb, HalfWidth + 20, Height + 20));
		Block(Backing, FVector(Xa, Oy - DoorHalf, DoorTop), FVector(Xb, Oy + DoorHalf, Height + 20));
		const double D0 = End * (HalfLen + SegLen), D1 = End * (HalfLen + SegLen + T);
		Block(Backing, FVector(FMath::Min(D0, D1), -HalfWidth - 20, -Drop), FVector(FMath::Max(D0, D1), HalfWidth + 20, Height + 20));
	}

	// ---- invisible collision: the walking floor, the walls, the ceiling and the arch piers
	const double L = HalfLen + SegLen + 60;
	Block(Hull, FVector(-L, -HalfWidth - 40, -60), FVector(L, HalfWidth + 40, 0));
	Block(Hull, FVector(-L, -HalfWidth - 40, 0), FVector(L, -HalfWidth, Height + 40));
	Block(Hull, FVector(-L, HalfWidth, 0), FVector(L, HalfWidth + 40, Height + 40));
	Block(Hull, FVector(-L, -HalfWidth - 40, Height), FVector(L, HalfWidth + 40, Height + 40));
	for (int32 k = -1; k <= Segments + 1; ++k)
	{
		const double Xb = -HalfLen + k * SegLen;
		Block(Hull, FVector(Xb - 59, -41.5, 0), FVector(Xb + 39, 41.5, Height));
	}
}
