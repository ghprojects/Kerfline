# Kerf Slicer

Real-time mesh slicing for Unreal Engine 5. Cut static meshes, code-built meshes and skinned characters along any plane. Every cut is capped, so each piece is a closed solid with its own physics.

It also includes ready-made gameplay pieces for your pawn:
* a **fan-beam cutter**: a gun that cuts along the line shown by its reticle;
* an **assault rifle**: hitscan bullets, full auto or single shots, spread, recoil, muzzle flash, tracers. Its bullets deal standard Unreal damage;
* a **kinetic grab**: pull a loose piece to you, then carry, drop or throw it;
* a **rewind**: hold a key and what you cut flies back together, cut by cut, until it is whole.

The weapons are built on the **Kerf Combat** plugin, which comes with it: a weapon manager with standard shooter controls, a radial weapon wheel, ammo and reload, and a health component. See `Plugins/KerfCombat/README.md`.

Every number on these tools can be changed in the editor.

* Slicing runs on worker threads. Finished cuts are added to the world within a per-frame time budget, so cutting doesn't stall the game.
* Materials are carried across the cut, and each material can have its own *interior* material for the cut face (paint outside, raw wood inside).
* Pieces get a convex-hull body with mass from their volume. They inherit the velocity of the thing they were cut from, and a cap on the number of loose pieces keeps the frame rate steady.
* No assets are required. The plugin uses engine materials by default.

Engine: **Unreal Engine 5.8** (C++ project or Blueprint project with a C++ toolchain installed). Platform-independent code; tested on Windows. It needs the **Kerf Combat** plugin, and turns on three engine plugins that ship with Unreal: Procedural Mesh Component, Enhanced Input and Niagara.

---

## Install

1. Copy the `KerfSlicer` and `KerfCombat` folders into your project's `Plugins/` folder (create it if needed).
2. Right-click your `.uproject` → *Generate Visual Studio project files* (or let the editor compile it on open).
3. Open the project. *Edit → Plugins → Gameplay → Kerf Slicer* should be enabled. It is enabled by default for project plugins.
4. Using it from C++? Add `"KerfSlicer"` (and `"KerfCombat"` for the weapon manager, weapon base and health) to `PublicDependencyModuleNames` in your module's `.Build.cs`.

Check that it works: press Play, open the console (`~`) and run `Kerf.SelfTest`. It drops an engine cube in front of you, cuts it, and logs `KERF SELFTEST PASS` in the Output Log.

---

## Quick start (no code)

### 1. Make things cuttable
Add a **Kf Sliceable** component to any actor that has static meshes: a crate Blueprint, a placed Static Mesh Actor, a wall section. When play begins, its meshes become cuttable pieces in the same place.

| Setting | What it does |
|---|---|
| Interior Material | Material shown on cut faces. Empty: the mesh's own material. |
| Simulate Physics | On: it falls and tumbles from the start. Off (default): it stays put until it is cut, then the pieces fall. |
| Only Components Tagged | Convert only static mesh components with this tag. Empty: all of them. |

You can do the same at runtime from Blueprint with **Make Sliceable** (on a Static Mesh Component) or **Spawn Sliceable Mesh** (on a Static Mesh asset).

> **Packaged games:** the static mesh must have **Allow CPU Access** turned on (Static Mesh editor → Details → General Settings). Otherwise its triangles aren't readable at runtime: the mesh is skipped, and a warning is logged. The editor always has the data.

> Closed (watertight) meshes cut best. Open edges are handled, but the cut face may then be partial.

### 2. Give your character weapons
Add to your character:
* a **Kf Weapon Manager** (from Kerf Combat);
* weapons: a **Kf Cutter**, a **Kf Rifle**, or your own (see the Kerf Combat README);
* optionally a **Kf Grab**.

The manager gives them the standard shooter layout: left mouse fires, right mouse aims, R reloads, 1–9 pick a slot, the mouse wheel and Q switch, hold Tab for the weapon wheel, hold E to grab. The full table, the weapon wheel, ammo and how to write your own weapons are in `Plugins/KerfCombat/README.md`. What the slicer's weapons do with it:

