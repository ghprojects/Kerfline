// Kerf Slicer - beam effect.
#include "KfFx.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

AKfBeamFx::AKfBeamFx()
{
	PrimaryActorTick.bCanEverTick = true;
	Fan = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Fan"));
	Fan->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Fan->SetCastShadow(false);
	RootComponent = Fan;
	Flash = CreateDefaultSubobject<UPointLightComponent>(TEXT("Flash"));
	Flash->SetupAttachment(Fan);
	Flash->SetIntensityUnits(ELightUnits::Lumens);
	Flash->SetIntensity(9000.f);
	Flash->SetAttenuationRadius(600.f);
	Flash->SetLightColor(FLinearColor(0.2f, 1.f, 0.85f));
	Flash->SetCastShadows(false);
}

AKfBeamFx* AKfBeamFx::SpawnQuad(UWorld* World, const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3, const FKfBeamStyle& Style)
{
	if (!World || Style.Lifetime <= 0) return nullptr;
	const FVector Near = (P0 + P1) * 0.5, Far = (P2 + P3) * 0.5;
	const FVector X = (Far - Near).GetSafeNormal(), Y = (P1 - P0).GetSafeNormal();
	if (X.IsNearlyZero() || Y.IsNearlyZero()) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Xf(FRotationMatrix::MakeFromXY(X, Y).Rotator(), Near);
	AKfBeamFx* Fx = World->SpawnActor<AKfBeamFx>(AKfBeamFx::StaticClass(), Xf, P);
	if (!Fx) return nullptr;
	// local frame: X along the beam, Y across the fan, so the fade can narrow it by scaling Y
	const TArray<FVector> V = { Xf.InverseTransformPosition(P0), Xf.InverseTransformPosition(P1), Xf.InverseTransformPosition(P2), Xf.InverseTransformPosition(P3) };
	const TArray<int32> T = { 0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2 }; // both sides
	const FVector Nl = FVector::CrossProduct(V[1] - V[0], V[3] - V[0]).GetSafeNormal();
	const TArray<FVector> N = { Nl, Nl, Nl, Nl };
	const TArray<FVector2D> UV = { FVector2D(0, 0), FVector2D(0, 1), FVector2D(1, 1), FVector2D(1, 0) };
	Fx->Fan->CreateMeshSection_LinearColor(0, V, T, N, UV, TArray<FLinearColor>(), TArray<FProcMeshTangent>(), false);
	UMaterialInterface* Mat = Style.Material;
	if (!Mat)
	{
		// default: the engine's emissive mesh material in the beam colour
		static TWeakObjectPtr<UMaterialInterface> Base;
		if (!Base.IsValid()) Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/EmissiveMeshMaterial.EmissiveMeshMaterial"));
		if (Base.IsValid())
		{
			UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base.Get(), Fx);
			Mid->SetVectorParameterValue(TEXT("Color"), Style.Color * Style.Intensity);
			Mat = Mid;
		}
	}
	Fx->Fan->SetMaterial(0, Mat);
	Fx->Life = Fx->Total = Style.Lifetime;
	Fx->Lumens = Style.FlashLumens;
	Fx->Flash->SetLightColor(Style.Color);
	Fx->Flash->SetAttenuationRadius(Style.FlashRadius);
	Fx->Flash->SetIntensity(Style.FlashLumens);
	Fx->Flash->SetVisibility(Style.FlashLumens > 0);
	Fx->Flash->SetWorldLocation(Far);
	return Fx;
}

void AKfBeamFx::Tick(float Dt)
{
	Super::Tick(Dt);
	Life -= Dt;
	if (Life <= 0) { Destroy(); return; }
	const float A = Life / Total;
	SetActorScale3D(FVector(1.0, FMath::Max(0.05f, A), 1.0));
	Flash->SetIntensity(Lumens * A);
}
