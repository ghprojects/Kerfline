// Kerf Slicer - sliceable component.
#include "KfSliceableComponent.h"
#include "KfDebris.h"
#include "KfSliceLibrary.h"
#include "Components/StaticMeshComponent.h"

void UKfSliceableComponent::BeginPlay()
{
	Super::BeginPlay();
	Convert();
}

void UKfSliceableComponent::Convert()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	TArray<UStaticMeshComponent*> Meshes;
	Owner->GetComponents<UStaticMeshComponent>(Meshes);
	for (UStaticMeshComponent* C : Meshes)
	{
		if (!C->IsVisible() || !C->GetStaticMesh()) continue;
		if (!OnlyComponentsTagged.IsNone() && !C->ComponentHasTag(OnlyComponentsTagged)) continue;
		if (AKfDebris* D = UKfSliceLibrary::MakeSliceable(C, InteriorMaterial, bSimulatePhysics, true)) Pieces.Add(D);
		if (!IsValid(Owner)) break; // a static mesh actor is replaced entirely
	}
}
