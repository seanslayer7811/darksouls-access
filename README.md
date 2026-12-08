# Dark Souls Access

A screen reader mod for **Dark Souls: Prepare to Die Edition** (Steam, `DARKSOULS.exe` 1.0.2.0). It speaks the
game's menus through NVDA, or through the Windows voice when NVDA is not running.

You play with the game's normal controller controls. The mod uses only L3 (click the left stick), which the
game doesn't use, and the D-pad while its scanner is open.

- **Menus:** the title screen, the main menu, the settings screens, character creation and message boxes
  (version 0.1).
- **The guide (0.2):** a Last of Us style beacon trail to the current objective, all the way from your cell in
  the Undead Asylum to Gwyn. L3 turns the camera to the next beacon.
- **The scanner (0.2):** objectives, bonfires, items, doors, people, enemies, bosses and messages around you.
  Pick one and the beacons lead there.
- **Fights (0.2):**
  - L3 faces the boss.
  - R3 lock-on says the boss's name and health.
  - The boss's health is called out as it falls.
  - A tone warns of each attack: high when you can block or parry it, low when you should dodge.
- **Spoken in play (0.2):**
  - action prompts ("Open", "Pick up", "Climb up");
  - items you pick up;
  - messages and dialogue;
  - boss names;
  - "You died" and "Health low".

## Install

1. Build: run `build.cmd` (needs Visual Studio 2022 Build Tools with the C++ x86 tools). It makes `build\dinput8.dll`.
2. Close the game, then run `powershell -ExecutionPolicy Bypass -File install.ps1`.
3. Start the game from Steam. You hear "Dark Souls Access loaded" right away.

`install.ps1` copies these files into the game's `DATA` folder, next to `DARKSOULS.exe`:

| File | What it is |
| --- | --- |
| `dinput8.dll` | The mod. The game loads it in place of Windows' DirectInput, and it passes DirectInput on unchanged. |
| `nvdaControllerClient.dll` | NVDA's 32-bit controller client (LGPL 2.1, see `nvda\license.txt`). |
| `dsaccess-nav.bin` | Every map's nav mesh in one piece (from `data\`, made by `tools\buildnav.py`). |
| `dsaccess-goals.txt` | The objectives, in order (made by `tools\route.py`). |
| `dsaccess-places.txt` | What the scanner lists and what labels beacons (made by `tools\places.py`). |
| `dsaccess-lifts.txt` | The game's elevators (from the maps' elevator regions), Blighttown's ladder objects, and every ladder's foot and top (made by `tools\lifts.py`). |
| `dsaccess-locks.txt` | The doors that need a key: their open flags, the key, and where to get it (made by `tools\locks.py` from ObjActParam, ItemLotParam and the maps). |
| `dsaccess.ini` | Settings, created only if it is missing. |

If the game is running, `install.ps1` renames the mod's DLL aside and puts the new one in place; it loads the
next time the game starts.