| Input | Cutter | Rifle |
|---|---|---|
| Middle mouse (alt-mode) | Turn the cut 90° | Full auto ↔ single shots |
| Mouse wheel while aiming | Turn the cut in 15° steps | (switches weapons) |
| Hold left mouse while aiming | The cut line spins; let go to fire at that angle | |
| Hold E | Grab the loose piece under the crosshair (Kf Grab). Left mouse throws it; letting go of E drops it | |

**One gun, two modes.** Put a Kf Cutter and a Kf Rifle both on Slot 1 and they act as one gun: press 1 again or B to swap. Each keeps its own magazine.

**Their ammo:**

| Setting | Cutter | Rifle |
|---|---|---|
| Uses Ammo | on | on |
| Magazine Size / Ammo Per Shot | 10 / 1 | 30 / 1 |
| Max Reserve / Starting Reserve | 60 / −1 | 210 / −1 |
| Reload Time | 1.6 s | 2.0 s |

The cutter also works without a manager: it then reads its own **Keys**. These are left mouse to fire, right mouse or Shift to aim, R to flip and the wheel to turn the cut.

The cut is exactly the reticle line on screen. Rays go from the camera through every point of that line. Each ray cuts only the first thing it reaches, so walls block it and nothing behind the target is cut.

The reticle draws itself at the centre of the owning player's screen while the cutter is active, with any HUD class. To draw your own instead, turn off **Draw Reticle** and use **Get Cut Angle**, **Get Reticle Half Length** and **Get Heat**.

Set **Muzzle Component** (your gun mesh) and **Muzzle Socket** so the beam starts at the barrel.

### 3. The kinetic grab
With a weapon manager, the **Kf Grab** is an ability on E (above): the click throws, and the gun doesn't fire on that click. Its ring appears only while it holds something, and the weapon's reticle steps aside meanwhile.

Without a manager, it reads its own keys: hold left mouse on a piece to pull it in, release to drop it, right mouse to throw.

Cuttable pieces can be grabbed: cut parts, and meshes made cuttable as in step 1. A cuttable actor of your own (an `IKfSliceable`) can also offer a body through `KfGrabBody(Point, OutBone)`. For example, a ragdoll corpse returns its skeletal mesh and the bone under the crosshair, so it's held by that limb and the rest hangs from it. Bind **On Thrown Impact** to deal damage when something thrown hits a pawn. Its first argument is the actor that was thrown.

**The pull's look** (*Effects*, optional). Each slot takes any Niagara system that leaves a ribbon trail as it moves, such as an arrow or projectile trail:
* **Pull Stream**: while something is held, copies of it keep flying from the piece to you. Each one travels a spiralling, wavy path, so the pull looks like a current pouring into your hand. Tune it with **Stream Interval**, **Stream Travel Time**, **Stream Amplitude** and **Stream Turns**. In C++, set `StreamTarget` to end it at a hand or a gun.
* **Held Trail**: rides on the held piece. After a throw it stays on the piece through the air.

### The rewind
Add a **Kf Rewind** component to your pawn. Holding **G** (its **Key**; untick **Handle Input** to drive it yourself with **Begin Rewind** / **End Rewind**) rewinds what was cut under the crosshair, within **Range**:
* The newest cuts are undone first. Their pieces glow (**Rewind Glow** in Project Settings → Kerf Slicer) and fly back over **Rewind Seconds** to where they were cut, then join into the piece they came from. Keep holding to undo the next cut, until the thing is whole again where it stood, with its physics as it was. Let go to stop part-way.
* The slice subsystem remembers up to **Max Cut Records** cuts (256). Pieces that are destroyed (by the debris limit, say) drop out of their family; what is left still flies back.
* A cuttable actor of your own (an `IKfSliceable`) can be put back together too: return true from `KfCanRestoreWhole()` and spawn the whole actor in `KfRestoreWhole()`. Its cut-off parts fly back to it first. The Kerfline demo's Hollows do this: they stand up whole, at full health.
* To build your own rewind in C++, `UKfSliceSubsystem` has `RewindFamilyNear` / `RewindFamilyOf` (what a piece belongs to), `RewindStep`, `RewindCutsLeft`, `IsRewinding` and the `OnRewound` event.
* **Get State** (Idle, No Target, Rewinding, Done), **Get Cuts Left** and **On Restored** drive a HUD. It plays its own synthesized sounds (**Sound Volume**) and lights the pieces in flight (**Light Lumens**).

