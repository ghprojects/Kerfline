# Third-party content

All source code in this repository (the Kerf Combat, Kerf Slicer and Kerf Comic plugins and the Kerfline demo) is
original and released under the MIT License (see `LICENSE`). One character model is included under CC0
(see *Included: the open character* below).

## Not included: assets the Kerfline demo uses if present

The demo looks for the asset sets below. They are **not** in this repository, because their licenses
(Epic's, and Fab's for the Fab packs) let you use them in Unreal Engine projects but not
redistribute them here.

* **With none of them the demo is complete**: the level is the code-built relay station, and both the
  player and the Hollows are the included open character (below), with its own animations.
* **Wraith is optional**: the player character and his rifle.
* **Manny is optional**: only used if the open character's folder is removed (or with `-KfManny`).
* **Paragon: Minions is optional**: with it the Hollows strike, flinch and fall with the Minion's actions
  (14 strikes instead of 3), and Wraith gets sword strikes.
* **Reptilian monster is optional**: with it the Hollows are the reptile.
* **Modular Subway Tunnels is optional**: without it the level is the code-built relay station.
* **Alien Biomass is optional**: with it, its showcase level (a lab) is the default level.
* **Megastructure Sci-Fi World is optional**: with it (and without Alien Biomass, or with `-KfMegastructure`), its showcase level is the default level.
* **The Kerf Combat, Kerf Slicer and Kerf Comic plugins need none of them.**

| Asset | Used for | How to get it | Where it goes |
|---|---|---|---|
| Paragon: Wraith (Epic Games) | The player character and his rifle (the Kerf Cutter's model) | Free on Fab (fab.com, search "Paragon: Wraith"). Add it to the project from the Epic Games Launcher or Fab in the editor. | `Content/ParagonWraith/` |
| UE5 Mannequins (Manny), from the engine's Third Person template | A fallback body and actions for the Hollows, used only without the open character (or with `-KfManny`) | Copy the engine's `Templates/TemplateResources/High/Characters/Content/Mannequins` folder (for example `C:\Program Files\Epic Games\UE_5.8\Templates\...`), or create any Third Person template project in UE 5.8 and copy (or migrate) its `Content/Characters/Mannequins` folder | `Content/Characters/Mannequins/` |
| Paragon: Minions (Epic Games) | The melee Minion's attack, hit-reaction and death clips, retargeted onto the Hollows, and the sword strikes on Wraith's upper body | Free on Fab (fab.com, search "Paragon: Minions"). Add it to the project from Fab. | `Content/ParagonMinions/` |
| Reptilian monster (Fab) | The Hollows' body, materials, idle/walk/run animations | Fab (fab.com, search "Reptilian monster"). Add it to the project from Fab. | `Content/Reptilian_monster/` |
| Modular Subway Tunnels (Fab) | The subway level: tunnel sections, track, lamps, gates, train cars, and the cuttable crates, lockers, benches and tank wagon | Fab (fab.com, search "Modular Subway Tunnels"). Add it to the project from Fab. | `Content/ModularSubwayTunnels/` |
| Alien Biomass (Fab) | The default level: the pack's showcase map (a lab), played as it was built, its doors made to open | Fab (fab.com, search "Alien Biomass"). Add it to the project from Fab. | `Content/Alien_Biomass/` |
| Megastructure Sci-Fi World (Fab) | The level without Alien Biomass (or with `-KfMegastructure`): the pack's showcase map, played as it was built | Fab (fab.com, search "Megastructure Sci-Fi World"). Add it to the project from Fab. | `Content/Megastructure_Scifi_World/` |

Optional effect packs: the demo uses them if they are in the project, and leaves the effects out if not. Like the assets above, they come from Fab under its license and are not in this repository.

| Asset | Used for | Where it goes |
|---|---|---|
| ArrowTrail (Niagara arrow-trail pack) | The kinetic grab's pull stream and held-object trail (`NS_ArrowTrail_Magic_2`, the purple wavy one) | `Content/ArrowTrail/` |
| NW_MuzzleFX | The assault rifle's muzzle flash (`FXS_NS_MuzzleFlash_02`), spent cases (`FXS_NS_NS3A1_ShellDrop_FXpack`) and shot sound (`SC_Shot_001`) | `Content/NW_MuzzleFX/` |
| Vefects Free Blood VFX | Blood splats on the ground where anyone is hit or cut (the one-shot systems in `VFX_Free_Blood/VFX/Particles/Once`) | `Content/Vefects/` |

The Kerf Slicer plugin itself contains no effect assets; its effect slots are empty until you fill them.
Kerf Combat contains no assets either: the weapon wheel's icons are drawn and its sounds are synthesized
in code. Kerf Comic is code and shaders only.

## Included: the open character

`Content/Kerfline/Characters/OpenMan/` (the skeletal mesh `SK_OpenMan`, its skeleton and physics asset,
the `A_OpenMan_*` clips, the textures and the materials) is built from:

* **"Man Base Mesh" (rigged), by Grab3D**: https://grab3d.com/models/characters/man-base-character/
  (file `man-base-character-rigged.fbx`).
* **License: CC0 1.0 Universal** (public domain dedication): Grab3D waived all copyright and related
  rights. https://creativecommons.org/publicdomain/zero/1.0/
* **AI disclosure (from Grab3D):** the base mesh and textures were made with an AI image-to-3D tool
  (Meshy), then cleaned up, scaled, textured and checked in Blender. If your platform asks about
  AI-generated content (Steam does, for example), this character counts as AI-assisted.
* **What this project changed:** the bones renamed to the Unreal mannequin's names, the mesh decimated
  from 262,348 to 24,000 triangles, converted to centimetres, a PBR material, a grey-green copy of the
  colour texture for the Hollows, and every clip except the model's own walk and run authored here (idle,
  strikes, flinches, sidesteps, run backwards, gun-holding versions). The build scripts are in
  `Tools/OpenMan/`. The changes are released under CC0 as well.

The license text and disclosure are kept next to the assets in
`Content/Kerfline/Characters/OpenMan/LICENSE.txt`.

## Included: content derived from engine assets

* `Content/Kerfline/M_KfLit.uasset` is a copy of the engine's
  `/Engine/BasicShapes/BasicShapeMaterial` with "Used with Skeletal Mesh" turned on. Like the engine
  materials the code loads at runtime (`BasicShapeMaterial`, `EmissiveMeshMaterial`, the engine
  cube), it is covered by the Unreal Engine EULA, not by the MIT License.
* `Content/Maps/RelayStation.umap` contains only the demo's own `KfStation` actor and
  standard engine actors. `Subway.umap` likewise holds only a `KfSubway` actor and a player start: the
  tunnel pieces it shows are loaded from the subway pack at runtime and are not stored in the map.

## Names

"Kerf Cutter", "Kerfline", "Hollows", "Kerf Slicer", "Kerf Combat" and "Kerf Comic" are this project's own names. The project is not
affiliated with or endorsed by Epic Games or Grab3D. Unreal and Unreal Engine are trademarks of Epic Games, Inc.