The game has no files of these names, so nothing is replaced. If one were present, the script would save it
to `backup-game-files\` first. Every file it places is recorded in `installed-files.json`.

**Uninstall:** close the game and run `powershell -ExecutionPolicy Bypass -File uninstall.ps1`. It removes
every recorded file and restores any original it replaced.

**Settings** (`DATA\dsaccess.ini`):

| Setting | Effect |
| --- | --- |
| `Enabled=0` | Turns the mod off without uninstalling it. |
| `Debug=1` | Writes each menu's texts and changing fields to the log, for finding where a new menu keeps its cursor. |
| `[Beacons] Ping=0` | Turns the beacon ping off. |
| `[Beacons] AttackCues=0` | Turns the attack tones off. |
| `[Beacons] TurnSign` | Written by the mod the first time L3 turns the camera. |
| `[Progress-<character>] Reached` | The walking objectives each character has completed. |
| `[Beacons] TestKeys=1` | For testing only. F5 acts as L3, and `%LOCALAPPDATA%\Dark Souls Access\test-input.txt` drives a virtual controller inside the mod: `stick LX LY MS`, `rstick RX MS`, `button A/B/X/Y/LB/RB/L3/R3/START/BACK/UP/DOWN/LEFT/RIGHT MS`, `wait MS`, `follow SECONDS` (walks toward the beacons), `goal N` (makes objective N current). |

## Controls in play

| Control | What it does |
| --- | --- |
| L3, tap | Turns the camera to the next beacon and says "Beacon 3 of 12, 8 meters", with the beacon's label if it has one. Since movement follows the camera, pushing the left stick forward then walks toward the beacon. In a boss fight, L3 instead faces the boss and gives its name, health and distance. Your own right stick always wins: moving it ends the turn at once. |
| L3, hold 1 second | Opens or closes the scanner. |
| D-pad, while the scanner is open | Left and right change category; up and down step through what's in it, nearest first. Each entry gives its name, distance, direction, and height ("26 meters ahead right, 10 meters up"). The game doesn't see the D-pad while the scanner is open. |
| L3, tap, while the scanner is open | Picks the entry you heard last. A place: the beacons lead there, and you hear "Arrived" when you get there. A main objective: you follow it from now on. A sub-objective: the beacons lead to it, then back to the main objective. |
| R3 | The game's lock-on, unchanged. On a boss it also says the boss's name, health and distance. |
| Numpad 1 (keyboard, with the game in front) | Infinite health on or off ("Infinite health on"). While it's on you take no damage and can't die, and any health lost is put back. It stays on until you press it again or quit the game. |

**Scanner categories:**
- **Objectives:** the main objective you follow (its next step), the other open main objectives (their next step), then the sub-objectives within 250 m (see Objectives).
- **Bonfires.**
- **Items:** what's still lying in the world, by its game name; picked-up items drop out.
- **Doors and levers:** doors, gates, levers, elevators and chests, with "open" once opened.
- **People:** anyone you can talk to.
- **Enemies:** live ones within 50 m, bosses by name, with health once hurt.
- **Bosses and fog walls:** defeated bosses drop out.
- **Messages:** what the floor messages say, with buttons named for an Xbox controller ("RB: Attack").

All lists cover 150 m around you (enemies: 50 m), nearest first.

## The beacons

- **The ping** comes from the next beacon's direction relative to the camera. It is:
  - faster when the beacon is near;
  - higher when it's ahead and lower when it's behind;
  - a little higher when the beacon is above you and lower when below;
  - highest of all at the last beacon.
- **Beacons and routes:**
  - The route follows the game's own nav meshes, with a beacon every 3.5 m at most and at every corner.
  - A chime plays at each beacon, and a short melody when an objective is done.
  - A new objective is spoken with its distance and direction.
  - **Reaching a beacon:** within 1.4 m across and 2 m in height. The guide then moves on to the next one, but not while the straight line from where you stand to it would leave the nav mesh: you'd cut the corner into a wall or a door frame. Then it keeps pointing at the corner until you're within 0.5 m of it.
  - **On the floor:** beacons between two corners sit on the floor under them. Before, a straight line between corners could float up to 6 m over stairs and slopes, and those beacons never counted as reached.
- **Ladders, elevators and drops** come from the route itself:
  - **Ladders:** every ladder in the game is in the beacon network: 94 of them (29 in Blighttown, 12 in the Catacombs, 7 each in Undead Burg and the Tomb of the Giants, …), listed in `dsaccess-lifts.txt`. The game flags each ladder's foot and top on its nav mesh. `tools\lifts.py` pairs them, and the mod joins each foot straight to its top, both ways, so a route can always climb it whatever the wall between is flagged. The climb's column of upright cells is ladder too, and so are the WALL cells beside Blighttown's 47 wooden ladder objects.
    - The beacon where a ladder starts can't be skipped: nothing past it counts until you're within 1 m of it, because you have to stand at the foot or top to get on. Beacons up the rungs count as you climb.
    - Spoken as you come within 10 m: "Ladder ahead, 4 meters, up 6 meters. At its foot, face it and press the action button to get on, then hold the stick up until you step off." Going down, it says top and down.
    - `tools\sim` climbs all 94 ladders up and down (188 climbs): each one is routed, labelled and climbed.
  - **Falls:** a drop down a sheer wall over 8 m costs as much as 150 m of walking, and over 15 m as much as 1,000 m (it can kill you), so routes use one only when there's no other way. Before, routes treated every ladder as a wall to walk around: the route from the first bell to the Capra Demon was 828 m, now 645 m.
  - **Elevators:** the 15 elevators, from the maps' own elevator regions (`dsaccess-lifts.txt`): Firelink to Undead Parish, Firelink to New Londo, New Londo's floodgate, cathedral and Darkroot lifts, Sen's Fortress, Anor Londo's rotating elevator, the two in the Duke's Archives, Quelaag's Domain to the Demon Ruins, and Oolacile's five. Routes ride them, with one beacon at each stop: "Elevator ahead (Sen's Fortress), 4 meters. Step onto it and stand still: it takes you up 48 meters. If it doesn't move, it may be at the other end: step off and back on, or look for a lever beside it."
  - **One-way drops:** any other upright wall over 2 m tall can only be dropped down, never climbed (the Asylum balcony onto its demon, the hole into the Abyss, the pit to Nito). Before, routes could lead up a sheer wall.
  - **Drops:** "Drop ahead, 3 meters: walk off the edge, 12 meters down. It's a long fall: you take damage."
- **Far on foot:** when the target is over 400 m away on foot (and over 2.5 times the straight distance), or there's no way on foot at all, the guide says once which bonfire to warp to, as soon as you can warp (with the Lordvessel): "Far on foot; there's no way on foot from here. Warp to the bonfire in the Crystal Cave: rest at a bonfire and choose Warp. From there it's 53 meters." Before the Lordvessel, a route with no way on foot says so, and that a Homeward Bone takes you back to the last bonfire you rested at.
- **Labels:**
  - A beacon that passes a ladder, elevator, drop, door, gate, lever, fog wall, bonfire, or an item lying beside the path is named as you come within 10 m: "Door ahead, 2 meters", "Fog wall ahead".
  - A ladder adds what to do: "At its foot, press the action button to climb, then hold the stick up."
- **Help when you stray:**
  - **Off the path** (more than 4 m off for 1.5 s): a low tone, "Off the path. New beacons lead back.", and a new route.
  - **Wrong way** (walking away for 3 s): "Wrong way. Beacon behind left."
  - **Blocked** (pushing the stick for 2.5 s without moving): if the game shows a prompt, "Blocked. The prompt says Open: press the action button." Otherwise, where the beacon is.
  - **Standing still** for 20 s: where the beacon is.
  - **A locked door in the way** (one of the 9 doors that need a key, from `dsaccess-locks.txt`): when a route goes through one you can't open yet, the guide first looks for a way around it. If there is none, it says what the door needs and leads you to the key first: "The door ahead is locked: it needs the Sewer Chamber Key. Beacons lead to the key first." At the key: "The Sewer Chamber Key is here. Press the action button when the prompt says Pick up." Once you have it: "You have the Sewer Chamber Key. Beacons lead on through the door." For a key someone gives you, it says who (Oscar, Ingward). If the key can't be reached from where you are (the Asylum F2 West Key lies in Firelink Shrine), it says so. A door you've opened, or have the key for, is open to routes again. The Master Key counts for the doors it opens.
  - **A door that won't open** ("Does not open from this side", locked): if it's a locked door from the list, as above. Otherwise its doorway is closed to routes for the rest of the session, and the guide says "Finding another way."
- **Quiet times:**
  - The guide is silent while a menu or loading screen is up.
  - In a boss fight the ping and the path warnings stop, unless you picked something in the scanner.

## Objectives

The guide works in **main objectives**: the main quest, each made of steps. A main objective opens once
the main ones it needs are done, so there is often more than one open, and you choose the order:

| Main objective | Opens after | Steps |
| --- | --- | --- |
| Escape the Northern Undead Asylum | (start) | cell key, cell door, courtyard bonfire, great hall, escape through the left gate, second bonfire, Oscar, fog door above the hall, Asylum Demon (plunging attack), Big Pilgrim's door, cliff and crow |
| Ring the first Bell of Awakening, in Undead Parish | the Asylum | Firelink bonfire, up to Undead Burg, watchtower fog, Taurus Demon, Undead Burg bonfire, Parish roof fog, Bell Gargoyles, bell lever |
| Ring the second Bell of Awakening, below Blighttown | the Asylum | Capra Demon, the Depths bonfire, Gaping Dragon, Blighttown bonfire, Quelaag, bell lever |
| Climb Sen's Fortress | both bells | Iron Golem |
| Anor Londo: receive the Lordvessel | Sen's Fortress | Ornstein and Smough, the Lordvessel |
| Lord Soul: the Four Kings | the Lordvessel | Sif (for the Covenant of Artorias), Darkroot bonfire, the Four Kings |
| Lord Soul: Gravelord Nito | the Lordvessel | Pinwheel, Nito |
| Lord Soul: Seath the Scaleless | the Lordvessel | Seath |
| Lord Soul: the Bed of Chaos | the Lordvessel | the Bed of Chaos |
| Link the fire: defeat Gwyn | all four Lord Souls | Gwyn |

- **Choosing:**
  - The guide follows one main objective at a time: the one you last chose (kept per character in `dsaccess.ini` as `Main=`), otherwise the first open one.
  - In the scanner's **Objectives** category you hear first the main objective you're following, as its next step ("Main objective: Go along the corridor, up the ladder…"). Then come the other open main objectives with their next step ("Main objective, Ring the second Bell of Awakening, below Blighttown: Go down to Lower Undead Burg…"), then the sub-objectives.
  - Tap L3 on another main objective to follow it ("Following: Ring the second Bell of Awakening. Next: …").
- **Sub-objectives** are optional side objectives, never steps of the main quest. They are, within 250 m and nearest first:
  - keys that aren't part of a main step ("Sub objective: Get the Watchtower Basement Key, a key");
  - Fire Keeper Souls (stronger Estus), the Peculiar Doll (the Painted World), embers (more upgrades) and rings;
  - the bosses the main quest doesn't need ("Sub objective: Optional boss: Moonlight Butterfly").

  What a main step already leads to (the Dungeon Cell Key, the Basement Key) is left out, and Firelink's spare-key chests are too. A sub-objective drops out once its item is picked up or its boss is dead. Tap L3 on one and the beacons lead there; on arrival they go back to the main objective. There are 47 in the game.
- **When a main objective is finished:** you hear "Main objective complete", and when more than one is open, which ones are ("Open main objectives: …; Choose in the scanner").
- **When a step is done:**

  | Kind of step | Done when |
  | --- | --- |
  | Boss | Its defeat flag is set. |
  | Bell | Its ringing flag is set. |
  | Door | Its opened flag is set. |
  | Picked-up item | Its pickup flag is set. |
  | Bonfire | You've rested at it. |
  | Talking to someone for an item | The item is in your inventory (Oscar: the Undead Asylum F2 East Key). |
  | Any other step | You walk within its radius. |

  A later step done means the earlier ones are too, and a main objective is done when its flag is set, its last step is done, or a main objective that needs it has begun. So a save loaded midway starts at the right place.
- **Bonfire stops:** any leg over 200 m between two steps is broken at the bonfires its route passes ("On the way: go to the bonfire in Blighttown, and light it").

### Accuracy

- **Positions:** every step and scanner place is positioned from the maps' MSB data (a part, region, ObjAct or treasure).
- **Where to stand:** `tools\audit.py` measures how far each one lies from walkable nav mesh.
  - All steps are within 1.5 m except the crow's cliff spot, which is 2.3 m up.
  - 58 of 888 places are farther: items on ledges, levers on walls, bosses that spawn in the air.
  - Each such place gets a standing spot, the nearest walkable point within 12 m. Beacons end there, while distances, directions and heights are spoken to the thing itself.
- **The route's end:**
  - When the target stands on the last nav mesh cell, the route ends exactly on it.
  - Otherwise it ends at that cell's nearest point, with a last beacon on the target when that's within 2.5 m.
- **What routes avoid:** they keep off nav mesh cells you can't really walk. Those are WALL cells (mostly upright), upright cells, cells switched off by events (DISABLE), INSIDE_WALL and HOLE cells. Each costs as much as 40 m of walking, so a route uses one only when there's no other way. EDGE cells along drops cost 2 m, so routes keep to the middle.
- **Your own cell:** where you stand is never taken to be a wall or upright cell when another fits.
- **Beacon spacing:** a beacon every 3.5 m at most and at every corner. Each counts as reached within 1.4 m across and 2 m in height.
- **Checking routes:** `tools\checkroute.py` checks that every step joins the step before on the nav mesh. All do, except the crow flight from the Asylum to Firelink, which is scripted rather than walked.
- **The log:** each route is logged with its start, its target and its last beacon.

## How the guide works

- **Player:** `ChrIns = [[[0137DC70]+4]+0]`. Position is `[[ChrIns+28]+1C]+10`, as x, y, z in metres with Y up; these are the same world coordinates as the maps' MSB files. Health is `ChrIns+2D4/2D8`.
- **Camera:** `[[[0137D6DC]+3C]+60]`. Its yaw is at +144, with 0 facing +Z.
  - The game rebuilds the yaw every frame, so L3 turns the camera by feeding the right stick.
  - That goes through a hook on the game's import of `XInputGetState`, until the camera is within 5 degrees.
  - It measures which way the stick turns the camera the first time, and keeps that as `TurnSign`.
- **Event flags:** base `[[0137D7D4]]`. The ID's digits pick the group, area, section and bit (as DS-Gadget does).
- **Last rested bonfire:** `[013784A0]+B04`, a warp ID (the bonfire's entity ID + 1000).
- **Characters:** the list at `[0137DC70]+4 … +8`.
  - +6C is the model, +74 the team (6 is an enemy, 7 a boss), +208 the map entity ID.
  - The controller is at +28. Its +2C points to the ActionCtrl, whose +60 is the current action; an attack is 3000–3999.
- **Boss:** the game's health bar (`FrpgMenuDlgBossGauge`) gives the boss's name. The character is the team-7 one with that name (message category 18).
- **Attack tone:** attacks from bosses and enemies over 1,200 HP get the low tone; all others get the high tone. That's a rule of thumb: the mod doesn't read the attack's actual parry window yet.
- **Nav mesh:**
  - **Source:** all 745 navmesh pieces of all 17 maps, built from the `.nvm` files in `map\*\*.nvmbnd.dcx` and placed by their MSB parts.
  - **Joins:** where two pieces' open edges lie on each other, they are joined. That makes 80,547 cells; the whole connected world is one piece, and the Asylum another.
  - **Routes:** A* runs over the cells, then the path is pulled tight through the shared edges, ported from RE5 Access.
- **Archives:** `tools\dvdbnd.py` reads the game's `dvdbndN.bdt` archives directly, with no unpacking. It uses the BHD5 path hash (×37, lowercase), DCX and BND3. `msb.py`, `fmg.py` and `params.py` read the maps, message tables and ItemLotParam.

## The beacon simulator

`tools\sim\sim.cmd` builds and runs `tools\sim\sim.exe`. A virtual player walks the whole game on the nav mesh, following the beacons exactly as the mod plans and places them: `src\nav.inc` is compiled in unchanged. It writes `tools\sim\report.txt`, with each sticking point once per place and the legs that meet it. Set `SIMLEG` to part of a leg's name to print that leg's route and what stopped the walker.

- **Legs:**
  - every ladder, up and down;
  - every main-quest step from the step before (after the Lordvessel, from the bonfire the guide says to warp to);
  - every sub-objective from the nearest bonfire;
  - every locked door's key from its door.
- **The walker:**
  - moves 0.25 m at a time toward the next beacon and stays on the mesh;
  - slides along walls as the character does;
  - can't step up more than 0.6 m off a ladder;
  - climbs ladders, rides elevators and falls off edges;
  - counts beacons reached as the mod does.
- **What it reports:**
  - getting stuck or walled off;
  - falls without a Drop label;
  - beacons off the floor;
  - routes that can't reach their target, and what they'd have to climb;
  - walls it rubs against;
  - unjoined mesh seams;
  - costly or upright cells used;
  - long detours;
  - elevators ridden and warps.

**Run of 8 November 2026** (91 legs, 18 km):

| | First run | Now |
| --- | --- | --- |
| Legs with no sticking point | 10 | 36 |
| Sticking points | 978 | 242 |
| On the main quest | 455 | 39 |
| Main-quest legs where the walker gives up | many | 0 |
| Walked | 38.9 km | 18.2 km |

What the run found and what changed:
- **Corners cut into walls:** the most common cause of being stuck. Beacons counted as reached 1.4 m early, so you turned toward the next one through the door frame. Fixed: the guide waits for a clear line.
- **Floating beacons:** beacons between corners were 2–6 m above or below the floor on stairs, never reached. Fixed: they're put on the floor.
- **Ladders taken for walls,** in the Asylum, the Parish bell tower and Blighttown, so routes walked hundreds of metres around them. Fixed.
- **Elevators** were walls to routes, or a shaft the beacons pointed up with nothing said. Fixed: 15 elevators, labelled and spoken.
- **Routes climbing sheer walls** (up drops that only go down). Fixed: one-way.
- **No warping:** after the Lordvessel, routes walked across the world. Fixed: the warp hint.
- **Sen's Fortress to Anor Londo** is a scripted flight. The step now says so: after the Iron Golem, stay on the roof and the batwing demons carry you.

Still found (see `report.txt`), needing a look in the game:
- **The second bell back to Sen's Fortress:** there's no way on foot on the mesh from Quelaag's bell back up. The guide says so, and that a Homeward Bone returns you to your last bonfire.
- **Ledges:** 3 spots on the main quest where the walker is walled off by a ledge about 1 m high: Darkroot Garden near the Grass Crest Shield, New Londo, and the Tomb of the Giants.
- **Seams:** about 7 places where two mesh pieces meet without being joined (the Parish roof's fog door is one). Walking works, but routes can't cross there.
- **Main-quest steps after Anor Londo** are a single step per Lord Soul ("Go through the Duke's Archives and the Crystal Cave…"). The Archives' capture and prison escape, New Londo's draining, and the Catacombs' and Tomb's darkness aren't steps yet. Routes reach the bosses, but nothing explains those events.
- **Sub-objectives:** the Moonlight Butterfly's tower (route falls 9–12 m off the Darkroot tower), the Painted World's Ring of Sacrifice, the Key to New Londo Ruins and the Red Tearstone Ring get stuck in the walker. Other ladders without a game flag may be the cause.

## Tested in play (8 November 2026, with sean, Northern Undead Asylum)

These were tested with your controller, and with the mod's virtual controller in follow mode:
- **The route out of the cell:** key, door, corridor, ladder, courtyard bonfire (lit), the hall doors, the escape from the Asylum Demon, the second bonfire.
- **Death:** dying and getting back on track.
- **L3:** turning to beacons, within 1–5 degrees.
- **The scanner:** every category, and picking a bonfire, an objective and an enemy as the target.
- **Spoken:** labels, "Blocked" with the prompt, and the boss's name from its health bar.

## Not done yet, or not tested

- **Not tested in play:**
  - **Later steps:** everything after the second Asylum bonfire. The steps are placed from the game's data and their routes check out on the nav mesh, but nobody has walked them.
  - **Boss features:** the boss health callouts, the R3 boss announcement and L3 facing the boss.
- **Attack tones:** they don't know real parry windows; that needs each enemy's animation event data (TAE).
- **Routes:**
  - The warp hint picks the bonfire with the shortest route on foot. It doesn't know which bonfires you've lit, or which ones the game lets you warp to.
  - Only the 9 doors that need a key are known ahead. Any other door (one that opens from the other side only) is avoided once it has refused you.
- **Not tested in play yet:** the locked-door detour to the key and numpad 1's infinite health.
- **Names:**
  - People are "Person, you can talk", except bosses and a few named characters.
  - The bonfire menu is read as one line, not as a list.
- **Not covered at all:** in-game menus (inventory, equipment, level up, shops), the name entry, and the Load Game list.

**Log:** `%LOCALAPPDATA%\Dark Souls Access\dsaccess.log`. The two previous sessions are kept as
`dsaccess-previous.log` and `dsaccess-previous2.log`. Every spoken line is logged as `SPOKEN`, and a crash
is logged as `CRASH`.

## What it reads (checked in the running game)

| Screen | What you hear |
| --- | --- |
| Startup notice | "This game uses an autosave function… OK" |
| Title | "Press start button" |
| Main menu | "Main menu", then each item as you move: NEW GAME, LOAD GAME (only with a save), PC settings, Key settings, Quit Dark Souls, Steam |
| PC settings | "PC settings", then each row with its value ("Anti-Aliasing, ON"). Changing a value with left/right reads the new value. The help line ("Please adjust PC settings") follows. |
| Key settings | "Key settings", the tab name ("Movement"), then each row with its key ("Run (forward), W"), plus OK and Initialize |
| Brightness (new game) | The instructions, then "Brightness, 5"; left/right reads the new number |
| Options (new game) | Every row with its value or slider number ("Voice, 7"), from X Axis to Join leaderboard, plus OK and Initialize |
| Create character | "Create character", then each row with the help line ("Class", "Select class"). Heard in testing: Name (or "blank"), Sex, Class, Color. Gift, Physique, Face, Hair, Customize and ACCEPT use the same lookup but weren't listened to one by one. |
| Choice lists (Sex, Class, …) | Each choice and its description ("Knight. Low-ranking knight. High HP, solid armor. Not easily toppled.") |
| Message boxes | The message, then the button ("Cancel character creation and return to title screen?, CANCEL") |

When a list or message box closes, the screen underneath reads its current item again.

## Menus: not done yet

- **Entering a name.** Opening the Name row hasn't been tried, so it's unknown what the name entry looks like or whether it's read.
- **Character stats.** The level and attribute panel in character creation (Vitality 11, …) isn't read, and the chosen Sex/Class values next to the labels are read only if the game shows them.
- **The Load Game list** isn't read yet: it's a different dialog, `FrpgMenuDlgProfileSelect`.
- **Key settings tabs.** The first tab's name is read. Switching tabs hasn't been tested, and rebinding a key wasn't tried.
- **Rows that are off.** "Frequency" in PC settings is greyed out but is read like any other row.
- **In-game menus.** The inventory, equipment, level-up, shop and bonfire menus aren't read yet; the play features are covered above.
- **Other game builds.** Only `DARKSOULS.exe` 1.0.2.0 (build time stamp 557F2FD0) is supported. On any other build the mod logs "Unknown DARKSOULS.exe build" and reads nothing. The DSFix `dinput8.dll` can't be installed alongside this mod, because both use that file name.

## How it works

The game's menus are FromSoftware's EzMenu dialogs; RTTI names the classes (`FrpgMenuDlgTitle`,
`FrpgMenuDlgPcOption`, …). All addresses below are for 1.0.2.0.

- **One hook.** Every frame the game calls `EzMenuDialog::Update(float)` at `00784380` once for each open
  dialog, derived classes included. The mod detours its first seven bytes (`fld [esp+4]; sub esp,18h`), so it
  sees every open dialog on the game's own thread. A dialog counts as open while it keeps being updated.
  Readers wait 150 ms after a dialog appears, because a few dialogs get a single update while hidden.
- **Dialog contents.** A dialog holds a vector of `EzMenuDlgObj` pointers (dialog+0C array, +10 count). Each
  object's shape is at +14. Text shapes are `CMenuSystemText` (vtable `0110677C`, text pointer at +30, FMG
  category at +34, message id at +38) or `TMenuDynamicText<N>` (string buffer pointer at +34). Both keep an
  int16 rectangle at +8 and a colour at +18. A dialog's own rectangle is four floats at +78.
- **Tags.** Menu text contains tags like `<?pcenvValue01?>` that the game fills in when it draws.
  `MsgTagManImp` (pointer at `0137D8B8`) holds name/value pairs in 1Ch-byte entries from +4. Tags like
  `<?sysmsg@1?>` refer to the FMG message tables. `MsgMan` (pointer at `013785DC`) keeps one FMG per
  category at +4+category*4, and `sysmsg` is category 92.
- **Selection.** Each dialog class keeps its cursor in its own field. `src\readers.inc` lists each class with
  its cursor field and how to find its labels: by child index, or by FMG message id across all open dialogs
  (character creation keeps its labels in a nested dialog). The value is the text on the label's row to its
  right. The game Options screen's cursor field isn't known, so for it the mod uses the rectangle of the
  `FrpgMenuDlgCursor` highlight (+78) and picks the label under it.

| Class | Cursor | Notes |
| --- | --- | --- |
| `FrpgMenuDlgTitle` | +100 (2–7) | +10C is 0 while PRESS START BUTTON shows; labels are children 19–24 |
| `FrpgMenuDlgPcOption` | +130 (0–6) | labels are children 10–16 |
| `FrpgMenuDlgKeyOption` | +F4 (0–9 rows, 10 OK, 11 Initialize) | labels are children 14+; child 13 is the tab name |
| `FrpgMenuDlgDispOption` | +10C (0–2) | brightness value at +F4 |
| `FrpgMenuDlgEnvOption` | not known | highlight rectangle |
| `FrpgMenuDlgCharacterSeat` | +100 (0 Name … 7 Color, 8 Customize, 9 ACCEPT) | labels found by FMG id |
| `FrpgMenuDlgSelectSeat` | +100 (row 0–9) | labels are children 35–44; child 45 is the description |
| `FrpgMenuDlgGeneral` (message box) | +130 (0 left, 1 right) | child 4 is the message; the buttons are children 5 and 6 |

### Adding a menu

Set `Debug=1`, open the menu and move the cursor. The log then shows:

- `OPEN` when a dialog appears.
- `DUMP` with every text child: index, rectangle, message id, and the raw text before tags are filled in.
- `DIFF` for each small integer field that changes in a dialog's first 800h bytes.

The field that follows your cursor moves is the selection. Add a line for the class to `src\readers.inc`.

`tools\` holds the Python scripts used to read the running game from outside: `mem.py` (memory search, dumps, snapshots, RTTI names),
`dlg.py` (a dialog's children), `dsdis.py` (disassembly with capstone), `strings.py`, and `hwbp.py` (hardware
breakpoints; see the warning at its top: the game crashed after one execute-breakpoint run).

## Notes for testing

- In menus, **Enter** confirms and **Backspace** goes back. Arrow keys move.
- Quick key taps can be missed; a key held for about 0.15 s registers.
- To see which executable Steam launched, check `C:\Program Files (x86)\Steam\logs\console_log.txt` ("Game process added").
- Bringing the game forward with a "launch application" call starts a second copy, which exits at once. That second copy still rotates the mod's log, so the current log is lost.
