# Third-party code

| Component | Path | Licence | Use |
|---|---|---|---|
| Musashi 4.60 (Karl Stenerud) | third_party/musashi | MIT (third_party/musashi/LICENSE.txt) | 68000 CPU cores. `vp_m68kconf.h` is the engine's configuration; `m68kops.*` were generated with the bundled m68kmake. |
| miniz (Rich Geldreich, RAD Game Tools, Valve) | third_party/miniz | MIT (third_party/miniz/LICENSE) | zip reading, PNG writing |
| z80 (Nicolas Allemand, superzazu/z80) | third_party/z80 | MIT (third_party/z80/LICENSE) | Z80 sound CPU. Local fix: `BIT n,(HL)` no longer writes memory back (it corrupted YM2610 register selects). |
| ymfm (Aaron Giles) | third_party/ymfm | BSD-3-Clause (third_party/ymfm/LICENSE) | YM2610 (Taito Z) and YM2151 (Top Speed) sound |
| MAME z8000 core (Juergen Buchmueller, Ernesto Corvi) | third_party/mame_z8000 | BSD-3-Clause | Z8002 CPUs of Pole Position. Z8002 parts only, on `third_party/mame_compat/mame_compat.h` |
| MAME mb88xx core (Ernesto Corvi) | third_party/mame_mb88 | BSD-3-Clause | Namco 51XX / 52XX / 53XX / 54XX custom MCUs |
| MAME m6805 core (Aaron Giles, Vas Crabb) | third_party/mame_m6805 | BSD-3-Clause | HD63705 (Namco C65 I/O MCU) of Namco System 2; opcode handlers unchanged, device plumbing replaced |
| MAME v60 core (Farfetch'd, R. Belmont) | third_party/mame_v60 | BSD-3-Clause | NEC V60 of Sega System 32; instruction files unchanged, device plumbing replaced |
| SDL 2.30 | fetched at build time | zlib | window, input, rendering |

Taito chip behaviour (TC0100SCN, TC0150ROD, TC0110PCR, TC0140SYT, TC0220IOC)
was reimplemented from the documented behaviour in MAME's source and is
written independently; no MAME source is included.

## MAME tx1 driver (hardware documentation)

The Tatsumi modules (`src/machines/tatsumi`) reimplement the TX-1 / Buggy Boy
hardware following MAME's tx1 driver by Phil Bennett (`drivers/tx1.c`,
`video/tx1.c`, `machine/tx1.c`, `audio/tx1.c`). The road and object pixel
logic is expressed as the same PAL equations and the SN74S516 maths unit as
the same state model, rewritten for this engine. Current MAME releases this
driver under the BSD-3-Clause licence:

    Copyright (c) Phil Bennett
    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the conditions of the
    BSD-3-Clause licence are met (see https://opensource.org/licenses/BSD-3-Clause).

## MAME taito_z driver and TC0480SCP (hardware documentation)

`src/games/taitoz_ext.cpp` and `src/machines/taitoz/tc0480scp.*` follow the
memory maps, interrupts, sprite formats and TC0480SCP scroll / zoom
arithmetic of MAME's taito_z driver (David Graves and contributors) and
tc0480scp device (Nicola Salmoria), both BSD-3-Clause in current MAME,
rewritten for this engine.

## MAME wecleman driver, K007232, K007452, ADC0804 (hardware documentation)

`src/games/wecleman.*` and `src/machines/konami/wec_sound.*` follow the
memory maps, graphics decoding, blitter, protection, road and sprite
drawing of MAME's wecleman driver (Luca Elia and contributors) and the
k007232 (Hiromitsu Shioya), k007452, k051316 and adc0804 (AJR) devices,
all BSD-3-Clause in current MAME, rewritten for this engine (Hot Chase
included). The 6809 core (`src/core/m6809.*`) is this project's own code,
written from Motorola's MC6809 documentation.

## MAME Namco drivers (hardware documentation)

`src/games/polepos.*` and `src/machines/namco/polepos_sound.*` follow MAME's
polepos driver and sound devices (Ernesto Corvi, Juergen Buchmueller, Alex
Pasadyn, Aaron Giles, Nicola Salmoria; namco 06XX / 5xXX devices, namco WSG,
polepos discrete sound). `src/games/finallap.*` and
`src/machines/namco/namcos2_sound.*` follow MAME's namcos2 driver (K.Wilkins
and contributors), the namco C116, C123, C139, C148, C45 road, C65 and
System 2 sprite devices (Phil Stroffolino, Aaron Giles, Alex W. Jackson,
David Haywood, Angelo Salese) and the C140 sound device (R. Belmont). All are
BSD-3-Clause in current MAME; they were rewritten for this engine except for
the CPU cores listed above.

## MAME segas32 driver (hardware documentation)

`src/games/f1en.*` and `src/machines/sega/*` follow MAME's segas32 driver
and video (Aaron Giles), the 315-5296 I/O chip, MSM6253 ADC, 93C46 EEPROM
and RF5C68 (Olivier Galibert, Aaron Giles) devices, BSD-3-Clause in current
MAME, rewritten for this engine.

## SingleStepTests 8088 (tests only, not shipped)

`tests/test_i8086` checks the 8086 core against the SingleStepTests 8088
suite (MIT licence, https://github.com/SingleStepTests/8088). The test data
is not included; convert it with `tools/sst_convert.py`.


SDL2 (zlib licence) is built from release-2.30.9 with one small local patch, `cmake/patch_sdl.cmake`: for Logitech devices it restores SDL's DirectInput check that skips entries without axes and buttons (libsdl-org/SDL issue #12947, G920 / G923 force feedback).

## OpenXR (Khronos)

`third_party/openxr/include`: the OpenXR headers from the Khronos
OpenXR-SDK (Apache-2.0 OR MIT, see `third_party/openxr/LICENSE`). The Quest
build links the Khronos OpenXR loader for Android (Apache-2.0), fetched by
Gradle from Maven Central. The Windows VR program loads the active OpenXR
runtime itself (see `src/vr/xr_loader.cpp`) and needs no loader library.
