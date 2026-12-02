# Pseudo Scaler 86 architecture

## Goals

1. Run 1980s pseudo-3D driving games on PC with modern output: high internal
   resolution, widescreen later, gamepads, and **layered stereo 3D**.
2. Be **reusable across games**. The engine core, stereo model and frontend
   know nothing about any specific game; each game is a module.
3. Get every game playable early (**hybrid**), then convert it to native code
   routine by routine, verified against the original as we go.

## Layers

```
frontend (SDL2 window / headless runner)
   |  Inputs, stereo::Settings, RenderOptions(scale, eye)
   v
Game interface (src/game.h)            <- one module per game
   |
   +-- machine: CPUs, memory map, chips    (src/machines/<board>)
   +-- renderer: chips drawn natively per eye, with depth
   |
core (src/core): ROM sets, gfx decode, 68000 cores + hooks
video (src/video): Canvas, Image, stereo depth model, eye packing
```

### Game interface

```
load(rom_path)          build ROM regions by CRC, decode graphics, create CPUs
reset()
run_frame(inputs)       one video frame of emulation (or native logic)
begin_render(settings)  once per frame: snapshot state, work out depths
render(options, image)  draw one eye; thread-safe for the two eyes
frame_is_flat()         no 3D scene (title, map): show both eyes identical
```

### Stereo model (`src/video/stereo.*`)

Depth is expressed as `inv`, inverse depth relative to the player's vehicle:
1 is the screen plane, 0 is infinity, and above 1 is pop-out. The shift for an
eye is `sign * 0.5 * separation * (1 - inv)`. This is the same convention as
CannonBall DX, so the two feel the same.

Each game supplies depth per element:

| Element | Chase H.Q. today | Planned |
|---|---|---|
| Road | per scanline from the **road graphics row** the line uses (below) | CPU B's own per-line depth once its road task is native |
| Sprites | **world depth** captured from the running game (below); sprites without one use scale, `(zoomY + 1) / 128` | native object code computes it directly |
| Tilemaps | far sky 0.00, skyline 0.03 | same |
| Text / HUD | `Settings::hud` % behind the screen plane (default 60); the pursuit meter sprite (map entry 0x1d7) goes with it | same |

#### Road depth from the road graphics row (Chase H.Q.)

Each TC0150ROD line selects a row of the road ROM, and the rows are
pre-scaled for distance. Measured over attract mode and stage 1:

| Texture set | Row as a function of lines below the horizon |
|---|---|
| A, open road (rows 0-483) | 16 + 3.72 x lines |
| B, rows 512-639 | 516 + 1.02 x lines |
| C, rows 768-895 | same geometry as B (measured from the ROM), apex 254.4 rows later |

The ROM's road width grows linearly from each block's apex (A 2.00 px/row,
B 8.03, C 8.06). Rows between blocks are solid filler without distance;
lines using them interpolate from neighbouring lines.

Lines below the horizon are proportional to inverse depth, and the game's
projection table puts the car's contact point 92.3 lines down, so
`inv = (row - 16) / (3.72 x 92.3)` (set A) or `(row - 516) / (1.02 x 92.3)`
(set B). No calibration is involved, so the road cannot drift or jump.

An earlier version estimated depth from road width calibrated against
sprites. That was unstable in this game: the road changes width with lanes,
and in the city it is wider than the screen. The reference wandered between
334 and 1794 px, which made the road "breathe" and pushed the near road up to
5 px out of the screen at the bottom edge. With the graphics row, the road
at the car's line stays within 0.96-1.04 and frame-to-frame changes are
under 0.02 for 90 % of frames. The width-based estimator stays in
`stereo::RoadDepth` for games whose road ROMs are not distance-scaled.

#### Ground rule for sprites

Below the line where an object meets the road, a sprite can only be
ground-level detail (a shadow, dust, marks), so each sprite row takes the
nearer of the object's depth and the road's depth at that row. Upright
objects are unaffected.

#### Capturing world depth in hybrid mode (Chase H.Q.)

The game projects every object through a table at ROM 0x54100 whose scale is
`1 / (relZ + 934)`; the player's car is an object at relZ 128, so
`inv = (128 + 934) / (relZ + 934)`. Depth reaches each sprite like this:

