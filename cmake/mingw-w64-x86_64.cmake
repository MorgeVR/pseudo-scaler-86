# Cross-compile for 64-bit Windows with a MinGW-w64 toolchain (e.g. llvm-mingw).
#   cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DMINGW_ROOT=/path/to/llvm-mingw
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
if(MINGW_ROOT)
  set(_p "${MINGW_ROOT}/bin/")
endif()
set(CMAKE_C_COMPILER   ${_p}x86_64-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER ${_p}x86_64-w64-mingw32-g++)
set(CMAKE_RC_COMPILER  ${_p}x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
# single self-contained .exe
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
