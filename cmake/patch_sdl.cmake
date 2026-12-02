# Applied to the fetched SDL2 source (FetchContent PATCH_COMMAND); safe to run
# again. Restores, for Logitech devices only, the DirectInput check SDL 2.30
# reverted (libsdl-org/SDL commit cc20d01): skip DirectInput entries without
# axes and buttons. Logitech G HUB registers a G920 / G923 several times, and
# with those extra entries listed as joysticks the wheel's force feedback
# never reaches the motor (libsdl-org/SDL issue #12947; SDL 2.28 worked).
set(f "${SDL_SRC}/src/joystick/windows/SDL_dinputjoystick.c")
file(READ "${f}" src)
string(FIND "${src}" "PS86 patch" done)
if(done GREATER -1)
  return()
endif()
set(anchor "    CHECK(!SDL_IsXInputDevice(vendor, product, hidPath));")
string(FIND "${src}" "${anchor}" at)
if(at EQUAL -1)
  message(FATAL_ERROR "patch_sdl: anchor not found in ${f}")
endif()
set(patch "    /* PS86 patch: Logitech G HUB adds entries without axes / buttons that\n     * break the wheel's force feedback (SDL issue #12947) */\n    if (vendor == 0x046d) {\n        DIDEVCAPS ps86_caps;\n        ps86_caps.dwSize = sizeof(ps86_caps);\n        CHECK(SUCCEEDED(IDirectInputDevice8_GetCapabilities(device, &ps86_caps)));\n        CHECK(ps86_caps.dwAxes > 0 && ps86_caps.dwButtons > 0);\n    }\n\n${anchor}")
string(REPLACE "${anchor}" "${patch}" src "${src}")
file(WRITE "${f}" "${src}")
message(STATUS "patch_sdl: applied Logitech DirectInput fix")
