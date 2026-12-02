# Pseudo Scaler 86

A PC engine for 1980s pseudo-3D arcade driving games, with layered stereo 3D.

*(Formerly "Vanishing Point"; renamed because a Dreamcast game and an engine already use that name.)*

Games: from Taito's Z system **Chase H.Q.** (1988), **S.C.I. - Special
Criminal Investigation** (1989), **Continental Circus** (1987), **Enforce**
(1988), **Night Striker** (1989), **Aqua Jack** (1990), **Double Axle**
(1991) and **Racing Beat** (1991); **Top Speed / Full Throttle** (Taito,
1987); and from Tatsumi the three-screen **Buggy Boy** (1985) and **TX-1**
(1983), shown as one 768x240 panorama like MAME does, plus the one-screen
**Buggy Boy Junior** (1986); Konami's **WEC Le Mans 24** (1986) and
**Hot Chase** (1988); and from Namco **Pole Position** (1982), **Pole
Position II** (1983), **Final Lap** (1987), **Final Lap 2** (1990) and **Final Lap 3** (1992); and
Sega's System 32 games **Rad Mobile** (1990), **F1 Exhaust Note** (1991), **Rad Rally** (1991), **F1 Super Lap** (1993) and Capcom's **Slip Stream** (1995).
The first game is Chase H.Q. It runs in *hybrid* mode: the
original 68000 programs execute on embedded CPU cores, while all of the Taito Z
video hardware (tilemaps, road generator, zooming sprites, palette) is
reimplemented natively. Owning the renderer is what makes higher internal
resolution and per-element stereo depth possible. Game routines will be
replaced with native C++ step by step (see `docs/ARCHITECTURE.md`).

You need your own ROMs, from MAME (tested with 0.139u1 sets; any version
with the same CRCs works):

