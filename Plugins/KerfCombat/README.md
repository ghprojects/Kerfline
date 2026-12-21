# Kerf Combat

Drop-in combat basics for Unreal Engine 5, for any game:
* a **weapon manager**: standard shooter controls for any number of weapons (number keys, modes, mouse wheel, last weapon, melee, a hold-to-grab ability) on Enhanced Input;
* a **weapon wheel**: hold Tab, point the mouse at a weapon, let go. It shows one slice per weapon with an icon, slows the game while it is open, and has its own built-in sounds;
* a **weapon base** to build your weapons on: fire, aim, alt-mode and reload events, a magazine with a reserve and a timed reload, and where shots leave the gun;
* a **health component**: damage, healing, regeneration, death and revival, and optional parts (limbs, a head) that can be lost one by one.

Every number can be changed in the editor, and everything works from Blueprint or C++. No assets are needed: the wheel draws its own icons and makes its own sounds.

It is the base of the **Kerf Slicer** plugin (real-time mesh slicing, a cutter gun, an assault rifle and a kinetic grab), but needs nothing from it.

Engine: **Unreal Engine 5.8** (C++ project, or Blueprint project with a C++ toolchain installed). Platform-independent code; tested on Windows. It turns on the Enhanced Input plugin that ships with Unreal.

---

## Install

1. Copy the `KerfCombat` folder into your project's `Plugins/` folder (create it if needed).
2. Right-click your `.uproject` → *Generate Visual Studio project files* (or let the editor compile it on open).
3. Open the project. *Edit → Plugins → Gameplay → Kerf Combat* should be enabled. It is enabled by default for project plugins.
4. Using it from C++? Add `"KerfCombat"` to `PublicDependencyModuleNames` in your module's `.Build.cs`.

---

## Weapons

### 1. Set up the weapon manager
Add to your character:
* a **Kf Weapon Manager**;
* your weapons: Blueprint or C++ classes made from **Kf Weapon Component** (step 3), or Kerf Slicer's **Kf Cutter** and **Kf Rifle**;
* optionally a hold ability: any component that implements **Kf Hold Ability**, such as Kerf Slicer's **Kf Grab**.

The manager finds them all when play starts and gives them the standard layout:

| Input | Action |
|---|---|
| Left mouse | Fire |
| Right mouse (hold) | Aim (turn on *Toggle Aim* to click instead) |
| Middle mouse | The weapon's alt-mode (a fire mode, a scope...) |
| R | Reload |
| 1–9 | Weapon in that slot. Pressing the number of the weapon already out switches to its next mode (below) |
| B | Switch mode: the next weapon in the same slot |
| Mouse wheel | Next / previous weapon. **While aiming**, the weapon may use it instead |
| Q | Swap back to the last weapon |
| Hold Tab | The weapon wheel (below) |
| Hold E | The hold ability, with any weapon out: pick up what is aimed at. Left mouse throws it; letting go of E drops it |
| V | Melee: fires the **On Melee** event for your game to play its quick attack |

Movement, jumping, crouching and looking stay with your character, as usual. While the wheel is open the mouse points at a weapon instead of turning the view: skip your look input while **Is Weapon Wheel Open** is true if your character reads the mouse itself.

**Enhanced Input or not.** If the project uses Enhanced Input (*Project Settings → Input → Default Classes*: Enhanced Player Input, the default in UE5 template projects), the manager makes its own input actions and mapping context from **Keys**. If not, it reads the same keys directly. Either way you change keys in **Keys**. For an in-game rebinding menu, assign your own Input Action assets under **Actions**, map them in your own **Mapping Context**, and set it on the manager.

**Weapon slots.** Each weapon's **Slot** (1–9) sets its number key and its place in the cycle. Leave Slot at 0 and the weapon takes the next free number.

**One gun, several modes.** Give two weapons the same Slot and they act as one gun with two modes. Press its number again or B to swap modes. Coming back to the slot later brings back the mode you last used. Each mode keeps its own magazine.

### 2. The weapon wheel
Hold **Tab**. A wheel opens in the middle of the screen with one slice per weapon: its icon, slot number, name and ammo. The world dims and slows to a quarter speed (single player only).