### 4. The assault rifle
Add a **Kf Rifle**. Hold left mouse to fire at **Fire Rate** (600 a minute). Right mouse aims, which tightens the spread and softens the kick. Middle mouse switches between full auto and single shots.

Each bullet travels from the camera through the crosshair, within the spread cone, and calls **Apply Point Damage** on what it hits. Any actor that handles damage (*Event Any Damage* / *Point Damage* in Blueprint, `TakeDamage` in C++) takes hits with no extra code. Loose physics bodies get pushed. Cut pieces and other sliceables are hit on their exact surface, never on a collision box. **On Shot** reports each bullet: what it hit, where, and its direction.

| Group | Setting | Default | Meaning |
|---|---|---|---|
| Firing | Fire Rate | 600 rpm | Rounds per minute |
| | Full Auto | on | The starting fire mode |
| | Damage / Damage Type | 9 / default | Per bullet |
| | Range / Impulse | 12000 cm / 4000 | How far it reaches; the push given to a simulating body |
| | Hit Object Types | world, physics, pawn, destructible | What bullets stop on |
| Spread | Hip Spread / Aimed Spread | 1.6° / 0.35° | Half-angle of the cone |
| | Spread Per Shot / Max Extra Spread / Spread Recovery | 0.3° / 3° / 6°/s | Sustained fire widens the cone, which then settles back |
| | Recoil Pitch / Recoil Yaw / Aimed Recoil Scale | 0.45° / ±0.2° / 0.6 | The view's kick per shot |
| Look | Muzzle Flash, Muzzle Flash Scale, Muzzle Flash Rotation | none | Niagara system spawned at the muzzle every shot, its +X along the shot. Use the rotation if your system faces another way. |
| | Shell Eject, Shell Eject Offset | none, (45, 4, 3) | Spent cases, from beside the gun |
| | Impact Effect, Impact Effect Scale, Impact Sound | none | Where bullets land, facing out of the surface |
| | Fire Sound | none | |
| | Tracer Every / Tracer | 1 / warm streak | A thin streak of light to the impact point; 0 for none |
| | Reticle Color | white | The crosshair's gap shows the current spread |

Share a setup with a **Kf Rifle Settings** data asset. Without a manager it reads its own **Keys**: left mouse fire, right mouse aim, R reload, middle mouse fire mode. **Start Firing**, **Stop Firing**, **Fire Shot**, **Set Aiming** and **Toggle Fire Mode** drive it from code.

### 5. Add your own weapons
Make them from **Kf Weapon Component** in Kerf Combat: see its README. Each weapon's **Wheel Icon** sets its picture on the weapon wheel; the cutter and the rifle draw their own line icons when it is empty.

---

## Tuning

Every number is in the component's Details panel under **Tuning**. To share one setup between several actors, create a data asset: *Content Browser → Miscellaneous → Data Asset → Kf Cutter Settings* (or *Kf Rifle Settings*, *Kf Grab Settings*). Assign it to the component's **Settings**; it then overrides Tuning.

### Kf Cutter

| Group | Setting | Default | Meaning |
|---|---|---|---|
| Firing | Range | 2600 cm | How far the beam cuts |
| | Cooldown | 0.35 s | Time between shots |
| | Reticle Half Length | 36 px | Half the cut line's length on screen (from the hip), which sets the cut's width |
| | Reticle Half Length Aimed | 56 px | The same, while aiming |
| | Rays Per Side | 12 | Rays sampled along each half of the line. More rays catch thinner objects but cost more ray tests. |
| | Blocked By World / World Object Type | on / WorldStatic | Walls of this object type stop the beam |
| | Max Targets | 0 | Most targets one shot can cut (0 = no limit) |
| Cut Angle | Start Angle | 0° | 0 = horizontal, 90 = vertical |
| | Roll Step | 15° | One mouse-wheel step |
| | Flip Angle | 90° | What the flip key turns |
| | Spin While Held | on | Holding fire while aiming spins the line |
| | Spin Speed Max / Spin Speed | 360°/s / 0.75 | Top speed and the fraction of it used |
| | Spin Delay | 0.18 s | Held for less than this, a press counts as a click and doesn't spin |
| | Spin Clockwise | on | Direction of the spin |
| Look | Beam: Color, Intensity, Material, Lifetime, Muzzle Width, Flash Lumens, Flash Radius | teal | The fan of light. Set Lifetime to 0 for no beam. A Material overrides the default emissive colour. |
| | Fire Sound | none | Played at the muzzle |
| | Reticle Color / Reticle Hot Color | teal / amber | The reticle fades to the hot colour while cooling down |
| | Draw Reticle (on the component) | on | Draws the reticle on the owner's HUD while active |