| Game | ROM zip |
|---|---|
| Chase H.Q. (World) | `chasehq.zip` |
| Continental Circus (World) | `contcirc.zip` |
| Night Striker (World) | `nightstr.zip` |
| Top Speed (World) | `topspeed.zip` |
| Full Throttle (Japan) | `fullthrl.zip` plus `topspeed.zip` (its parent set) |
| Buggy Boy (3 screens) | `buggyboy.zip` |
| Buggy Boy Junior (1 screen) | `buggyboyjr.zip` (shared chips may come from `buggyboy.zip`) |
| TX-1 (3 screens) | any of `tx1.zip`, `tx1jc.zip`, `tx1jb.zip`, `tx1a.zip` (see below) |
| Special Criminal Investigation (World) | `sci.zip` |
| Enforce (Japan) | `enforce.zip` |
| Aqua Jack (World) | `aquajack.zip` (Taito's 1990 game, not Namco's *Aqua Jet*) |
| Double Axle (US) | `dblaxle.zip` |
| Racing Beat (World) | `racingb.zip` |
| WEC Le Mans 24 (v2.01 or v2.00) | `wecleman.zip` (or `weclemana.zip`) |
| Hot Chase (set 1) | `hotchase.zip` |
| Pole Position (Japan) | `polepos.zip` (MAME's `poleposj` set; current MAME also calls it `poleposj.zip`) |
| Pole Position II (Atari) | `polepos2a.zip` |
| Final Lap (Rev E) | `finallap.zip` |
| Final Lap 2 | `finalap2.zip` |
| Final Lap 3 (World, Rev C) | `finalap3.zip` |
| F1 Exhaust Note (World, Rev A) | `f1en.zip` |
| F1 Super Lap (World) | `f1lap.zip` |
| Rad Mobile (World) | `radm.zip` |
| Rad Rally (World) | `radr.zip` plus `radm.zip` (shared sound chips) |
| Slip Stream (Brazil 950515) | `slipstrm.zip` |

Pole Position's custom chips (51XX, 52XX, 53XX, 54XX) run their own
firmware. The zips above include it; if a set from another MAME version
lacks the `5xxx.bin` files, put any other Pole Position zip (or MAME's
`namco51.zip` etc.) in the same folder and they are picked up from there.

TX-1 sets were renamed over the years, so the engine pools every TX-1 zip in
the folder and picks the most complete board by CRC:

- MAME 0.139's `tx1.zip` is the Tatsumi rev. C board **without** two object
  chips (`tx1_18b.ic258`, `tx1_19b.ic281`), which were only dumped later.
  On its own, cars, trees and signs come out white or see-through.
- Current MAME has those chips in `tx1jc.zip` (rev. C) and `tx1jb.zip`
  (rev. B). Adding either next to the old `tx1.zip` gives the complete
  Tatsumi version (a split clone zip takes its shared chips from there).
- Current MAME's `tx1.zip` (MAME 0.139: `tx1a.zip`) is the complete
  Atari/Namco/Taito licence version and works on its own.

Put them in the `roms` folder. With more than one game there, a game picker
appears at start (Up/Down or the D-pad, Enter or A); F4 or "Back to game
selection" in the settings menu goes back to it from a game.

## Status (milestone 2)

| | |
|---|---|
| Boot, attract mode, coin-up, Nancy's briefing, stage 1 driving | working |
| TC0100SCN tilemaps, TC0150ROD road, 16x16 zoom sprites, TC0110PCR palette | working, pixel logic follows MAME |
| **Sound**: Z80 sound CPU, YM2610 FM + SSG + ADPCM (ymfm), front/rear pan | working; passes the game's "SOUND CPU OK" check |
| **Stereo depth from the game's own world Z** (97-99 % of sprites) | working; remaining sprites use their scale |
| **Save states** (F5 / F7), bit-exact for video and audio | working |
| Render scale 1-8x, two eyes rendered in parallel | working |
| Stereo 3D: half SBS, cross-eye, half TAB, full SBS, anaglyph | working |
| Keyboard and gamepad (analogue steering, triggers) | working |
| Windows (64-bit) and Linux builds | built; Windows build not yet run on Windows |
| Tatsumi boards (Buggy Boy, Buggy Boy Junior, TX-1): two 8086s, SN74S516 maths unit, road and object hardware, Z80 + YM2149/AY + engine sound | working |
| Multi-screen games as one wide picture (window shaped to fit) | working |
| More Taito Z: S.C.I., Enforce, Aqua Jack; TC0480SCP backgrounds for Double Axle and Racing Beat | working (see notes below) |
| Konami WEC Le Mans 24: two 68000s, blitter, road, zoomed sprites with shadows, cloud fades; Z80 + YM2151 + K007232 | working |
| Konami Hot Chase: the same board with two K051316 rotate / zoom layers; 6809 + three K007232 sound | working |
| Namco Pole Position / Pole Position II: Z80 + two Z8002s, the four custom MB88 MCUs on their own firmware, road, zoomed sprites; WSG, engine, 54XX noise and 52XX speech | working |
| Sega System 32: F1 Exhaust Note on two linked boards; F1 Super Lap, Rad Mobile, Rad Rally, Slip Stream on one (V60 + Z80, YM3438 x2, RF5C68, tilemaps, sprites, mixer) | working (first version, see notes) |
| Namco System 2 Final Lap / Final Lap 2 / Final Lap 3: two 68000s, C65 I/O MCU (HD63705), C123 tilemaps, C45 road, zoomed sprites, raster split; 6809 + YM2151 + C140 | working |
| Native C++ replacement of game routines | next (milestone 3) |

## Running

```
ps86 [path/to/chasehq.zip] [--stereo N] [--scale N] [--fullscreen | --windowed]
```

Without a path it looks in `roms/` and shows the game picker if it finds
more than one game. `--game contcirc` (or a zip path) starts a game directly. It starts fullscreen with the mouse pointer hidden; F11 or Alt+Enter switches to a window (the choice is remembered), or start with `--windowed`. Settings are saved to `ps86.ini` on exit (a `vpoint.ini` from the Vanishing Point versions is read once if there is no `ps86.ini` yet).

| Key | |
|---|---|
| Left / Right | steer (analogue ramp) |
| Up or Z / Down or X | accelerate / brake |
| Space | gear lever (low / high) |
| Left Shift or C | turbo |
| 5, 6 / 1 / 9 | coin 1, coin 2 / start / service coin |
| F2 (hold) | test switch |
| F12 / Shift+F12 | cycle stereo mode / cycle 3D depth |
| Page Up / Page Down (or keypad + / -) | 3D depth +5 / -5 (hold to keep stepping) |
| Home / End | HUD further into the screen / nearer (10 % steps) |
| Insert / Delete | 3D pop-out +25 % / -25 % |
| F10 | cycle 3D pop-out |
| F8 | cycle render scale: auto, 1-4 |
| F11 or Alt+Enter | fullscreen / window |
| F9 | screenshot (`ps86_NNN.png`, both eyes in 3D) |
| M / - / = | mute / volume down / volume up |
| F5 / F7 / F6 | save state / load state / next slot (0-9, files in `states/`) |
| Esc or Tab | settings menu |
| F3 / P | reset / pause |
| F4 | back to the game picker |

### Settings menu

Esc or Tab on the keyboard, or the gamepad's Guide button (or Back and Start
together, if the system takes Guide) opens a menu over the game, which
pauses. Up/Down (arrows, D-pad or left stick) pick a line, Left/Right change
it, Enter / A runs an action, Esc / B closes the menu. It covers everything
the hotkeys do: 3D mode, depth, HUD depth, pop-out, resetting this game's 3D
settings, render scale, fullscreen, volume, mute, gear, save / load state
and slot, reset, back to the game selection, and quit. In 3D modes it is
drawn into both eyes at the HUD's depth, so it can be used with a headset on.

