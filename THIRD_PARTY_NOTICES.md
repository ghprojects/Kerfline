# Third-party content

All source code in this repository (the Kerf Combat and Kerf Slicer plugins and the Kerfline demo) is
original and released under the MIT License (see `LICENSE`).

## Not included: assets the Kerfline demo uses if present

The demo looks for the asset sets below. They are **not** in this repository, because their licenses
(Epic's, and Fab's for the Fab packs) let you use them in Unreal Engine projects but not
redistribute them here.

* **With none of them the demo still runs**: the level is the code-built relay station and the player is
  a code-built stand-in figure with the cutter, but no enemies come.
* **Manny is the one to add first**: its animations drive the Hollows, and without the reptile the
  Hollows are Manny. Without it no enemies spawn. Without Wraith, the player is Manny carrying a
  code-built cutter.
* **Wraith is optional**: the player character and his rifle.
* **Paragon: Minions is optional**: without it the Hollows strike, flinch and fall with Manny's actions,
  and Wraith's sword strikes are plainer.
* **Reptilian monster is optional**: without it the Hollows are Manny.
* **Modular Subway Tunnels is optional**: without it the level is the code-built relay station.
* **The Kerf Combat and Kerf Slicer plugins need none of them.**

| Asset | Used for | How to get it | Where it goes |
|---|---|---|---|
| Paragon: Wraith (Epic Games) | The player character and his rifle (the Kerf Cutter's model) | Free on Fab (fab.com, search "Paragon: Wraith"). Add it to the project from the Epic Games Launcher or Fab in the editor. | `Content/ParagonWraith/` |
| UE5 Mannequins (Manny), from the engine's Third Person template | The Hollows' animations (and their body without the reptile) | Copy the engine's `Templates/TemplateResources/High/Characters/Content/Mannequins` folder (for example `C:\Program Files\Epic Games\UE_5.8\Templates\...`), or create any Third Person template project in UE 5.8 and copy (or migrate) its `Content/Characters/Mannequins` folder | `Content/Characters/Mannequins/` |
| Paragon: Minions (Epic Games) | The melee Minion's attack, hit-reaction and death clips, retargeted onto the Hollows, and the sword strikes on Wraith's upper body | Free on Fab (fab.com, search "Paragon: Minions"). Add it to the project from Fab. | `Content/ParagonMinions/` |
| Reptilian monster (Fab) | The Hollows' body, materials, idle/walk/run animations | Fab (fab.com, search "Reptilian monster"). Add it to the project from Fab. | `Content/Reptilian_monster/` |
| Modular Subway Tunnels (Fab) | The subway level: tunnel sections, track, lamps, gates, train cars, and the cuttable crates, lockers, benches and tank wagon | Fab (fab.com, search "Modular Subway Tunnels"). Add it to the project from Fab. | `Content/ModularSubwayTunnels/` |

Optional effect packs: the demo uses them if they are in the project, and leaves the effects out if not. Like the assets above, they come from Fab under its license and are not in this repository.

| Asset | Used for | Where it goes |
|---|---|---|
| ArrowTrail (Niagara arrow-trail pack) | The kinetic grab's pull stream and held-object trail (`NS_ArrowTrail_Magic_2`, the purple wavy one) | `Content/ArrowTrail/` |
| NW_MuzzleFX | The assault rifle's muzzle flash (`FXS_NS_MuzzleFlash_02`), spent cases (`FXS_NS_NS3A1_ShellDrop_FXpack`) and shot sound (`SC_Shot_001`) | `Content/NW_MuzzleFX/` |
| Vefects Free Blood VFX | Blood splats on the ground where anyone is hit or cut (the one-shot systems in `VFX_Free_Blood/VFX/Particles/Once`) | `Content/Vefects/` |

The Kerf Slicer plugin itself contains no effect assets; its effect slots are empty until you fill them.
Kerf Combat contains no assets either: the weapon wheel's icons are drawn and its sounds are synthesized
in code.

## Included: content derived from engine assets

* `Content/Kerfline/M_KfLit.uasset` is a copy of the engine's
  `/Engine/BasicShapes/BasicShapeMaterial` with "Used with Skeletal Mesh" turned on. Like the engine
  materials the code loads at runtime (`BasicShapeMaterial`, `EmissiveMeshMaterial`, the engine
  cube), it is covered by the Unreal Engine EULA, not by the MIT License.
* `Content/Maps/RelayStation.umap` contains only the demo's own `KfStation` actor and
  standard engine actors. `Subway.umap` likewise holds only a `KfSubway` actor and a player start: the
  tunnel pieces it shows are loaded from the subway pack at runtime and are not stored in the map.

## Names

"Kerf Cutter", "Kerfline", "Hollows", "Kerf Slicer" and "Kerf Combat" are this project's own names. The project is not
affiliated with or endorsed by Epic Games. Unreal and Unreal Engine are trademarks of Epic Games, Inc.