* Move the mouse towards a weapon (or push a gamepad's right stick). The slice it points at grows and lights up, and the middle names it.
* Let go of Tab, or left-click, to take it. Right-click closes the wheel without changing.
* Letting go without pointing anywhere changes nothing. Drifting back towards the centre keeps the weapon you pointed at last.
* A tick plays as the pointer reaches each weapon (a little higher round the wheel), and a chime when you take a different one. Set your own sounds, or turn them off, in the manager's settings.

Each weapon shows its **Wheel Icon**, a white-on-transparent texture. Without one it draws its own line icon: Kerf Slicer's cutter and rifle have one, and your own weapon shows its slot number. A C++ weapon can draw its own icon by overriding `DrawWheelGlyph` (`DrawGlyphLines` helps).

To draw your own wheel, turn off **Draw Weapon Wheel** and use **On Weapon Wheel**, **Get Wheel Hover** and **Get Weapons**. **Point Wheel**, **Point Wheel At** and **Cancel Weapon Wheel** drive the open wheel from your own code.

### 3. Make your own weapons
Make a Blueprint class from **Kf Weapon Component** (*Add → Blueprint Class → All Classes → KfWeaponComponent*). Add it to your character, set its **Slot** and **Display Name**, and override the events you need.

| Event | Called when |
|---|---|
| On Equipped / On Unequipped | It is taken out or put away. By default the component is activated / deactivated, so it ticks only while out. |
| On Fire Pressed / On Fire Released | Left mouse (not while the hold ability holds something or the weapon wheel is open) |
| On Aim Changed | Aim starts or stops (also on switching weapons while aiming) |
| On Alt Mode | Middle mouse |
| On Reload | R. By default it starts a reload (see Ammo) |
| On Wheel While Aiming | Mouse wheel while aiming. Return **true** to use it; false lets the wheel switch weapons |

**Ammo.** For a gun, turn on **Uses Ammo** and call **Consume Ammo** before each shot: it returns false when the gun can't fire, and handles the dry click and the automatic reload itself.

| Setting | Default | Meaning |
|---|---|---|
| Uses Ammo | off | Off: never runs dry |
| Magazine Size / Ammo Per Shot | 10 / 1 | |
| Max Reserve / Starting Reserve | 60 / −1 | Spare rounds; −1 starts full |
| Infinite Reserve | off | Reloads still take time |
| Reload Time | 1.5 s | |
| Auto Reload | on | Reloads when the last round is fired, or when fired empty |
| Reload Sound / Empty Sound | none | Empty Sound is the dry click |
| Draw Ammo | on | Shows the magazine and reserve beside the reticle, and a ring that fills during a reload |

Switching away cancels a reload. Firing empty with no reserve only clicks. Use **Add Ammo** for pickups, plus **Refill Ammo**, **Set Ammo**, **Start Reload**, **Get Ammo**, **Get Reserve** and **Is Reloading**. The events are **On Ammo Changed**, **On Reload Started**, **On Reload Finished** and **On Empty**.

**Muzzle.** Set **Muzzle Component** (your gun mesh) and **Muzzle Socket** so shots start at the barrel. In C++ you can instead set `MuzzleProvider` (a `TFunction<FVector()>`); `PreFire` runs right before a shot, for example to pose the gun.

The manager's **On Weapon Changed** reports each switch, for showing the right gun mesh and playing animations. **Get Current Weapon**, **Equip Weapon**, **Equip Slot**, **Cycle Weapon**, **Switch Mode** and **Swap To Last Weapon** drive it from your own code. Turn off **Handle Input** and call **Fire Input**, **Aim Input**, **Weapon Wheel Input** and the rest to feed it from your own input system or from AI.

### 4. A hold ability
Any actor component can be the hold-key ability by implementing the C++ interface `IKfHoldAbility` (`KfHoldAbility.h`): `HoldStart`, `HoldEnd`, `HoldThrow`, `IsHoldingSomething` and, optionally, `OnManagedByWeapons`. The manager uses the first such component on the actor. Kerf Slicer's kinetic grab is one.

### Weapon manager settings

| Setting | Default | Meaning |
|---|---|---|
| Handle Input | on | Read the player's input. Off: call the input functions yourself. |
| Keys | the layout above | Every key, including the nine slot keys |
| Mapping Context / Actions / Mapping Priority | none / none / 1 | Your own Enhanced Input assets (optional) |
| Toggle Aim | off | Right mouse toggles aiming instead of holding it |
| Grab Ability | on | Use the actor's hold ability on the grab key |
| Draw Weapon Wheel | on | Off: draw your own wheel |
| Wheel Radius, Wheel Inner Fraction | 250 px (on a 1080 px tall screen), 0.45 | The wheel's size and the hole in the middle that names the weapon |
| Wheel Mouse Speed, Wheel Dead Zone | 14, 0.3 | How far the pointer moves for the mouse's motion, and how far it must leave the centre to pick a slice |
| Wheel Time Dilation | 0.25 | Game speed while the wheel is open (1: none). Only in single player |
| Wheel Click Picks | on | A left click takes the pointed-at weapon at once |
| Wheel Color, Wheel Highlight, Wheel Background | | The lines and text, the pointed-at slice, and the slices' fill |
| Wheel Hover Sound, Wheel Pick Sound | none | Your own sounds for the pointer reaching a weapon and for taking one |
| Built In Wheel Sounds, Wheel Sound Volume | on, 0.6 | With no sound set, the plugin's own sounds, made in code |

---

## Health

Add a **Kf Health** component to anything that can be hurt: the player, enemies, a door, a barrel.

* **Damage.** Call **Apply Damage**. With **Apply Actor Damage** on (the default) it also takes the damage the engine sends its actor, so Unreal's *Apply Damage*, *Apply Point Damage* and *Apply Radial Damage* work with no wiring. Turn it off if the actor's own *Take Damage* calls Apply Damage itself, or the damage would count twice.
* **Healing.** **Heal** (not past Max Health), **Set Health**, and **Revive** to bring the dead back with some health and every part restored.
* **Death.** Health reaching 0 kills, once: **On Death** fires and the component takes no more damage or healing until revived. **Kill** kills outright.
* **Regeneration.** Turn on **Regenerate**: after **Regen Delay** seconds without damage, health climbs at **Regen Per Second** up to **Regen Limit** (a fraction of Max Health, so it can stop at half).
* **Parts.** List the parts that can be lost under **Parts**, or add them with **Add Part**: a name (`arm_l`), a group (`Arm`), the health **Damage On Loss** takes, and whether losing it is **Fatal**. Call **Lose Part** when one is cut, shot or broken off. **Count Lost Parts** / **Count Parts** by group tell a character to limp, crawl or drop its weapon.

| Setting | Default | Meaning |
|---|---|---|
| Max Health / Start Health | 100 / −1 | Start Health −1 starts full |
| Invulnerable | off | Takes no damage (healing still works) |
| Damage Scale | 1 | Multiplies all damage taken (difficulty, armour) |
| Apply Actor Damage | on | Take the engine's damage events for its actor |
| Regenerate, Regen Delay, Regen Per Second, Regen Limit | off, 4 s, 3, 1 | See above |
| Parts | none | The parts that can be lost |

| Events | |
|---|---|
| On Health Changed | Any change: the new health and the change |
| On Damaged | Damage taken: how much, and what dealt it |
| On Death | It died, and what killed it |
| On Part Lost | A part was lost: its name and group |
| On Revived | It came back |

Read it with **Get Health**, **Get Max Health**, **Get Health Fraction** (for a bar), **Is Dead**, **Is Alive**, **Is Full Health**, **Get Time Since Damage** and **Is Part Lost**.

---

## Blueprint API

| Node | Where |
|---|---|
| Equip Weapon / Slot, Cycle Weapon, Switch Mode, Swap To Last Weapon, Get Current Weapon, Get Weapons, On Weapon Changed, On Melee, On Weapon Wheel | **Kf Weapon Manager** |
| Get Wheel Hover, Point Wheel, Point Wheel At, Cancel Weapon Wheel, Is Weapon Wheel Open | **Kf Weapon Manager** (the wheel) |
| Get Ammo, Get Reserve, Add Ammo, Consume Ammo, Start Reload, Is Reloading, On Ammo Changed, On Empty | any weapon (**Kf Weapon Component** and its children) |
| Apply Damage, Heal, Set Health, Kill, Revive, Lose Part, Add Part, Get Health Fraction, On Death... | **Kf Health** |

## C++

* `KfWeaponComponent.h`, `KfWeaponManagerComponent.h`, `KfHealthComponent.h`, `KfHoldAbility.h`: the components above.
* `KfUISound.h`: the built-in interface sounds (`KfUISound::Play`, `KfUISound::Render`), synthesised at run time.
* `KfView.h`: the view a weapon aims with (the owning player's camera, or an AI's eyes) and the HUD canvas helper the weapons draw with.

## Console commands
| Command | |
|---|---|
| `Kerf.SaveUISounds` | Save the built-in wheel sounds as .wav files in *Saved/KerfCombat*, to listen to or edit |

## Tests
`Session Frontend → Automation → KerfCombat`, or from the command line:
```powershell
UnrealEditor-Cmd.exe YourProject.uproject -ExecCmds="Automation RunTests KerfCombat; Quit" -unattended -NullRHI
```

## Limits
* Single-player. Nothing is replicated; the wheel's slow-down only happens in a standalone game.
* The wheel and the ammo counter draw on the HUD canvas. For UMG, turn off their drawing and build your own from the same functions and events.

## License
MIT. See `LICENSE`. The plugin contains no third-party assets.