1. A bus tap notes every CPU A read of the projection table while the sprite
   list is being built: the table index is the relZ being projected.
2. Each write into the sprite list buffer (0x101ff8-0x1027f7) takes the depth
   of the last projection the current object made, or the object's own
   course position (obj - 0x8600) for object types that keep one.
3. A hook on the upload routine (0x4013a) maps list slots to sprite RAM
   entries, storing each entry's four words so the renderer only uses a tag
   when the entry still matches.

This tags 97-99 % of sprites with true depth. It fixes the cases scale gets
wrong: small parts of a near car (dust, sparks) no longer fall to the far
distance, and big scenery no longer pops forward.

Renderers take a `scale` and an output-pixel shift, so parallax keeps
sub-native precision at higher scales.

### Sound (`src/machines/taitoz/taito_sound.*`)

The Taito sound board is a Z80 at 4 MHz with a YM2610 at 8 MHz, talking to
the main 68000 through the TC0140SYT. The Z80 runs in the same 256 slices per
frame as the 68000s. The YM2610 (ymfm) advances with Z80 time, so its timer
interrupts, which drive the sound driver, and register writes land at the
right point in the stream. Output is 55.5 kHz stereo; the frontend resamples
to the device rate with a small rate adjustment that keeps audio locked to
video. The pan register's front/rear volumes are applied per channel and the
SSG (the cabinet's subwoofer feed) is mixed in at MAME's level.

### Save states

Each component serializes itself (`core/state.h`). Musashi contexts are saved
up to their first pointer field, so table and callback pointers stay valid
in a later session. A test loads a state mid-race and checks that the next
600 frames of video and audio are bit-identical to an uninterrupted run.

### Hybrid execution (`src/core/m68000.*`)

Musashi (MIT) runs each 68000. Several instances share Musashi's global state
by swapping contexts per time slice. Chase H.Q. interleaves its two CPUs in
256 slices per frame, enough for their shared-RAM handshakes.

`M68000::add_hook(pc, fn)` calls `fn` before the instruction at `pc`. Hooks
are how the original code is gradually replaced:

1. **Observe**: read registers at a point (e.g. relZ in an object handler) to
   tag sprites with true depth.
2. **Replace**: run a native C++ routine, write its results back to emulated
   RAM, and set the PC past the original routine.
3. **Verify**: run both, compare RAM after each frame, and report the first
   difference. This is how CannonBall was validated against the arcade code.

When every routine of a CPU is native, its core is dropped and the game reads
and writes plain C++ structures (the shared-RAM struct from the analysis
becomes a real struct).

## Adding a game

1. Write the ROM region table (`RegionSpec`) and graphics layouts (they use
   MAME's `gfx_layout` conventions, so they can be transcribed directly).
2. Reuse or add the board's chips under `src/machines/<board>/`.
3. Implement `Game`: memory maps on a `Bus`, the frame loop, inputs, and a
   renderer that tags each layer with depth.
4. Register it in `game_registry()`.

Good next candidates on boards this engine already covers or nearly covers:

| Game | Board | Notes |
|---|---|---|
| Continental Circus (1987) | Taito Z | 16x8 sprite format; the same road chip |
| Night Striker (1989) | Taito Z | the same sprite format as Chase H.Q.; road forks |
| Special Criminal Investigation (S.C.I., 1989) | Taito Z | the Chase H.Q. sequel |
| Top Speed / Full Throttle (1987) | Taito (own board) | PC080SN tilemaps; a similar road concept |
| OutRun, Super Hang-On, Power Drift | Sega | covered by CannonBall / would need Sega chip modules |

## Roadmap

| Milestone | Content |
|---|---|
| 1 (done) | engine core, Taito Z video, Chase H.Q. hybrid playable, stereo, SDL2 frontend, Windows build |
| 2 (done) | sound: Z80 + YM2610 (ymfm), audio output; world-depth sprite tags via hooks; save states |
| 3 | native CPU B road task with per-line depth; RAM-compare harness |
| 4 | native CPU A: task scheduler as coroutines, object handlers, HUD; drop the 68000 cores |
| 5 | enhancements: widescreen, 60 fps logic option, OpenXR big-screen output |

## Continental Circus notes

Same Taito Z board as Chase H.Q. with these differences (MAME taito_z.c):
16x8 sprite parts, 128 per sprite, drawn front to back from entry 0; a
palette with red and blue swapped; both 68000s on IRQ 6 and CPU B always
running; steering through I/O ports 8/9 of CPU B (+0x60 full left); a
224-line visible area. The output port (0x090000) carries the road palette
bank and two 3D-glasses shutter bits. With the "3D alternate frames" DIP
switch on, the game sets those bits but draws exactly the same frames, so
the original 3D came from the cabinet hardware, not the game code.

Depth: the player's car is drawn at full zoom and its wheels meet the road
123.2 lines below the horizon; road ROM row g is 2g + 1 px wide and rows
advance 2.5 per line on the flat, so the road's inverse depth is
`(g + 0.5) / 308` (road B: rows 512 + g, same geometry). Sprites use their
zoom, `(zoomY + 1) / 128`. Sound is mixed to mono like the cabinet's
front/rear speaker pair, at MAME's 2x gain for this game.

## Night Striker notes

Night Striker uses Chase H.Q.'s video setup (MAME draws it with Chase H.Q.'s
screen update): 16x16 sprites from two object ROM sets, the same road and
tilemap parameters, IRQ 4 on both CPUs and CPU B released by CPU A's control
register. The flight stick is read through an A/D converter at 0xe40000:
each write starts a conversion that raises IRQ 6 on CPU A about 10000
cycles later, so `M68000` holds several interrupt lines at once
(`assert_irq`), as MAME's HOLD_LINE does.

Depth: the craft (sprite entry 254) is always at full zoom, the screen
plane. Its shadow (entry 253) lies on the ground at the craft's depth: at
full zoom it sits on road row 241, so road row g is at inverse depth
g / 245. The road chip also draws tunnel ceilings with the same rows.
Enemies fly above the road, so the driving games' ground rule is off.
Known limitation: tunnel walls are a background tilemap and sit at a fixed
far depth.

## Top Speed / Full Throttle notes

Top Speed is the board Taito Z grew out of (MAME topspeed.c). Modules in
`src/machines/topspeed`:

- `PC080SN`: two chips, four 512x512 tilemap layers with per-row scroll. Chip 2
  layer 1 is the opaque backdrop, chip 2 layer 0 and chip 1 layer 1 draw the
  road and are recoloured per line from a raster table at 0x800000 (MAME's
  road colour rules: types 1-3 lines/edges, 4 body, 5 verge), chip 1 layer 0
  is the HUD.
- `TopSpeedSound`: Z80 + YM2151 (ymfm, 4 MHz, bank from the CT pins) +
  MSM5205 ADPCM at 8 kHz fed two nibbles per byte; mono like the cabinet.

Sprites are 16x8 parts assembled through a sprite map in RAM (0xe00000), 88
entries, front to back from entry 0. CPUs get IRQ 5 at VBLANK and IRQ 6
199500 cycles later. Full Throttle is a clone; its loader also reads
`topspeed.zip` from the same folder (`RomSet::add`). Loading needed two new
interleaves: `Skip8` (ROM_SKIP(7)) and `WordSwap16`.

Depth: the road is a tilemap, so no distance is encoded. The player's car
(sprite 0, full zoom) touches the road on the last line (239); the road's
width near the horizon grows as c x (line - H0), and fitting that gives the
vanishing line H0 whatever the road's width. Inverse depth is
`(line - H0) / (239 - H0)`, smoothed lightly between frames. Over a crest
H0 lies above the visible road, as it should. Sprites use their zoom and the
ground rule.

## Tatsumi boards (Buggy Boy, Buggy Boy Junior, TX-1)

- **CPUs.** Two 8086s at 5 MHz on `core/i8086` (own interpreter; passes the
  SingleStepTests 8088 suite apart from the flags an 8088 leaves behind on a
  divide-by-zero, which nothing relies on). The main CPU runs the game and
  characters; it releases the math CPU once per frame through the TEST pin
  (WAIT), and the math CPU stops itself again by writing the road flags.
  The 6845's cursor output is the main CPU's VBLANK interrupt (line 239).
- **Maths unit** (`tatsumi/math_box`): SN74S516 multiplier / divider driven
  by a 512-word microcode PROM; the CPU kicks it through reads and writes.
- **Video**: characters, road and objects are generated as in the hardware.
  The road generator keeps state across lines and frames, so it runs once
  per frame at the end of the visible area; characters and objects are
  stateless and are drawn per eye, which lets every object and scanline get
  its own parallax.
- **Wide screens**: `GameInfo::aspect` (4.0 for three 4:3 monitors) tells the
  frontend the picture shape; a windowed wide game gets a wide window.
- **Depth**: object zoom (0x80 = 1:1) is linear in inverse distance, and
  objects standing on the road satisfy `base = H0 + SPAN * zoom` (Buggy Boy:
  SPAN 66, H0 100 on level road; TX-1: 54.6 / 125.3). H0 is re-estimated each
  frame from the objects (median) so jumps and hills move the road's depth
  with the picture. The player's vehicle is the screen plane.
- **Controls**: wheel and pedals are incremental 4-bit counters; the engine
  feeds counters that track the stick / trigger positions, scaled to the
  game's own clamp (wheel ±55 / ±56, pedals 0..21) so they cannot drift.

## More Taito Z: S.C.I., Enforce, Aqua Jack, Double Axle, Racing Beat

One configurable module (`src/games/taitoz_ext.*`) runs all five. Each CPU's
memory map is a short table of address ranges (RAM, chip registers, I/O),
so a game is mostly a map, a ROM list, an input routine and a few numbers:

- S.C.I.: Chase H.Q.'s board with a 16x8-part sprite chip that keeps two
  frames in sprite RAM (`0xc08000` selects which one is shown) and an extra
  IRQ 6 every other frame. 16 MHz CPUs.
- Enforce: Continental Circus video (128-part sprites, road palette bank in
  the output port) with a joystick and both CPUs on IRQ 6.
- Aqua Jack: TC0100SCN + road chip, its own sprite word order, and very fine
  CPU interleave (1000 slices a frame): CPU A waits for a shared-RAM flag
  that CPU B clears only for a moment (MAME notes the same hang).
- Double Axle / Racing Beat: TC0480SCP instead of TC0100SCN, TC0510NIO
  inputs (word-swapped), steering high byte first.

### TC0480SCP (`src/machines/taitoz/tc0480scp.*`)

Four 16x16 background layers (32x32 or 64x32 tiles), with X/Y zoom, row
scroll with a fractional low byte, and for BG2/BG3 column scroll and row zoom,
plus an 8x8 text layer whose characters are in RAM. Each native line is built
once: 1:1 rows one sample per native pixel, zoomed rows sampled at output
resolution in 32.32 fixed point (so zoom stays smooth at higher render
scales). Rows whose tiles are all empty are skipped.

### Depth sources

- Road chip rows (S.C.I., Enforce, Double Axle), as in the other Taito Z
  games: row g of the road ROM is at inverse depth g / car_row, with
  car_row measured from the road row under the player's tyres (or, for
  Enforce, from the walkers' zoom against the row under their feet).
- Ground plane fitted to sprites (Aqua Jack, whose water is a tilemap):
  objects of zoom z stand z + 1 lines below the horizon, so the horizon is
  the value most bottom sprite parts agree on; line y is at inverse depth
  (y - horizon) / 101, which puts the player's craft (drawn at zoom 0x3f but
  lower, on line ~225) on the screen plane. The water and mountain layers
  get a per-line shift.