**Input without a manager** (when *Handle Input* is on): Fire, Aim (several keys allowed), Flip (middle mouse), Reload (R), Roll Clockwise and Roll Counter Clockwise, each any key. Turn *Handle Input* off to drive the cutter yourself. Call **Try Fire** (uses a round), **Fire** (ignores the cooldown and the magazine), **Set Aiming**, **Start Spin** / **Release Spin**, **Roll Fan**, **Flip** and **Set Cut Angle**. **On Fired** reports how many things each shot cut.

### Kf Weapon Manager
Its settings (keys, the weapon wheel, sounds, slow-down) are listed in `Plugins/KerfCombat/README.md`.

### Kf Grab

| Setting | Default | Meaning |
|---|---|---|
| Range | 2500 cm | Reach beyond the owner |
| Max Volume | 1 500 000 cm³ | Biggest piece it can lift (a 115 cm cube). 0 = no limit |
| Hold Offset | (190, −15, 45) | Where it holds the piece: forward along the view, right, up |
| Stiffness / Max Pull Speed / Response | 9 / 2400 cm/s / 12 | The spring that pulls the piece to the hold point |
| Spin Damping | 3 | How fast a held piece stops spinning |
| Snag Distance | 600 cm | A stuck piece is let go once it is this far past Range from the hold point |
| Drop Speed | 500 cm/s | Speed cap when dropped |
| Throw Speed / Throw Spin | 3200 cm/s / 200°/s | Thrown pieces arc onto the crosshair point |
| Impact Min Speed / Impact Window / Impact Speed Kept | 450 cm/s / 2.5 s / 0.35 | When **On Thrown Impact** fires, and the speed the piece keeps after a hit |
| Impact Object Types | Pawn | What a thrown piece can strike |

### Project settings
*Project Settings → Plugins → Kerf Slicer* (saved to `Config/DefaultGame.ini`):

| Setting | Default | Meaning |
|---|---|---|
| Max Pieces | 200 | Loose pieces alive at once. Over the limit, the smallest and oldest go first. |
| Large Piece Volume | 300 000 cm³ | Pieces bigger than this are removed only after all smaller ones |
| Crumb Volume / Crumb Lifetime | 15 cm³ / 8 s | Tiny pieces fade after a while |
| Kill Z | −3000 cm | Pieces that fall below this are removed |
| Pieces Block Pawns | off | On: characters cannot walk through pieces. A piece held with the kinetic grab passes through its holder until it is clear of them again. |
| Density, Min/Max Mass, Linear/Angular Damping | 0.0006 kg/cm³ … | Physics of pieces |
| Max Depenetration Velocity / Separation Speed | 150 / 60 cm/s | Keep fresh pieces from flying apart; how hard a cut pushes the halves apart |
| Use Fresh Piece Channel / Fresh Piece Channel / Grace | off | Optional: give pieces from one cut a short window in which they ignore each other. Needs an unused object channel; add one in *Project Settings → Collision*. |
| Commit Budget Ms | 4 ms | Game-thread time per frame for adding finished cuts to the world |
| Cap UV Scale | 0.01 | UV scale on cut faces (world-projected) |
| Show Cuts | off | Draw each cut's outline for a moment (also the `Kerf.ShowCuts 1` console command) |

---

## Blueprint API

| Node | Where |
|---|---|
| Make Sliceable, Spawn Sliceable Mesh, Slice Actor, Slice All In Radius, Is Sliceable | *Kerf Slicer* function library |
| Slice Actor, Register Material, Stats, On Sliced, On Piece Spawned | **Kf Slice Subsystem** (Get World Subsystem) |
| Weapon manager, weapon wheel, ammo, health | **Kerf Combat** (see its README) |
| Start Firing, Stop Firing, Fire Shot, Toggle Fire Mode, Get Spread, On Shot | **Kf Rifle** |
| Get Volume, Age, Keep Alive, Pieces Simulate | **Kf Debris** (each loose piece) |
| Begin Rewind, End Rewind, Get State, Get Cuts Left, On Restored | **Kf Rewind** |

