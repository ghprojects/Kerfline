// Kerfline - procedural content: material table, mesh builders, surface nets, the humanoid
// generator (skinned, one connected SDF skin + separate accessory pieces) and props.
// Everything is generated in Unreal space: centimetres, X forward, Y right, Z up.
#pragma once

#include "CoreMinimal.h"
#include "SlicerCore.h"
#include "KfMeshBuilder.h"

namespace KfMat
{
	enum Id : uint16
	{
		Floor = 0, Wall, Trim, Crate, CrateIn, Barrel, BarrelIn, Canister, CanisterIn,
		HollowSkin, HollowFlesh, HollowPlate, PlateIn, HollowEye,
		Suit, SuitIn, SuitDark, Visor,
		Gun, GunDark, Beam, Blade, BladeEdge, Grip,
		MannyA, MannyB,      // the player: Manny's own materials (head/legs, torso)
		HollowA, HollowB,    // Hollows: the same materials, repainted
		Container, ContainerIn, Tank, TankIn, Concrete, ConcreteIn, // large props
		ReptileBody, ReptileHead, ReptileArms, ReptileLegs, ReptileEyes, // Hollows: the Reptilian monster's own materials
		OpenMan, OpenHollow, // the open (CC0) character in Content/Kerfline/Characters/OpenMan: its skin, and the Hollows' pallid copy
		Count
	};

	// Asset: a material instance to derive from instead of the flat colour material; with bTint its
	// "Paint Tint" parameter is set to Color.
	struct FInfo { const TCHAR* Name; FLinearColor Color; bool bGlow; int32 Interior; bool bAccessory; const TCHAR* Asset = nullptr; bool bTint = false; };
	const FInfo& Get(int32 M);
	TArray<int32> InteriorTable();     // material -> cap material, -1 = keep
	TArray<int32> AccessoryList();     // materials of separate geometry that follow its body part
}

namespace KfMesh
{
	enum class EHumanoid : uint8 { Hollow, Engineer };
	struct FHumanoid
	{
		Kf::FSlMesh Mesh;
		Kf::FSkeleton Skeleton;
		TArray<int32> Binds;          // bind slot -> bone (deliberately NOT the identity)
		TArray<Kf::FAff> InverseBinds;
	};
	FHumanoid MakeHumanoid(EHumanoid Kind);

	// rigid props (object space, roughly centred on the origin)
	Kf::FSlMesh MakeCrate(double Size);
	Kf::FSlMesh MakeBarrel(double R, double H);
	Kf::FSlMesh MakeCanister(double R, double H);
	// large props, each one closed solid (so a cut leaves exactly the pieces the plane makes)
	Kf::FSlMesh MakeContainer(const FVector3d& Half);      // cargo container
	Kf::FSlMesh MakeTank(double R, double H);              // upright storage tank
	Kf::FSlMesh MakeSlab(const FVector3d& Half);           // concrete barrier / wall section
	Kf::FSlMesh MakeColumn(double R, double H);            // free-standing concrete column

	// weapons (not sliceable; drawn attached to the hand)
	Kf::FSlMesh MakeKerfCutter();
	Kf::FSlMesh MakeSword();
}