- TC0480SCP row zoom (Racing Beat, whose road is BG2/BG3): a row drawn with
  step x_step is magnified 0x10000 / x_step, which grows linearly down the
  screen; dividing by its value under the player's car (2.5) gives inverse
  depth. The road chip only draws the rear-view mirror, which stays at HUD
  depth with the sprites inside it.
- HUD sprites: Double Axle's and Racing Beat's panels and track maps are
  sprites at full zoom (0x3f), drawn at HUD depth.

## Force feedback (`src/frontend/wheel.*`, `src/video/road_feel.h`)

Each driving game reports a `Feedback` (game.h) for the frame prepared by
`begin_render`: its speed from RAM (the speedometer value; addresses found
with `--ram-trace` and a script that matches RAM against the speeds read off
the HUD), and from the road as drawn the bend ahead and the car's place
across the road. Road lines give their centre against the car and their
inverse depth; in these games the centre follows A + B*inv + C/inv (B: the
car's offset, which scales with nearness; C: the bend, which displaces far
lines most), so a least-squares fit gives both without knowing how a game
stores its track. Lines cut by the screen edge use the visible edge and the
road's half width (k * inv, k from whole lines). Road pixels come from the
road chip (Taito Z), the road tile layers (Top Speed: pixel colour types;
Racing Beat: grey tarmac on the road layers) or the road layer minus grass
green (Tatsumi).

