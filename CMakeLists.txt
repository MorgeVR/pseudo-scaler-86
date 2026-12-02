cmake_minimum_required(VERSION 3.16)
project(PseudoScaler86 VERSION 0.15.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(VP_BUILD_SDL "Build the SDL2 desktop frontend" ON)
option(VP_FETCH_SDL "Download and build SDL2 if it is not installed" ON)
option(VP_BUILD_TOOLS "Build the headless runner and the tests" ON)
find_package(Threads REQUIRED)

# ---------------------------------------------------------------- third party
add_library(musashi STATIC
  third_party/musashi/m68kcpu.c
  third_party/musashi/m68kops.c
  third_party/musashi/m68kdasm.c
  third_party/musashi/vp_m68k_extra.c
  third_party/musashi/softfloat/softfloat.c)
target_include_directories(musashi PUBLIC third_party/musashi)
target_compile_definitions(musashi PUBLIC MUSASHI_CNF="vp_m68kconf.h")
if(NOT MSVC)
  target_compile_options(musashi PRIVATE -w)
endif()

add_library(z80 STATIC third_party/z80/z80.c)
target_include_directories(z80 PUBLIC third_party/z80)
if(NOT MSVC)
  target_compile_options(z80 PRIVATE -w)
endif()

add_library(ymfm STATIC
  third_party/ymfm/ymfm_adpcm.cpp
  third_party/ymfm/ymfm_misc.cpp
  third_party/ymfm/ymfm_opn.cpp
  third_party/ymfm/ymfm_opm.cpp
  third_party/ymfm/ymfm_ssg.cpp)
target_include_directories(ymfm PUBLIC third_party/ymfm)
target_compile_features(ymfm PUBLIC cxx_std_14)
if(NOT MSVC)
  target_compile_options(ymfm PRIVATE -w)
endif()

add_library(miniz STATIC third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC third_party/miniz)
if(NOT MSVC)
  target_compile_options(miniz PRIVATE -w)
endif()

# ---------------------------------------------------------------- engine core
add_library(vpcore STATIC
  src/core/rom.cpp
  src/core/gfx.cpp
  src/core/m68000.cpp
  src/core/i8086.cpp
  src/video/image.cpp
  src/video/stereo.cpp
  src/machines/taitoz/chips.cpp
  src/machines/taitoz/tc0100scn.cpp
  src/machines/taitoz/tc0480scp.cpp
  src/machines/taitoz/tc0150rod.cpp
  src/machines/taitoz/taito_sound.cpp
  src/games/chasehq.cpp
  src/games/contcirc.cpp
  src/games/nightstr.cpp
  src/games/topspeed.cpp
  src/machines/topspeed/pc080sn.cpp
  src/machines/topspeed/topspeed_sound.cpp
  src/games/buggyboy.cpp
  src/games/tx1.cpp
  src/games/taitoz_ext.cpp
  src/games/wecleman.cpp
  src/games/hotchase.cpp
  src/games/polepos.cpp
  src/machines/namco/polepos_sound.cpp
  src/games/finallap.cpp
  src/machines/namco/namcos2_sound.cpp
  third_party/mame_m6805/m6805.cpp
  src/games/segas32.cpp
  src/machines/sega/s32_video.cpp
  src/machines/sega/s32_sound.cpp
  third_party/mame_v60/v60.cpp
  third_party/mame_z8000/z8002.cpp
  third_party/mame_mb88/mb88.cpp
  src/machines/konami/hotchase_sound.cpp
  src/core/m6809.cpp
  src/machines/konami/wec_sound.cpp
  src/machines/tatsumi/tx1_video.cpp
  src/machines/tatsumi/tx1_sound.cpp
  src/machines/tatsumi/math_box.cpp
  src/machines/tatsumi/bb_video.cpp
  src/machines/tatsumi/bb_sound.cpp
  src/games/registry.cpp)
target_include_directories(vpcore PUBLIC src third_party/mame_compat third_party/mame_z8000 third_party/mame_mb88 third_party/mame_m6805 third_party/mame_v60)
target_link_libraries(vpcore PUBLIC musashi miniz z80 ymfm)
if(MSVC)
  target_compile_options(vpcore PRIVATE /W3)
else()
  target_compile_options(vpcore PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# ---------------------------------------------------------------- VR core (PC VR and Quest)
add_library(vpvr STATIC
  src/vr/vr_app.cpp
  src/vr/vr_steering.cpp
  src/frontend/config.cpp)
target_include_directories(vpvr PUBLIC src)
target_link_libraries(vpvr PUBLIC vpcore Threads::Threads)
if(VP_BUILD_TOOLS)
# ---------------------------------------------------------------- headless runner
add_executable(ps86-headless src/frontend/headless_main.cpp)
target_link_libraries(ps86-headless PRIVATE vpcore Threads::Threads)

# ---------------------------------------------------------------- tests
enable_testing()
add_executable(test_sound tests/test_sound.cpp)
target_link_libraries(test_sound PRIVATE vpcore)
add_test(NAME sound_pitch COMMAND test_sound)
add_executable(test_i8086 tests/test_i8086.cpp)
target_link_libraries(test_i8086 PRIVATE vpcore)

add_executable(test_vr_steering tests/test_vr_steering.cpp)
target_link_libraries(test_vr_steering PRIVATE vpvr)
add_test(NAME vr_steering COMMAND test_vr_steering)
add_executable(vr_sim tests/vr_sim.cpp)
target_link_libraries(vr_sim PRIVATE vpvr Threads::Threads)

endif()

# ---------------------------------------------------------------- SDL2 frontend
if(VP_BUILD_SDL)
  find_package(SDL2 CONFIG QUIET)
  if(NOT SDL2_FOUND AND VP_FETCH_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL2
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG release-2.30.9
      GIT_SHALLOW TRUE
      PATCH_COMMAND ${CMAKE_COMMAND} -DSDL_SRC=<SOURCE_DIR> -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch_sdl.cmake)
    FetchContent_MakeAvailable(SDL2)
  endif()
  if(TARGET SDL2::SDL2-static)
    set(VP_SDL_TARGET SDL2::SDL2-static)
  elseif(TARGET SDL2-static)
    set(VP_SDL_TARGET SDL2-static)
  elseif(TARGET SDL2::SDL2)
    set(VP_SDL_TARGET SDL2::SDL2)
  endif()
  if(VP_SDL_TARGET)
    add_executable(ps86 src/frontend/sdl_main.cpp src/frontend/config.cpp src/frontend/wheel.cpp)
    target_link_libraries(ps86 PRIVATE vpcore ${VP_SDL_TARGET} Threads::Threads)
    if(TARGET SDL2::SDL2main)
      target_link_libraries(ps86 PRIVATE SDL2::SDL2main)
    elseif(TARGET SDL2main)
      target_link_libraries(ps86 PRIVATE SDL2main)
    endif()
    # PC VR (OpenXR, Windows): ps86-vr
    if(WIN32 OR VP_BUILD_VR_ANY)
      add_executable(ps86-vr src/vr/pc_vr_main.cpp src/vr/xr_runtime.cpp src/vr/xr_loader.cpp src/frontend/wheel.cpp)
      target_include_directories(ps86-vr PRIVATE third_party/openxr/include)
      target_link_libraries(ps86-vr PRIVATE vpvr ${VP_SDL_TARGET} Threads::Threads)
      if(TARGET SDL2::SDL2main)
        target_link_libraries(ps86-vr PRIVATE SDL2::SDL2main)
      elseif(TARGET SDL2main)
        target_link_libraries(ps86-vr PRIVATE SDL2main)
      endif()
      if(WIN32)
        target_link_libraries(ps86-vr PRIVATE opengl32)
      else()
        target_link_libraries(ps86-vr PRIVATE GL ${CMAKE_DL_LIBS})
      endif()
    endif()
  else()
    message(WARNING "SDL2 not available: building the headless runner only")
  endif()
endif()