Buggy Boy / TX-1: there is no start button; insert a coin and press the
accelerator (Buggy Boy: steer to pick a course first). The gear lever is
Space or B as usual. Their wheel and pedals are optical counters; the
engine turns the stick and triggers into the same counts, with full stick
deflection mapped to the game's own full lock.

Night Striker, Enforce, Aqua Jack: arrows or the left stick move; Z, Left
Ctrl, Space, A or RT fire; X, Left Alt, X or LT is the second button (Enforce:
gatling gun, laser on the first). Aqua Jack has a third button on Left Shift
or C, B or Y. `invert_y = 1` in `[input]` makes Night Striker
pull-back-to-climb.

S.C.I.: the gun is Left Ctrl or V, or X on a pad; turbo as usual. Double Axle
uses turbo for nitro, Racing Beat for pit in.

Continental Circus: the smoke after the first collision and the explosion
after the second come out of the screen: smoke puffs drift towards you, the
fireball swells from the car and the wreckage (tyre, wing) flies at you,
further out than the pop-out limit for scenery (up to three times it).

Notes on the new Taito Z games, which follow MAME and keep its known
imperfections: S.C.I. and Racing Beat update their sprites every other
frame, as MAME shows them; Aqua Jack's first stage is orange where it is
probably meant to be blue (MAME too); Double Axle's road sometimes leaves a
ghost line, and Racing Beat's link-up (LAN) board is not emulated, so it
runs as a single cabinet. For 3D, Racing Beat's road and Aqua Jack's water
are tilemaps rather than the road chip: the depth of each line comes from
the road layer's row zoom (Racing Beat) or from where objects stand on the
water (Aqua Jack).

WEC Le Mans 24: the gear lever is the usual gear control (low / high); the
cabinet's vibration motor drives the wheel rumble. In 3D every road line
gets its depth from the road graphics row it shows (each row is a
pre-drawn perspective strip), and sprites from their sort key, which is
the game's own nearness value, so overhead gantries and banners sit with
the posts that carry them.

Hot Chase runs on the same board with Konami's 051316 rotate / zoom chips
for the background and the HUD, and a 6809 sound CPU (a new core in
`src/core/m6809.*`). Its sprites carry no depth value, so they go by where
they meet the road; things in the air, like the helicopters, by their
drawn size. The HUD's windscreen cracks sit at HUD depth. MAME notes that
its music can stutter and some samples play a little low; this follows
MAME, so expect the same.