The frontend turns that into SDL haptic effects: spring (stiffer with
speed), damper, a constant force for the bends (towards the outside) and
crash jolts, and a sine for rumble (off the road: |lateral| > 1; crashes: a
drop of more than 22 % of top speed within half a second) and engine
vibration. Missing spring / damper / periodic effects are made with the
constant force. Gamepads get rumble on their motors.

## Konami WEC Le Mans 24 (`src/games/wecleman.*`, `src/machines/konami/wec_sound.*`)

Hybrid like the Taito modules, after MAME's wecleman driver:

- Main 68000 (10 MHz): game, blitter (copies the sprite list from ROM
  tables and writes each entry's depth + colour into word 7), protection
  chip (blends two 12-bit colours, used for fades), ADC0804 for wheel and
  pedal. Sub 68000 (10 MHz, held in reset by the main CPU) writes the road
  RAM. Interrupts: IRQ 5 every 64 lines, IRQ 4 at line 232; CPUs are
  interleaved per scanline.
- Video, drawn per eye at the output scale: sky lines, BG and FG tile
  layers (4 pages of 64x32 each, line scroll), the cloud layer alpha-blended
  during stage transitions, road lines (one 512-pixel graphics row per screen
  line, raised kerbs drawn 5 / 7 per 256 rows higher), up to 256 zoomed
  sprites sorted by key (pen 10 of shadow sprites halves the colour
  beneath), then the text layer.
- Sound: Z80 (3.58 MHz), YM2151, K007232 (two PCM channels, channel B banked
  by the Z80), K007452 multiplier / divider.
- Depth: the road graphics row r is 2.25 * (r - 28) pixels wide, so a road
  line's inverse depth is (r - 28) / 210 (row 238 under the player's car).
  Sprite keys run with nearness: inv ~ (key + 2) / 215. A sprite whose foot
  is on a road line that agrees with its key takes that line's depth;
  everything else (gantries, banners) uses the key.
