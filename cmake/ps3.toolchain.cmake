# CMake toolchain for the PS3 (PPU) with ps3dev/PSL1GHT.
#
# PS3DEV names the toolchain folder (environment or -DPS3DEV=...).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR ppu)
set(PS3 TRUE)

if(NOT DEFINED PS3DEV)
  if(DEFINED ENV{PS3DEV})
    set(PS3DEV "$ENV{PS3DEV}")
  else()
    set(PS3DEV "$ENV{HOME}/ps3dev")
  endif()
endif()
set(PS3DEV "${PS3DEV}" CACHE PATH "ps3dev toolchain")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PS3DEV)
if(NOT EXISTS "${PS3DEV}/ppu/bin/ppu-gcc")
  message(FATAL_ERROR "No ps3dev toolchain in '${PS3DEV}'. Set PS3DEV.")
endif()

set(CMAKE_C_COMPILER "${PS3DEV}/ppu/bin/ppu-gcc")
set(CMAKE_CXX_COMPILER "${PS3DEV}/ppu/bin/ppu-g++")
set(CMAKE_ASM_COMPILER "${PS3DEV}/ppu/bin/ppu-gcc")
set(CMAKE_AR "${PS3DEV}/ppu/bin/ppu-ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${PS3DEV}/ppu/bin/ppu-ranlib" CACHE FILEPATH "")

set(CMAKE_FIND_ROOT_PATH "${PS3DEV}/portlibs/ppu" "${PS3DEV}/ppu")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# -fsigned-char: "char" is unsigned on PowerPC, the engine expects x86.
# -fno-strict-aliasing: the engine reads the same memory as different types.
# -fomit-frame-pointer: librsx keeps its context in r31.
set(dark_ps3_flags "-mcpu=cell -mhard-float -ffunction-sections -fdata-sections -fsigned-char -fno-strict-aliasing -fno-math-errno -fno-trapping-math -fomit-frame-pointer -D__PS3__ -DDARK_PLATFORM_PS3")
set(CMAKE_C_FLAGS_INIT "${dark_ps3_flags}")
set(CMAKE_CXX_FLAGS_INIT "${dark_ps3_flags} -D_GLIBCXX11_USE_C99_STDIO")
set(CMAKE_ASM_FLAGS_INIT "-mcpu=cell -mregnames")
# Cache entries: CMake would append its own -O3 to the *_INIT variants.
set(CMAKE_C_FLAGS_RELEASE "-O2 -g1 -DNDEBUG" CACHE STRING "")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -g1 -DNDEBUG" CACHE STRING "")

include_directories(SYSTEM "${PS3DEV}/ppu/include" "${PS3DEV}/ppu/include/simdmath")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-mcpu=cell -mhard-float -L${PS3DEV}/ppu/lib -L${PS3DEV}/portlibs/ppu/lib -Wl,--gc-sections")
set(CMAKE_EXECUTABLE_SUFFIX ".elf")
