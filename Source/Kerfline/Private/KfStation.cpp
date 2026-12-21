// Kerfline - the relay station hall.
#include "KfStation.h"
#include "KfGameMode.h"
#include "KfMeshes.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// the block materials, in the order of AKfStation::Blocks
	const int32 GBlockMats[] = { KfMat::Floor, KfMat::Wall, KfMat::Trim, KfMat::GunDark };
	constexpr int32 GNumBlockMats = UE_ARRAY_COUNT(GBlockMats);

	struct FLight { FVector Pos; FLinearColor Color; float Lumens; float Radius; bool bShadows; bool bFlicker; };
	TArray<FLight> LightTable()
	{
		const double HX = AKfStation::HX, HZ = AKfStation::HZ;
		TArray<FLight> L;
		// two rows of ceiling lamps down the hall; only a few cast shadows (each shadowed light costs)
		for (int32 Ix = -2; Ix <= 2; ++Ix)
			for (int32 S : { 1, -1 })
				L.Add({ FVector(Ix * 1250.0, S * 950.0, HZ - 110), FLinearColor(0.75f, 0.85f, 1.f), 26000.f, 2900.f, S > 0 && (Ix == -1 || Ix == 1), Ix == 2 && S > 0 });
		L.Add({ FVector(0, 0, HZ - 110), FLinearColor(0.75f, 0.85f, 1.f), 18000.f, 2400.f, true, false });
		for (int32 S : { 1, -1 }) L.Add({ FVector(S * (HX - 60), 0, 320), FLinearColor(1.f, 0.12f, 0.08f), 9000.f, 1800.f, false, true });
		L.Add({ FVector(0, AKfStation::DeckY + 200, AKfStation::DeckZ + 260), FLinearColor(1.f, 0.6f, 0.25f), 9000.f, 1600.f, false, false }); // over the catwalk
		return L;
	}
}

AKfStation::AKfStation()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (int32 m = 0; m < GNumBlockMats; ++m)
	{
		UInstancedStaticMeshComponent* C = CreateDefaultSubobject<UInstancedStaticMeshComponent>(*FString::Printf(TEXT("Blocks_%s"), KfMat::Get(GBlockMats[m]).Name));
		C->SetupAttachment(Root);
		if (Cube.Succeeded()) C->SetStaticMesh(Cube.Object);
		C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		C->SetMobility(EComponentMobility::Movable);
		Blocks.Add(C);
	}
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
	Fog->SetFogDensity(0.02f);
	Fog->SetFogInscatteringColor(FLinearColor(0.025f, 0.03f, 0.04f));
	Fog->SetStartDistance(400.f);
	// fixed exposure: auto exposure would lift the dim station to mid-grey and kill the mood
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

void AKfStation::OnConstruction(const FTransform& Xf)
{
	Super::OnConstruction(Xf);
	Build();
}

void AKfStation::BeginPlay()
{
	// a cooked level does not rerun construction scripts, and the materials are not saved with the map
	Build();
	float Ev = -4.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("KfEV="), Ev)) Exposure->Settings.AutoExposureBias = Ev;
	Super::BeginPlay();
}

void AKfStation::GetFlickers(TArray<TPair<UPointLightComponent*, float>>& Out) const
{
	const TArray<FLight> LT = LightTable();
	for (int32 i = 0; i < LT.Num() && i < Lights.Num(); ++i)
		if (LT[i].bFlicker && Lights[i]) Out.Add({ Lights[i].Get(), LT[i].Lumens });
}