Pole Position and Pole Position II: the gear lever is the game's
low / high shifter; the speech ("Prepare to qualify") comes from the 52XX
chip's own samples. The road gets its depth from each line's perspective
(its distance from the horizon), sprites from the road line they stand on.

Final Lap, Final Lap 2 and Final Lap 3: there is no start button on these cabinets;
insert a coin and press the accelerator (the start key / button also
works). The gear lever is low / high as usual. The screen is split by the
game: the top strip (mirrors, course map, timers) is kept flat at the HUD
depth and only the race view below it gets 3D. Each road line's depth comes
from the C45 road chip's zoom for that line. The sprite zoom table chip on
this board was never dumped (MAME borrows one from another game and marks it
bad); the engine builds the table itself, so sprites may be a pixel off in
height compared with the real machine. Final Lap 3's zip does include
that chip (`04544191.6r`): it is used for Final Lap 3, and for Final Lap 1
and 2 too when `finalap3.zip` is in the same folder. Current MAME runs
Final Lap 3 with Namco's later C68 I/O chip, whose ROM is not in the zip;
the engine uses the C65 and its external ROM (`sys2c65c.bin`, in the zip)
instead, as earlier MAME versions did. Final Lap 2 starts with the
default operator settings MAME ships (`finalap2.nv`, inside the zip).

F1 Exhaust Note: the real cabinet is a linked twin, so both System 32
boards run (the second seat is left empty; its "PLEASE WAIT" countdown for
a second player is part of the game). Press start after a coin, pick
automatic or manual on the transmission screen with the wheel and start.
In manual, the turbo button or moving the gear lever to high shifts up,
moving the lever back to low shifts down. The road is made of sprite
strips; their zoom gives the horizon and each line's depth, roadside
objects stand where they meet the ground, and the mirror strip and the
dashboard stay flat. This module draws at native resolution and scales up
(no high-resolution rendering yet). MAME notes the attract-mode scrolling
text is jumpy; the same happens here.

F1 Super Lap, Rad Mobile, Rad Rally and Slip Stream run on a single System
32 board. Their link boards (for linked cabinets) report "no link", so they
play as stand-alone machines. Rad Mobile needs two credits to start by
default. In F1 Super Lap the turbo button is the OVERTAKE button and the
gear lever shifts like F1 Exhaust Note; in Rad Mobile the turbo button is
the headlights; Rad Rally and Slip Stream use the gear lever as low / high.
Depth works as for F1 Exhaust Note (sprite road strips for Rad Mobile and
Rad Rally, a ground tilemap plus sprites for F1 Super Lap and Slip Stream);
the mirrors and dashboards stay at HUD depth.

Gamepad: left stick steers, RT accelerates, LT brakes, A turbo, B gear,
Back coin, Start start, D-pad up/down 3D depth (steps of 5), D-pad
left/right HUD depth, LB / RB 3D pop-out, Guide (or Back + Start) the
settings menu.
The D-pad and Page Up/Down are meant for tuning with a VR headset on.

### Steering wheels and force feedback

A steering wheel is picked up automatically when it is plugged in (SDL
recognises most Logitech, Thrustmaster, Fanatec, Moza and similar wheels;
`device` in `[wheel]` picks one by name). Keyboard and gamepad keep working
alongside it. **Settings menu > Wheel & force feedback...** has everything:

- **Axes**: steering, accelerator, brake. Press Enter on a line and turn the
  wheel / press the pedal to detect it (this also learns which end of the
  pedal travel is "released"); Left/Right step through axis numbers. The
  live position is shown next to each, in %. "Pedals on one axis" for
  wheels that combine them.