- Feedback: speed is BCD with tenths at RAM 0x40424; the road spans come
  from the strip extents and the line scroll; rumble from the cabinet
  vibration output (0x140030), which toggles on bumps and crashes.

## Konami Hot Chase (`src/games/hotchase.*`, `src/machines/konami/hotchase_sound.*`, `k051316.h`)

The WEC Le Mans board, reworked (MAME's wecleman driver, hotchase parts):

- Main / sub 68000s, blitter and ADC as on WEC Le Mans (no protection
  chip, no colour offset in the blitter, one IRQ 4 per frame at line 224).
- Two K051316: the background (wrapping) and the text / HUD layer (no wrap,
  zoomed out 2:1). Each is a 32x32 map of 16x16 4bpp tiles drawn through an
  affine transform; we sample it per output pixel in 16.24 fixed point, so
  zoomed / rotated layers stay sharp at higher render scales. The HUD digits
  are one "8" glyph per digit whose segments are lit by the palette chosen
  for the digit (palette 0x10 + digit).
- Road: per screen line a 32-bit word gives the road row (0..511), colour
  and scroll; each row is 1024 doubled 4bpp pixels, pen 0 transparent over
  the background. A row is 2.667 * (row + 7.5) pixels wide, so inverse depth
  is (row + 7.5) / 200.5 (row 193 under the player's car).
- Sprites as on WEC Le Mans but drawn in list order and without a depth key
  (it is 0): depth from the road line under the sprite, else from its drawn
  width (inverse depth ~ width / 190, measured against roadside scenery).
  Shadow pixels take the darker copy of the palette (about a quarter).
- Palette: 5-bit channels; writes also set a darker copy 0x800 entries up.
- Sound: 6809E at 1.79 MHz (`src/core/m6809.*`, written for this engine
  from the Motorola manual), FIRQ at 496 Hz, IRQ and reset from the main
  CPU, acknowledge bit read back by the main CPU; three K007232 (registers
  swapped in pairs), per-channel volumes and sample banks at 4000-4007.
- Feedback: speed = RAM 0x6104c / 6.03 km/h (matched against the HUD).

## Namco Pole Position / Pole Position II (`src/games/polepos.*`, `src/machines/namco/polepos_sound.*`)

MAME's polepos driver:

- Z80 (3.072 MHz) runs the game logic and talks to the custom chips through
  the 06XX bus controller; two Z8002s (MAME's z8000 core, ported in
  `third_party/mame_z8000`) draw the road and sprites lists. The custom
  chips are Fujitsu MB88xx MCUs (`third_party/mame_mb88`) running their own
  firmware: 51XX (coins, inputs), 53XX (steering, DIP switches), 52XX
  (speech samples), 54XX (noise / explosions).
- Video: 64x16 background tilemap (column scroll), the road (per line a
  scroll and a road ROM row), zoomed sprites through the scale PROM, text
  layer. Everything is drawn natively per eye.
- Sound: 8-voice Namco WSG, the engine sample player with its three op-amp
  filters, and the 54XX / 52XX discrete outputs approximated with biquads.
- Depth: road line inverse depth (y - 124.5) / 102.5 below the horizon;
  sprites from the road line they stand on.
- Feedback: speed is BCD in sprite RAM 0x378 (mph on Pole Position II).

## Namco System 2: Final Lap / Final Lap 2 / Final Lap 3 (`src/games/finallap.*`, `src/machines/namco/namcos2_sound.*`)

MAME's namcos2 driver and namco devices:

- Master and slave 68000 (12.288 MHz), each with a C148 bus manager /
  interrupt controller (levels for VBLANK at line 240, the raster IRQ, the
  CPU-to-CPU IRQ; the master's C148 also releases the sound CPU and the
  slave + MCU from reset).
- C65 I/O MCU: an HD63705 (MAME's 6805 core, `third_party/mame_m6805`) with
  Namco's internal ROM; it reads coins, switches and the 8-channel ADC
  (steering, brake, accelerator) and passes them through the 2 KB dual-port
  RAM shared with the 68000s and the sound CPU. IRQ1 at line 200.
- Video: C116 palette (8-bit RGB, 0x2000 entries), clip window and raster
  IRQ line; C123 tilemaps (four 64x64 scrolling + two fixed 36x28 layers of
  8x8 8bpp tiles with a 1bpp transparency mask, priority 0-7); C45 road (one
  1024-pixel line of a 1024x8192 2bpp tilemap per scanline with zoom,
  x position and priority, colours through the road PROM); 128 zoomed
  sprites (32x32 or 16x16 quadrants, 8bpp) mixed by priority, pen 0xffe a
  shadow. Final Lap uses the older sprite board (11-bit codes, size bit in
  word 1).
- Raster split: the game moves the raster IRQ to the bottom of its HUD strip
  and switches sprite bank, scroll and palette there. The engine snapshots
  the video state at that line and at the end of the visible area and draws
  each part from its own snapshot (MAME's partial update).
- Sprite zoom table: the PROM dumped from a Final Lap 3 board
  (04544191.6r) when available (also borrowed from finalap3.zip for Final
  Lap 1 / 2), else built in code (row y of an (n + 1)-row sprite shows
  source row 32y / (n + 1)).
- Final Lap 3 runs on the C65 with the sys2c65c external ROM (MAME now
  fits the C68, whose internal ROM is not in the set); otherwise it uses
  the Final Lap 2 tile mapping and sprite board.
- Sound: 6809 (2.048 MHz, IRQ 120 Hz), YM2151 (ymfm), C140 (24 voices,
  21.333 kHz, FIRQ from its timer) with the System 2 voice ROM wiring.
- Depth: road width is proportional to the C45 zoom, so a line's inverse
  depth is zoom / 810 (the player's car stands on zoom ~0x330). Sprites take
  the depth of the road line they stand on; the HUD strip stays flat.
- Feedback: speed = master RAM word 0x100028 / 61.8 km/h (both games);
  road spans: grey tarmac and kerbs, not grass or sand.

## Sega System 32: F1 Exhaust Note, F1 Super Lap, Rad Mobile, Rad Rally, Slip Stream (`src/games/segas32.*`, `src/machines/sega/*`)

MAME's segas32 driver:

- Two complete boards linked by 4 KB of shared RAM (0x810000); each has a
  V60 (16.1 MHz, MAME's core in `third_party/mame_v60`), the 315-5296 I/O
  chip, a 93C46 EEPROM, the MSM6253 ADC (steering, accelerator, brake), the
  interrupt controller with two timers, and the sound board (Z80 at 8 MHz,
  two YM3438, RF5C68, 8 KB shared with the V60). Only the first board's
  picture and sound are output.
- Video (`s32_video.*`, a port of MAME's segas32_v.cpp): NBG0/1 zooming
  tilemaps, NBG2/3 row scroll / row select tilemaps, text and bitmap layers,
  line background, the sprite list (clip / jump commands, indirect palettes,
  shadows) into double frame buffers swapped after VBLANK, and the mixer.
- One module (`Sega32`) for all five; a table per game gives the ROM
  regions, the speed word, the line the player's car stands on and the depth
  role of each layer (text, NBG0-3, bitmap: HUD, far, near backdrop, ground,
  cockpit). F1 Exhaust Note runs two boards, the others one; their link
  boards are stubbed to report "no link" (Rad Rally waits for that).
- Stereo: the road is drawn with sprite strips (or, in F1 Super Lap and
  Slip Stream, a ground tilemap with sprite kerbs). The horizon is the top
  of the farthest group of thin strips (three starting within 20 lines),
  and line y's inverse depth is (y - horizon) / (car line - horizon). Strips and the grass plane (NBG0)
  shift line by line; other sprites are grouped into objects (consecutive,
  same zoom, touching) placed at the line their lowest part reaches. The
  mirror (sprites clipped to the top window, and every layer above it) and
  the dashboard sprites stay at HUD depth; the sky (NBG1) is at infinity.
- Feedback: speed from a work RAM word (F1 Exhaust Note 0x20103a and F1
  Super Lap 0x201054 in km/h; Slip Stream 0x203ac6 / 128; Rad Mobile and
  Rad Rally 0x20f4a0, roughly proportional); road spans from the grey
  tarmac and kerbs of the mixed picture.

## VR (`src/vr`)

- `vr_app.*`: the platform-neutral core, on its own thread: game picker,
  settings and "Controls & screen" menus (the desktop `Menu` / `Osd`, which
  draw through a painter: SDL on the desktop, RGBA images in VR), the game
  loop, sound into the platform's sink, controller input and vibration. It
  renders each eye with the game's own stereo renderer; the separation is
  set so that 100 % depth puts the far layers at true infinity on the
  virtual screen (one IPD of parallax), from the headset's measured IPD and
  the screen width. Menu and messages are drawn into both eyes at the HUD's
  depth.
- `vr_steering.*`: two-hand wheel (angle of the hand-to-hand line seen
  along the screen direction, unwrapped through full turns), one-hand tilt
  (controller roll), thumbstick; smoothing, dead zone, recentring,
  fallback to tilt when a controller is lost. Tested in
  `tests/test_vr_steering.cpp`.
- `xr_runtime.*`: OpenXR. The two eye pictures go to two world-locked quad
  layers with eye visibility left / right; the compositor reprojects them
  at the display rate, so a late game frame never makes the screen judder.
  sRGB swapchains, action sets for Touch, Index, Vive and the simple
  controller, haptics, EXT_performance_settings (CPU high, GPU low).
  All calls go through a function table from xrGetInstanceProcAddr.
- `xr_loader.cpp`: Windows finds the active runtime from the registry
  manifest and negotiates with it directly; Android uses the Khronos
  loader (xrInitializeLoaderKHR).
- `pc_vr_main.cpp`: Windows; SDL for the GL context, sound, wheel, pad and
  keyboard, a left-eye mirror window.
- `android_main.cpp`: Quest; NativeActivity, EGL / GLES 3, AAudio from a
  ring buffer, files in `/sdcard/PseudoScaler86` (or the app folder).