*Slice All In Radius* is an easy way to make a sword, an explosion or a trap: give it a point and a plane normal.

## C++

```cpp
#include "KfSliceSubsystem.h"
#include "KfSliceLibrary.h"

// cut anything sliceable along a world plane (through Point, with normal N)
UKfSliceSubsystem::Get(this)->SliceActor(Target, Point, N);

// make a placed mesh cuttable, with a "wood" interior
UKfSliceLibrary::MakeSliceable(MeshComponent, WoodInterior, /*bSimulatePhysics*/ false);
```

* **Your own cuttable actor:** implement `IKfSliceable` (`KfSliceable.h`: ray test, bounds, prepare a job, apply the result). Call `UKfSliceSubsystem::RegisterSliceable(this, this)` in BeginPlay and `UnregisterSliceable` in EndPlay. `AKfDebris` is the reference implementation.
* **Meshes from code:** `KfMeshBuilder.h` (`KfMesh::FBuilder`, `AddBox`, `AddCylinder`, `SurfaceNets`). Get material ids from `RegisterMaterial`. Spawn with `UKfSliceSubsystem::SpawnMesh`.
* **The slicer alone, with no actors:** `SlicerCore.h` (`Kf::PrepareMesh`, `Kf::Slice`, `Kf::MakeRigidFragment`, `Kf::ConvexHull`). It is plain C++ data, safe on any thread.
* **Skinned characters:** `KfAnim.h` loads a skeletal mesh and its clips, poses them from C++, and reads LOD render data into a sliceable mesh. `KfBody.h` (`FKfSkinnedBody`) is the CPU-skinned rig. `KfGpuSkin.h` turns a cut body back into a GPU-skinned `USkeletalMesh`. These are lower-level building blocks. The *Kerfline* demo's `AKfHollow` shows how to combine them into an enemy that loses limbs, keeps animating and crawls. Materials used on cut characters need *Used with Skeletal Mesh*.
* **Borrowing clips from another character:** `KfAnim::MakeRetarget` and `KfAnim::SampleRetargeted` play one skeleton's clips on another that uses the same bone names (the mannequin family: Manny, UE4-mannequin characters, Paragon heroes and minions), with no IK Retargeter asset. You give each side a standing idle as its reference. Every bone then carries over its change from that idle in component space, so the two skeletons' bone axes may differ. The pelvis moves with the source's, scaled to the target's height, so steps, crouches and falls land at the right height. The demo uses it to put a Paragon minion's sword attacks, flinches and deaths on its reptile monster and on Wraith.
* **Custom muzzle:** every weapon has **Muzzle Component** / **Muzzle Socket**. In C++ you can instead set `MuzzleProvider` (a `TFunction<FVector()>`) on any `UKfWeaponComponent` (Kerf Combat). `PreFire` runs right before a shot, for example to pose the gun. Give the cutter and the rifle the same two functions to make them one gun.
* **The grab as a hold ability:** `UKfGrabComponent` implements Kerf Combat's `IKfHoldAbility`, which is how the weapon manager drives it from the E key.

## Console commands
| Command | |
|---|---|
| `Kerf.SelfTest` | Cut an engine cube and log PASS/FAIL. `Kerf.SelfTest quit` quits afterwards (for unattended runs) |
| `Kerf.ShowCuts 0/1` | Draw the outline of each cut |

## Tests
`Session Frontend → Automation → KerfSlicer`, or from the command line:
```powershell
UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests KerfSlicer; Quit" -unattended -NullRHI
```

## Limits
* Physics uses one convex hull per piece, so a concave piece (a U shape) collides as if it were filled in.
* Pieces are rigid. A cut-off limb doesn't keep its own ragdoll.
* Each static mesh is read from LOD 0. For a Nanite mesh, that is its fallback mesh.
* Single-player. Cuts are not replicated.
* Meshes modelled as many separate shells (a crate whose planks are their own geometry, a character whose head, body and limbs are separate meshes) are kept together. Shells that touch along open seams are joined, and so are parts whose bounds overlap; on a skinned mesh, overlapping parts are joined only if they share a bone. Each side of the cut is still split into the pieces that are really apart. A C++ caller can turn this off with `FSliceOptions::bMergeSeams` and `bMergeOverlapping`.

## License
MIT. See `LICENSE`. The plugin contains no third-party assets.