void AKfStation::Build()
{
	if (Mids.Num() != GNumBlockMats)
	{
		Mids.Reset();
		for (int32 m = 0; m < GNumBlockMats; ++m) Mids.Add(AKfGameMode::MakeMaterial(this, GBlockMats[m]));
	}
	for (int32 m = 0; m < GNumBlockMats && m < Blocks.Num(); ++m)
	{
		Blocks[m]->ClearInstances();
		Blocks[m]->SetMaterial(0, Mids[m]);
	}
	BlockCount = 0;
	auto Block = [this](const FVector& Center, const FVector& Half, int32 Mat, const FRotator& Rot = FRotator::ZeroRotator)
	{
		for (int32 m = 0; m < GNumBlockMats; ++m)
			if (GBlockMats[m] == Mat && Blocks.IsValidIndex(m))
			{
				Blocks[m]->AddInstance(FTransform(Rot, Center, Half / 50.0)); // the cube is 100 cm
				++BlockCount;
			}
	};
	Block(FVector(0, 0, -10), FVector(HX, HY, 10), KfMat::Floor);
	Block(FVector(0, 0, HZ + 10), FVector(HX, HY, 10), KfMat::Wall);
	for (int32 S : { 1, -1 })
	{
		Block(FVector(S * (HX + 10), 0, HZ / 2), FVector(10, HY, HZ / 2 + 10), KfMat::Wall);
		Block(FVector(0, S * (HY + 10), HZ / 2), FVector(HX, 10, HZ / 2 + 10), KfMat::Wall);
		Block(FVector(0, S * 260, 0.6), FVector(HX - 100, 6, 0.6), KfMat::Trim);           // walkway stripes
		Block(FVector(S * (HX - 4), 0, 80), FVector(8, 95, 75), KfMat::Trim);              // vent frames
		Block(FVector(S * (HX - 2), 0, 80), FVector(6, 80, 62), KfMat::GunDark);
		Block(FVector(S * (HX - 4), S * 1100, 80), FVector(8, 95, 75), KfMat::Trim);
		Block(FVector(S * (HX - 2), S * 1100, 80), FVector(6, 80, 62), KfMat::GunDark);
		Block(FVector(0, S * (HY - 4), 120), FVector(HX - 60, 6, 8), KfMat::Trim);         // wall trim
		Block(FVector(0, S * (HY - 4), HZ - 140), FVector(HX - 60, 6, 8), KfMat::Trim);
	}
	Block(FVector(0, -1200, 0.6), FVector(HX - 100, 6, 0.6), KfMat::Trim);
	// pillars: an inner pair of rows along the walkway and an outer row on the open side
	for (int32 Ix = -3; Ix <= 3; ++Ix)
		for (const double Y : { 470.0, -470.0, -1350.0 })
		{
			const FVector Base(Ix * 900.0, Y, 0);
			Block(Base + FVector(0, 0, HZ / 2), FVector(45, 45, HZ / 2), KfMat::Wall);
			Block(Base + FVector(0, 0, 14), FVector(52, 52, 14), KfMat::Trim);
		}
	for (int32 Ix = -5; Ix <= 5; ++Ix) Block(FVector(Ix * 600.0, 0, HZ - 35), FVector(28, HY, 35), KfMat::Wall); // ceiling beams
	Block(FVector(0, 470, HZ - 90), FVector(HX, 22, 18), KfMat::GunDark);   // cable runs along the pillar rows
	Block(FVector(0, -470, HZ - 90), FVector(HX, 22, 18), KfMat::GunDark);
	// raised loading docks in two corners
	for (int32 S : { 1, -1 })
	{
		Block(FVector(S * -2550.0, -1650, 35), FVector(420, 300, 35), KfMat::Wall);
		Block(FVector(S * -2550.0, -1345, 72), FVector(420, 6, 2), KfMat::Trim);
	}
	// catwalk along the +Y wall, on posts, with a ramp up at each end
	const double Len = 1500, DeckHalfY = (HY - DeckY) / 2, Cy = DeckY + DeckHalfY;
	Block(FVector(0, Cy, DeckZ - 15), FVector(Len, DeckHalfY, 15), KfMat::Floor);
	Block(FVector(0, DeckY + 3, DeckZ + 2), FVector(Len, 4, 2), KfMat::Trim);           // edge stripe
	Block(FVector(0, DeckY + 3, DeckZ + 100), FVector(Len, 3, 3), KfMat::Trim);          // hand rail
	for (int32 Ix = -6; Ix <= 6; ++Ix)
	{
		Block(FVector(Ix * 250.0, DeckY + 25, (DeckZ - 30) / 2), FVector(16, 16, (DeckZ - 30) / 2), KfMat::GunDark); // posts
		Block(FVector(Ix * 250.0, DeckY + 3, DeckZ + 50), FVector(3, 3, 50), KfMat::Trim);                       // rail stanchions
	}
	const double Run = 720, Ang = FMath::Atan2(DeckZ, Run), Slab = 15;
	const double Half = 0.5 * FMath::Sqrt(Run * Run + DeckZ * DeckZ) + 10;
	for (int32 S : { 1, -1 })
	{
		// the top face runs from the deck's end (x = S*Len, DeckZ) down to the floor (x = S*(Len+Run), 0)
		const FVector TopMid(S * (Len + Run / 2), Cy, DeckZ / 2);
		const FVector Nrm(S * FMath::Sin(Ang), 0, FMath::Cos(Ang));
		Block(TopMid - Nrm * Slab, FVector(Half, DeckHalfY, Slab), KfMat::Floor, FRotator(-S * FMath::RadiansToDegrees(Ang), 0, 0));
	}
}
