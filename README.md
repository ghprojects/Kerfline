# Kerfline: real-time mesh slicing in Unreal Engine 5

**Want these in your own Unreal project?** Three plugins, each MIT licensed and needing no assets:

* **Kerf Combat** ([`Plugins/KerfCombat`](Plugins/KerfCombat/README.md)), for any game:
  * a **weapon manager** with standard shooter controls on Enhanced Input;
  * a **weapon wheel** (hold Tab, point the mouse, let go) that draws its own icons and makes its own sounds;
  * a **weapon base** with a magazine and timed reload;
  * a **Kf Health** component: damage, healing, regeneration, death, revival and limbs that can be lost one by one.
* **Kerf Slicer** ([`Plugins/KerfSlicer`](Plugins/KerfSlicer/README.md)), real-time mesh slicing, built on Kerf Combat:
  * a **Kf Sliceable** component that makes any static mesh cuttable;
  * a **Kf Cutter** fan-beam gun, a **Kf Rifle** and a **Kf Grab** kinetic grab, each with every setting in the Details panel or in shareable data assets;
  * a **Kf Rewind** component: hold a key and what you cut flies back together, glowing, cut by cut, until it is whole (a cut character stands up whole again, if it supports it);
  * Blueprint nodes, project settings and a `Kerf.SelfTest` console check.
* **Kerf Comic** ([`Plugins/KerfComic`](Plugins/KerfComic/README.md)), a comic-book look for any game: black ink outlines and cel shading as a post-process, with no material changes. One console variable turns it on.

Copy the folder (for Kerf Slicer, both folders) into your project's `Plugins/`.

This repository holds the three plugins and a demo game built on them:

| | Where | What |
|---|---|---|
| **Kerf Combat** (UE 5.8 plugin) | `Plugins/KerfCombat/` | Weapon manager, weapon wheel, weapon base, health component. 4 automation tests. |
| **Kerf Slicer** (UE 5.8 plugin) | `Plugins/KerfSlicer/` | Slicer, slice subsystem, cutter, rifle, grab, sliceable static meshes, GPU skinning for cut characters. 3 automation tests and `Kerf.SelfTest`. |
| **Kerf Comic** (UE 5.8 plugin) | `Plugins/KerfComic/` | Ink outlines and cel shading post-process (a scene view extension with two shaders), console variables and Blueprint nodes. |
| **Kerfline** (Unreal Engine 5.8) | this folder | Demo game built on the three plugins. Third-person game. You play Wraith (Paragon: Wraith asset pack; without it, the open character): his rifle is the Kerf Cutter, a fan-beam line cutter that also fires as an assault rifle, and he can switch to a sword, grab things kinetically and pin bodies to walls with lightning. You cut apart Hollows (a reptilian creature from Fab, or the included open character, a CC0 human, if that pack is missing) in an abandoned subway tunnel built from a Fab modular-tunnel pack (or a code-built relay station without it). 15 automation tests and an in-game smoke test. |

Kerfline is an original game. The weapon, enemies, characters and level are all designed for it. The tool is a two-prong "Kerf Cutter" whose flat fan of light can be rotated to cut horizontally, vertically or at any 15° step. It is not a copy of any existing game's weapon.

---

## Kerfline (Unreal)