- **Steering**: wheel rotation (set it to what the wheel's driver uses,
  usually 900 deg), steering lock (how many degrees of your wheel, lock to
  lock, give the game's full lock; 270 is about right for these cabinets),
  steering sensitivity, centre softness (non-linear response: gentler
  around the centre), dead zone, and a pedal curve.
- **Buttons**: gear toggle, low gear, high gear (paddles or an H-shifter),
  turbo / nitro, fire, fire 2, coin, start, menu. Enter, then press the
  button; Left clears it. With the menu open the wheel's D-pad moves and
  start / fire selects (any button if none are assigned), which also works
  in the game picker.
- **Force feedback**: on/off, overall strength, centring spring (it
  stiffens with speed), damper, road pull in bends, rumble (off the road,
  crashes), engine vibration, minimum force (lifts small forces over the
  dead spot of gear-driven wheels), reverse force direction, and a test
  that pulls left then right (if it goes the wrong way, turn on "reverse"),
  a rumble test, and "Force feedback device" showing whether one was found.

The forces come from the game itself: its speed is read from the game's
RAM (the speedometer value, found for each game), and the bend ahead and
where the car is across the road are worked out from the road as drawn.
Bends pull the wheel towards the outside, leaving the road rumbles, and a
sudden loss of speed (a crash) gives a jolt. Forces only run while you are
playing (steering or using a pedal in the last 30 seconds), so attract mode
leaves the wheel alone; the spring stays on. Night Striker, Enforce and Aqua
Jack get the spring and damper only. Wheels with constant force but no
spring / damper effects get them in software. A gamepad gets the rumble on
its motors. (Developed without a physical wheel to hand: the effects follow
SDL's haptic API, but force levels may need tuning on your wheel.)

On Windows some wheels (the Logitech G920 among them) are also offered as
Xbox controllers, which have no force feedback. When the wheel comes in that
way the program switches joystick input over to DirectInput, where the
force feedback is (`directinput` in `[wheel]`: 0 never, 1 when needed, the
default, 2 always). While it is switched, Xbox pads are read through
DirectInput too and lose their rumble.

Logitech G920 / G923 with G HUB: SDL 2.30 lost force feedback on these
wheels (SDL issue #12947). The build patches SDL to skip the extra,
input-less DirectInput entries G HUB creates, which brings it back
(`cmake/patch_sdl.cmake`).

If the wheel steers but has no force feedback:
- "Force feedback device: not found" means Windows offers no force
  feedback for it. Logitech G920 / G923 / G29 need Logitech G HUB
  installed (the G920 only switches into its force-feedback PC mode with
  it); Thrustmaster and Fanatec wheels need their own drivers. Replug the
  wheel or restart the program after installing.
- In G HUB, check the wheel's "Force feedback" strength is not 0 and
  no game profile overrides it.
- "error, see ps86.log": the driver refused an effect. `ps86.log` (next to
  ps86.exe, rewritten every run) lists the force feedback devices found and
  the exact error; send it along when reporting a problem.

### Picture quality

Each eye is rendered at a whole multiple of the arcade resolution ("render
scale"; `auto` picks the smallest one that is at least as big as the eye on
screen) and then resampled on the CPU to exactly the size it fills, so the
graphics card only copies pixels. The resampler averages the pixels under
each screen pixel: shrinking stays sharp without shimmer, enlarging keeps
hard pixel edges and only blends the edge pixel. Menu and message text is
drawn on whole screen pixels. `smooth = 0` in `[video]` uses plain
nearest-neighbour instead. The three-screen games are 768 pixels wide, so
in half side-by-side on a 1920-pixel display each eye gets only 960 pixels
across: full side-by-side gives them twice the detail if your player
supports it.

### Stereo modes (`[stereo] mode` in `ps86.ini`, or F12)

| Mode | Output | Use with |
|---|---|---|
| 0 | off | normal 2D |
| 1 | half side-by-side | 3D TVs and monitors, VR desktop/cinema apps in SBS mode |
| 2 | cross-eye (swapped, full aspect) | free viewing |
| 3 | half top-and-bottom | 3D TVs that prefer TAB |
| 4 | full side-by-side | VR players / 3D players taking full-width SBS |
| 5 | anaglyph red/cyan | glasses |

Depth, HUD depth and pop-out are remembered per game (`[game.<id>]` sections
in `ps86.ini`); the `[stereo]` values are the starting point for a game you
have not tuned yet. The 3D mode is shared.

`depth` (0-50, default 28) is the separation of infinity in native pixels.
The comfortable value depends on how big the screen looks: 28 with `hud = 60`
suits a medium-sized screen in a VR desktop app; a very large virtual
screen needs less. `popout` (0-200, default 25)
limits how far objects nearer than your car come out of the screen. `hud`
(0-100, default 60) places the HUD that far (in %) from the screen plane
towards infinity. The depth model matches CannonBall DX: your car sits on the
screen plane, the road and scenery recede, the sky is at infinity. Unlike
OutRun's plain sky, Chase H.Q. has textured clouds directly behind the HUD,
so with the HUD on the screen plane (`hud = 0`, as in DX) the eyes have to
jump between very different depths when looking up; moving the HUD back
reduces that jump. Screens without a road (title, map, briefing) are shown
flat, and 3D eases in over about a second whenever it starts. Changing a
setting with a hotkey (or the gear) shows it in the lower right for a couple
of seconds, at the HUD's depth.

## VR: PC VR and Meta Quest

Two VR versions run the same games in a headset, each eye seeing its own
picture of the game (with the layered depth) on a big virtual screen:

- **`ps86-vr.exe`** (Windows, in the same folder as `ps86.exe`): a native
  PC VR program for any OpenXR runtime: Virtual Desktop (pick VDXR or
  SteamVR as its OpenXR runtime), Meta Quest Link / Air Link, SteamVR. It
  also reads a steering wheel (with force feedback), a gamepad and the
  keyboard, and shares `ps86.ini` and the `roms` folder with `ps86.exe`.
  A small window on the desktop mirrors the left eye.
- **`pseudo-scaler-86-<version>-quest.apk`**: a standalone Quest app
  (Quest 2, Pro, 3, 3S). Install it with SideQuest or the Meta Quest
  Developer Hub (the headset must be in developer mode). On first start it
  asks for "all files access": allow it, then copy your ROM zips into
  `PseudoScaler86/roms` on the headset's storage (connect it to the PC by
  USB; the folder is made on first start). Without that permission the app
  uses `Android/data/com.morgevr.pseudoscaler86/files/roms` instead, which
  Android deletes when the app is uninstalled. Settings and save states go
  next to the `roms` folder.

The game list opens first. Thumbstick up / down and A (or the right
trigger) pick a game; the **left menu button** opens the settings menu in a
game, B goes back.

| VR controllers | Driving games |
|---|---|
| Both controllers | steering wheel: hold them like the two sides of a wheel and turn |
| Right / left trigger | accelerator / brake (analogue) |
| Right grip / left grip | gear up (high) / gear down (low), like paddles |
| B | gear toggle |
| A | turbo (nitro, Rad Mobile's lights, F1 Super Lap's overtake...) |
| X / Y | coin / start |
| Left menu button | settings menu |

Flight games (Night Striker, Aqua Jack) fly with the thumbstick of the
steering hand; the right trigger fires, the left trigger is the second
button, A / B the third.

**Controls & screen** in the menu sets the steering: two-hand wheel (lock to
lock, 270 degrees by default, followed through full turns), one-hand tilt
(roll one controller, the steering hand is selectable) or the thumbstick;
smoothing, dead zone, a live readout of the wheel angle and "straighten
wheel" to make the current hand position straight ahead. If one controller
loses tracking, steering falls back to tilting the other. Vibration strength
(road edges, crashes, a light engine buzz), the screen's width, distance and
height, and recentring are there too. The main menu has 3D depth (100 % puts
the far background at true infinity on the virtual screen), HUD depth,
pop-out, render scale, volume, gear, save / load state, reset and back to
the game list. The headset's own recentre (hold the Meta button) also
recentres the screen.

## Building

Requires CMake 3.16+ and a C++20 compiler. SDL2 is used if installed,
otherwise downloaded and built automatically.

```
cmake -S . -B build
cmake --build build --config Release
```

Windows with Visual Studio: open the folder in VS 2022 (CMake project), or
use the commands above from a Developer prompt. Cross-compiling for Windows
from Linux with llvm-mingw:

```
cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DMINGW_ROOT=/path/to/llvm-mingw
cmake --build build-win
```

The VR versions are built by GitHub Actions (`.github/workflows/build.yml`):
the Windows zip (with `ps86-vr.exe`) cross-compiled with llvm-mingw, and the
Quest APK with Gradle, the Android NDK and the Khronos OpenXR loader. A
push to the `release` branch publishes both as a release named by the
`RELEASE` file. To build the APK yourself: Android
Studio or `gradle -p android assembleRelease` with NDK 27.2 installed.
`vr_sim` (built with the tests) drives the VR core without a headset and
saves the eye pictures, for checking menus and steering.

### Headless runner (testing)

`ps86-headless` runs the game without a window, scripts inputs by frame
number and writes PNG frames, which is how the engine is verified:

```
ps86-headless --rom chasehq.zip --frames 3000 --dump 300 --out frames \
    --coin 600 --start 700 --accel 900-3000 --steer -0.6@1500-1600 \
    --stereo 4 --scale 2
```

`--fb-log N` prints the force feedback signals (speed, bend, position on
the road) every N frames; `--ram-trace file` saves the game's work RAM
every frame, for finding variables. `--sprites N` prints the sprite list (with each sprite's world depth) at
frame N; `--bench` renders every frame without writing files; `--wav file`
records the audio; `--save-at N file` and `--load file N` test save states.

`ctest` in the build directory runs the regression tests (currently a
YM2610 pitch test through the full Z80 sound board; no ROMs needed).

## Layout

| Path | |
|---|---|
| `src/core` | ROM loading (zip, CRC matching, MAME-style interleaving), graphics decoding, 68000 CPU wrapper with hooks, 8086 CPU core |
| `src/video` | canvas, image/PNG, stereo depth model and eye packing |
| `src/machines/taitoz` | Taito Z chips: TC0100SCN, TC0480SCP, TC0150ROD, TC0110PCR, TC0140SYT, I/O |
| `src/machines/topspeed` | Top Speed: PC080SN tilemaps, sound board |
| `src/machines/tatsumi` | Tatsumi: maths unit (SN74S516 + sequencer), Buggy Boy and TX-1 video, sound boards |
| `src/games` | game modules (`chasehq.cpp`, `taitoz_ext.cpp` for S.C.I. / Enforce / Aqua Jack / Double Axle / Racing Beat, `wecleman.cpp`, ...) and the registry |
| `src/machines/konami` | WEC Le Mans sound board (Z80, YM2151, K007232, K007452), Hot Chase sound board (6809, 3x K007232), K051316 |
| `src/machines/sega` | Sega System 32 video (tilemaps, sprites, mixer) and sound board (Z80, YM3438, RF5C68) |
| `src/machines/namco` | Pole Position sound (WSG, engine, 54XX / 52XX discrete circuits), Namco System 2 sound board (6809, YM2151, C140) |
| `src/frontend` | SDL2 desktop frontend, wheel and force feedback (`wheel.cpp`), config, headless runner |
| `src/vr` | VR core (game picker, menus, controller steering, vibration), OpenXR session, PC VR and Quest entry points |
| `android` | Gradle project for the Quest APK |
| `third_party` | Musashi 68000 (MIT), z80 (MIT), ymfm (BSD-3), miniz (MIT), OpenXR headers (Apache-2.0 / MIT); MAME's Z8000, MB88xx, 6805 and V60 cores (BSD-3) on a small compatibility layer (`mame_compat`) |
| `tests` | regression tests (`test_i8086` runs the 8086 core against the SingleStepTests 8088 suite, converted with `tools/sst_convert.py`) |
| `tools` | helper scripts |
| `docs` | architecture, roadmap, porting notes |

## Licence

Engine code: to be decided by the project owner. Third-party code keeps its
own licence (see `third_party/*/LICENSE*`). Hardware behaviour was
reimplemented from documentation in MAME's source. The Tatsumi road, object
and maths-unit logic reproduces the PAL and state-machine equations worked
out for MAME's tx1 driver (Phil Bennett; BSD-3-Clause in current MAME); the
newer Taito Z games follow MAME's taito_z driver and TC0480SCP device
(BSD-3-Clause), see `docs/THIRD_PARTY.md`.
Arcade ROMs are not included and remain copyright of their owners.
