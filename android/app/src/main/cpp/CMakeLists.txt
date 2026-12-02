# Pseudo Scaler 86 - Quest native library: the engine from the repository
# root plus the OpenXR / Android frontend.
cmake_minimum_required(VERSION 3.22)
project(ps86quest C CXX)

set(VP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)
set(VP_BUILD_SDL OFF CACHE BOOL "" FORCE)
set(VP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
add_subdirectory(${VP_ROOT} vp)

find_package(OpenXR REQUIRED CONFIG)

add_library(native_app_glue STATIC ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)

add_library(ps86quest SHARED
  ${VP_ROOT}/src/vr/android_main.cpp
  ${VP_ROOT}/src/vr/xr_runtime.cpp
  ${VP_ROOT}/src/vr/xr_loader.cpp)
target_include_directories(ps86quest PRIVATE ${VP_ROOT}/third_party/openxr/include)
target_link_libraries(ps86quest PRIVATE vpvr native_app_glue OpenXR::openxr_loader EGL GLESv3 aaudio android log)
target_link_options(ps86quest PRIVATE "-u" "ANativeActivity_onCreate")