### Requirements
* Unreal Engine 5.8 (the project uses `EngineAssociation "5.8"`).
* Visual Studio 2022/2026 with the C++ game development workload.
* The level, props, materials (dynamic instances of engine materials) and HUD are built in C++ at runtime.
* One character ships with the repository: **the open character**, a rigged human (CC0, see *The open character* below). A fresh clone is a complete game: you and the Hollows are the open character, with its own animations.
* The other characters, the tunnel, the premade levels and the effects come from Epic and Fab asset packs, which are **not in this repository** (their licenses don't allow redistributing them). See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for where to get them and where they go.
  * **With none of them** the level is the code-built relay station; everything else works: cutting, the rewind, grabbing, pinning, the weapon wheel, waves of Hollows, ragdolls, the comic look.
  * Paragon: Wraith, Paragon: Minions, Reptilian monster, Modular Subway Tunnels, the premade levels and the effect packs are optional; each one adds what the notices list.

### Build and run
From the repository's folder (the one holding `Kerfline.uproject`):
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" KerflineEditor Win64 Development "-Project=$PWD\Kerfline.uproject" -WaitMutex
```
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\Kerfline.uproject" -game -windowed -ResX=1600 -ResY=900
```
**Which level you get:** with the Alien Biomass pack in the project, the game opens its showcase level, a lab (`/Game/Alien_Biomass/Level/L_Showcase_level_`), kept exactly as the pack built it (see *Premade maps* below). Without it, the Megastructure Sci-Fi World's showcase level (`/Game/Megastructure_Scifi_World/Level/L_Showcase_level`; `-KfMegastructure` picks it even with Alien Biomass there). Without either, the subway (`Content/Maps/Subway`), and without the subway pack, the code-built relay station. To play the subway anyway, add `-KfSubway`.

You can also open `Kerfline.uproject` in the editor: it opens the Alien Biomass map when the pack is there. Press Play to play the map that is open; `Content/Maps/Subway` shows the tunnel (one `KfSubway` actor), and `Content/Maps/RelayStation` holds the older hall. Props and Hollows are spawned when play starts.

**Premade maps.** Any map outside `Content/Maps` is played as it was built: open it on the command line (`UnrealEditor.exe Kerfline.uproject /Game/Some/Map -game`) or press Play on it in the editor. Nothing of the map is moved, hidden or walled off. The game:
* gives every level mesh that already blocks the player collision that is exactly its visible triangles, so every floor, ramp, ledge, arch and doorway you can see can be walked, and no rough collision box closes an opening;
* builds a navmesh while you play, for 60 m around you wherever you go, which the Hollows follow: round walls, up ramps, along bridges, onto other floors (a Hollow caught on a lip hops);
* spawns each Hollow somewhere on that navmesh, 30-90 m away from you and at least 30 m from where you started (closer only if the level has no such spot), on the level's own floors within a storey or two of you (not down among the rocks and growths round it), out of sight when it can, often two at a time. A Hollow that stops for 6 s with no path to you (or stands 15 s anyway) while you are on the ground and more than 6 m off is taken away and sent again, so stragglers never hold up the next wave. Waves are bigger than on the built levels (9 Hollows in the first, 3 more each wave after, up to 18 at once) and the next wave starts while the last three of the current one are still about;
* opens the map's doors: door pieces (`BP_door` actors, which have no logic of their own) slide up out of the way while you or a Hollow is near and close after, and the navmesh runs through the doorways;
* starts you at the map's player start; else at the start set for the map (`[Kerfline.PremadeStarts]` in `Config/DefaultGame.ini`: the Alien Biomass lab has one, by the stairs in the room its showcase camera looks at), on the open floor nearest it; else on open floor (on its "floor" meshes) near where the map was framed from. A few cuttable props stand around you. In game, the console command `KfSaveStart` makes where you stand the start for that map (saved in `Saved/Config`), and `KfClearStart` goes back to the default;
* lets you and the Hollows walk through pieces the map lists in `[Kerfline.PremadePassThrough]` (`Config/DefaultGame.ini`, actor names per map): they are still seen and shot at, and the navmesh runs through them. The Alien Biomass lab lists the tentacle lying across the walkway by the containers, which sent the Hollows on a 100 m detour round it;
* builds the navmesh only round the map's floor and stair pieces (a cave of rocks around a lab reaches hundreds of metres up and down), so it is ready about a second after you start;
* catches you only if you fall off the whole structure, putting you back on the last solid ground you stood on;
* turns off your shoulder lamp, since such maps are lit.

On the megastructure: the main floor is about 300 × 200 m, with a lower deck 13 m down that you can drop to but not walk back up from, and giant arches and towers around it out to a kilometre. It renders at about 60 fps where the subway runs above 120 (same machine).

Command-line switches (the game falls back to each of these on its own when the pack is missing):
* `-KfSubway`: play the subway (or the relay station without its pack) instead of the premade level.
* `-KfMegastructure`: play the megastructure instead of the Alien Biomass lab.
* `-KfStation`: play the relay station even when the subway pack is present.
* `-KfNoComic`: start without the comic look (F2 still turns it on).
* `-KfOpenBody`: you and the Hollows are the open character even when Wraith or the reptile is present.
* `-KfManny`: the Hollows are Manny even when the reptile or the open character is present.
* `-KfNoMinions`: the Hollows use Manny's actions instead of the Paragon Minion's.
* `-KfNoBlood`: no blood. `-KfNoRagdoll`: the dead drop as rigid pieces instead of ragdolls.
* `-KfCpuBody`: skin wounded Hollows on the CPU (the older path; see the notes below).

### Controls
Standard shooter layout. The weapon keys come from the plugin's **Kf Weapon Manager**; movement belongs to the demo's player.

| Input | Action |
|---|---|
| WASD, mouse | Move, look |
| Shift (hold) | Sprint (forward, not while aiming) |
| Space | Jump. **Hold it in the air for the jetpack**: pressed while airborne it thrusts at once, held on after a jump it takes over. A tank lasts 4 s of flight (climbing at up to 5.5 m/s, steering freely) and refills on the ground in 2.5 s; the JET bar over the health panel shows it while it is not full. Tune it on the player: `JetSeconds`, `JetRefillSeconds`, `JetMaxRise`. |
| 1 | The gun. Press 1 again, or B, to swap it between the **Kerf Cutter** and the **assault rifle** (same gun, two modes) |
| 2 | Sword |
| R | Reload. The cutter holds 10 shots, the rifle 30. Spare rounds are refilled at the start of each wave. |
| Mouse wheel / Q | Next / previous weapon / swap to the last weapon |
| Hold Tab | Weapon wheel: one slice per weapon. The game slows to a quarter speed while it is open. Move the mouse towards a weapon, then release Tab or left-click to take it; right-click closes it without changing. Pointing at the centre keeps the last pick. |
| Left mouse | Fire (cutter) / slash (sword) |
| Right mouse (hold) | Aim the cutter (zoom) / overhead slash (sword) |
| **Cutter:** left mouse while aiming | Hold to spin the cut line clockwise (270°/s), release to fire at the angle it reached. A quick click just fires. The angle is kept for the next shots. |
| **Cutter:** left mouse from the hip | Fire. Only what is under the reticle line is cut, along that line. Each point of the line cuts the first surface it reaches; nothing beside the line or hidden behind the target is touched. The end ticks show how far the cut reaches. |
| **Cutter:** mouse wheel while aiming / middle mouse | Rotate the cut in 15° steps / turn it 90° (horizontal ↔ vertical) |
| **Rifle:** left mouse (hold) | Full auto, 600 rounds a minute, with recoil and spread (aim to tighten it). 9 damage a bullet, triple to the head: about 11 body shots or 4 head shots kill a Hollow. |
| **Rifle:** middle mouse | Full auto ↔ single shots |
| Hold E | Kinetic grab, with any weapon out (a purple, wavy stream pours from the object into Wraith's free hand): pull the loose object under the crosshair (a prop, a cut piece or a corpse, within 25 m) to float in front of you. Left mouse throws it at the crosshair point, arcing onto it; a Hollow it hits is staggered and knocked back. Let go of E to drop it. |
| **Holding a body:** F | Pin: hurl the body at the crosshair. It tells a wall, the ground or the ceiling apart and holds the body there in crackling lightning for 10 s, then lets it drop. |
| V | Quick melee: a sword slash without switching weapons |
| **Sword:** left mouse | Slash. The cut follows the direction you moved the mouse over the last 0.15 s; with no movement, slashes alternate left and right. |
| (Hollows) | Each Hollow has 100 health (a Kerf Combat **Kf Health** component), shown as a bar over it once hurt. Every cut costs 10, plus 60 for the head, 25 per arm, 20 per leg; a thrown object 10-35 by speed. Lost limbs never kill outright: a Hollow without a leg falls and crawls at you on its arms (or wriggles without them) and grabs at your legs. It dies when its health runs out, and its body goes limp. |
| (You) | 100 integrity, also a Kf Health. It comes back at 3 a second after 4 s without being hit. |
| Hold G | **Rewind**: what you cut under the crosshair (within 45 m) flies back together, glowing, the newest cut first, until it is whole again where it stood. A crate cut three times takes three steps; let go of G to stop part-way. A cut Hollow is put back together too: its severed parts fly home and it stands up whole, at full health. |
| F1 | Cut-loop overlay, off by default (the cap outlines of the last cut, drawn where it happened) |
| F2 | Comic look (Kerf Comic: ink outlines, cel shading) on and off. It is on from the start. |
| H / Esc / Enter | Help / quit / restart after death |

Console commands (`~`): `KfSpawnHollow`, `KfNextWave`, `KfSmoke`, `KfHudDemo`, `KfJetDemo` (a jump and 2.5 s of jetpack, with screenshots), `KfKillAll` (every Hollow standing dies), and on a premade map `KfSaveStart` / `KfClearStart`.

The game boots on the engine's empty entry map and opens the real level from there (the premade map, or the subway); commands given with `-ExecCmds` are carried over to it.

**The subway** (the default level): a 99 m stretch of double-track concrete tunnel, two bays side by side under arches on a row of piers, lit by wall lamps (a few of them flicker). Hollows come in waves from both ends: one bay of each end stands open into the dark, the other is sealed by a hermetic gate. A train car and a rail tanker stand on the tracks; wood crates, lockers, benches, barrels, canisters and a rail tank wagon are cuttable. The Hollows are reptilian creatures, 2.3 m tall: they walk and run on the pack's own animations, and their strike borrows Manny's attack, copied bone by bone onto the reptile's skeleton.

**The relay station** (`-KfStation`): Hollows come in waves through the vents at the ends of the hall and from the far corners. The hall is 64 m long, 40 m wide and 9 m high, with three rows of pillars, two loading docks, and a catwalk along one wall that you reach by ramps at both ends. Besides crates, barrels and canisters, it holds large props to cut apart: cargo containers (one stacked on another), storage tanks, concrete barriers and columns, and big crates. Large props are too heavy for the kinetic grab (anything over 1.5 m³), so cut them down first.
* Cutting off an arm leaves a Hollow alive with a shorter, trimmed skeleton. One arm still attacks; with no arms it can only shove.
* A cut through the head costs 60 health: with a cut or two before, it kills.
* The dead fall as ragdolls and stay. The 8 newest are limp; older ones become rigid pieces. Bodies can be shot, cut again, pushed along by walking into them, grabbed, thrown and pinned.
* Wounds bleed onto the floor (with the Vefects blood pack): under a cut, along a blow, in drops behind a stump. Nothing splashes on the bodies.
* Losing a foot or shin makes it crawl (see Hollows above).
* Every piece is real geometry with capped flesh. Pieces can be cut again. Debris is capped at 200 pieces (Project Settings → Plugins → Kerf Slicer); small and old pieces go first.

### Tests
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Kerfline.uproject" -ExecCmds="Automation RunTests Kerfline+KerfSlicer+KerfCombat; Quit" -unattended -nopause -NullRHI -log -testexit="Automation Test Queue Empty"
```
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Kerfline.uproject" -game -NullRHI -unattended -KfAutoQuit -ExecCmds="KfSmoke" -log
```
* **Kerf Slicer tests** (`Plugins/KerfSlicer/Source/KerfSlicer/Private/Tests/`): box and cylinder cuts (two watertight pieces, volume kept), and the engine cube read from its render data at three scales, one of them mirrored.
* **Kerf Combat tests** (`Plugins/KerfCombat/Source/KerfCombat/Private/Tests/`): health basics (damage, healing, death, revival), regeneration, losing parts, and the wheel's built-in sounds.
* **Demo automation tests** (`Source/Kerfline/Private/Tests/KfSlicerTests.cpp`):
  * box halves (volume, caps, interior material)
  * cuts through vertices, misses and touching planes
  * torus horizontal (annulus with a hole) and vertical (two discs)
  * hollow orb (the cavity stays with its shell)
  * ear clipping with holes and collinear combs
  * 25 random cuts in a row with watertightness and volume conservation
  * hull and centre of mass
  * humanoid watertight with valid weights
  * chest cut into 4 pieces, with inverse skinning putting the cap exactly on the plane
  * topple rule
  * second-generation cuts on a trimmed skeleton at a new pose
  * weight merging
* **Reload test** (`-game -NullRHI -KfReloads=3 -KfAutoQuit`): rebuilds the level 4 times in one process, with a full garbage collection between loads. This is the path taken by Enter-to-restart and by a second Play in the editor, and it catches stale object pointers.
* **Smoke test** (`KfSmoke`) drives the real game: the level's floor, walls, piers and arch openings, a Hollow walking in from its spawn point and striking, async cuts, an arm cut with anchor swap, the topple rule, crate cuts, the sword plane, and the Cutter fired through the real view. The Cutter checks are: only the crate under the reticle is cut (not one beside it or behind it); horizontal, vertical and 45° fans cut along the reticle line; the wheel wraps past vertical; and it still works after turning round. It also covers the weapon wheel (driven by real mouse input: slow time, hover and pick sounds, release, click and right-click), health and regeneration, ragdolls, blood, shoving corpses, pinning one to the ground, the rewind (a crate cut twice flies back whole to within 2 cm, at its full volume, with real G key presses, then cuts like new; a Hollow gets its arm back) and the comic look (on at start, F2 off and on). It also checks the open character (it loads, stands 168 cm tall, its feet move at a walk and a run, all its clips are there). It logs `KFSMOKE PASS/FAIL` lines; on a fresh clone every check passes (the ones that need a pack are skipped). The built levels' test needs their layout, so run it with `-KfSubway`; on a premade map (pass the map, e.g. `/Game/Alien_Biomass/Level/L_Showcase_level_`) `KfSmoke` runs that map's own checks: geometry and collision, the navmesh, how much open floor on your level the Hollows can reach, the player walking four routes with real input, a Hollow finding its way to you, the fall rescue and a wave closing in. Add `-KfShots` (without `-NullRHI`) to save screenshots to `Saved/Screenshots/`.

### Code map (pipeline stage → file)
| Stage | Implementation |
|---|---|
| 1. Triangle slicing | `SlicerSlice.cpp` (`Kf::Slice`): classify with an epsilon relative to the mesh size; split edges once per welded edge, so neighbours share the new vertex; interpolate every attribute (UV, normal, tangent, colour, orco, weights). Cut points that land within 1e-6·diagonal are merged, and triangles that collapse are dropped. Clusters whose bounds miss the plane are copied without testing. |
| 2. Fragment separation | Union-find over welded positions, so UV and normal seams don't split pieces. Cavities are merged into their enclosing shell by ray parity. Accessories (armour plates, the eye slit) follow the body part they are weighted to. |
| 3. Endcaps | Cut segments are chained into loops, splitting pinches. Small gaps are repaired (2 % of the diagonal), so a hairline crack still caps. Each loop is classified as outer or hole by nesting depth, triangulated by ear clipping with hole bridging (`Triangulate2D`), wound to face away from the piece, given planar UVs, and assigned the interior material from the table (skin → flesh, crate → raw wood, canister → glowing core). Open geometry stays open. |
| 4. Animated meshes | The cut happens in posed space, using the current CPU-skinned positions. New vertices are inverse-skinned back to bind space with blended weights (`MergeWeights`). The piece holding the hips is the anchor and keeps animating with a trimmed skeleton (`TrimSkeleton`). The rest become rigid debris baked in their pose, with per-vertex velocity from the previous palette. Rules: a bone is "owned" only if it is the dominant influence of some vertex; the anchor must own both feet or the body topples. |
| 5. Physics | Convex hull of each piece (`ConvexHull`), volume and centre of mass (`MassProperties`). The mesh is re-centred on its centre of mass. Velocity transfer is v + ω×r plus a small push along ±n. A short window where fresh siblings ignore each other (the `FreshDebris` channel) and a capped depenetration speed stop overlapping pieces exploding apart. |
| 6. Performance | Slicing runs on worker threads (`UE::Tasks`); the input meshes are immutable shared snapshots. Commits (meshes, bodies) take at most ~4 ms per frame. Weld, cluster and topology data is cached per mesh and rebuilt only for new pieces. Debris is capped. |

**Plugin files** (`Plugins/KerfSlicer/Source/KerfSlicer`):
* `SlicerCore`, `SlicerSlice`: the pipeline above.
* `KfSliceSubsystem`: queue, commits, material table, piece limit, events.
* `KfSlicerSettings`: project settings.
* `KfDebris`: rigid pieces.
* `KfSliceLibrary`, `KfSliceableComponent`: static meshes to pieces, Blueprint nodes.
* `KfRewindComponent`: the rewind power (the records and the flights are in `KfSliceSubsystem`).
* `KfCutterComponent`, `KfRifleComponent`, `KfGrabComponent`, `KfFx`: the tools (weapons on Kerf Combat's weapon base; the grab is its hold ability).
* `KfMeshBuilder`: meshes from code, surface nets.
* `KfAnim`: characters from skeletal meshes.
* `KfBody`: procedural mesh sections, rig, CPU-skinned body.
* `KfGpuSkin`: runtime skeletal meshes for cut bodies.
* `KfSelfTest`.

**Kerf Combat files** (`Plugins/KerfCombat/Source/KerfCombat`):
* `KfWeaponManagerComponent`: input, switching and the weapon wheel.
* `KfWeaponComponent`: the weapon base (magazine, reload, wheel icon).
* `KfHealthComponent`: health and parts.
* `KfHoldAbility`: the interface a grab implements to be driven by the manager.
* `KfUISound`: the wheel's and the rewind's synthesized sounds. `KfView`: the player's view point.

**Kerf Comic files** (`Plugins/KerfComic`): `Source/KerfComic/Private/KfComicViewExtension.cpp` (console variables, shaders, the post-process hook), `KerfComicModule.cpp`, `Shaders/Private/KfComic.usf`.

**Demo files** (`Source/Kerfline`):
* `KfSubway`: the tunnel, built from the subway pack's pieces in the editor and in game.
* `KfStation`: the relay station hall.
* `KfManny`: Wraith, the open character (`KfOpenMan`), Manny and the melee Minion (a source of attack, hit and death clips); `KfMonster` (same file) picks the Hollows' body (reptile, open character or Manny) and its animations.
* `KfGameMode`: materials, waves, smoke and stress tests.
* `KfPlayer`: Wraith (or the open character), with the plugin's cutter and grab, plus the sword.
* `KfHollow`: the enemies, a skinned `IKfSliceable`, with ragdoll corpses.
* `KfPin`: the lightning pin.
* `KfPremade`: playing on a premade map (collision, navmesh, doors, start, spawns, fall rescue, its smoke test).
* `KfBlood`: blood splats on the ground.
* `KfHUD`.
* `KfMeshes`: props and the surface-nets humanoid.

### The open character
The human in `Content/Kerfline/Characters/OpenMan` is Grab3D's "Man Base Mesh" (rigged), released under **CC0 1.0** (public domain), so it can be shared with the code. It plays you when Wraith is missing and the Hollows (with a pallid grey-green skin) when the reptile is missing.

* **AI disclosure:** Grab3D made its mesh and textures with an AI image-to-3D tool (Meshy) and cleaned them up in Blender. If your platform asks about AI-generated content (Steam does), this character counts as AI-assisted. Details in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
* **What is in the project:** 24,000 triangles, 25 bones with the Unreal mannequin's names, 2K textures, a physics asset for the ragdoll (13 bodies), and 18 clips: the model's own walk and run, plus an idle, three strikes (a swing, a backhand, a two-handed smash), four flinches (a blow from the front, back, left or right), sidesteps, a run backwards and gun-holding versions, all authored by `Tools/OpenMan/build_openman.py`.
* **Rebuilding it** (only if you change the scripts; the assets are already in the repository): download `man-base-character-rigged.fbx` from the Grab3D page, then, with the Unreal Editor closed:
```powershell
& "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -b --factory-startup -P Tools\OpenMan\build_openman.py -- <path to man-base-character-rigged.fbx> <output folder>
```
```powershell
$env:KF_OPENMAN_DIR = "<output folder>"; & "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\Kerfline.uproject" -run=pythonscript -script="$PWD\Tools\OpenMan\import_openman_ue.py" -EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities -unattended -nopause -nosplash
```
  The second step replaces the folder's assets (it keeps `LICENSE.txt`).

### Honest notes
* Intact characters are Unreal skeletal meshes posed from C++. After a cut, the surviving piece becomes a new runtime `USkeletalMesh` (`KfGpuSkin::Build`): its trimmed skeleton is the reference skeleton, and the vertex buffers are filled directly with no build step. So wounded Hollows are still skinned on the GPU, and only the pose is sent each frame. `-KfCpuBody` switches back to the older path: CPU skinning into a procedural mesh, re-uploaded every frame (about 1.5 ms per wounded Hollow). The smoke test checks that the GPU pose and the CPU palette agree.
* Cut-surface materials derive from `/Game/Kerfline/M_KfLit`, a copy of the engine's basic shape material with skeletal-mesh usage enabled.
* Debris pieces are rigid. Cut-off limbs don't keep their own ragdoll skeletons.
* Materials are dynamic instances of `/Engine/BasicShapes/BasicShapeMaterial` and `/Engine/EngineMaterials/EmissiveMeshMaterial`. A packaged build would need those engine assets, and the packs loaded by path, added to the cook list (they are referenced by path at runtime, and `DefaultGame.ini` does not list them all yet).
* Sound is sparse: the weapon wheel's synthesized ticks and chime, the rewind's swell and knock, and the rifle's shot from the muzzle-flash pack. The cutter, sword and Hollows are silent.

---

## License
The code is MIT licensed (see [`LICENSE`](LICENSE)). Each plugin carries its own copy. The open character in `Content/Kerfline/Characters/OpenMan` is CC0 (its `LICENSE.txt`). The asset packs the demo can use are not included; see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
