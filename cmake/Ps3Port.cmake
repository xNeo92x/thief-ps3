# Build of the PlayStation 3 port (cmake/ps3.toolchain.cmake).
enable_language(ASM)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_DL_LIBS "") # no shared libraries on the PS3
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# Everything written for the PS3, except for the engine's backends.
set(PS3_ENGINE_DIR "${PROJECT_SOURCE_DIR}/ps3/engine")

# std::mutex, std::condition_variable and std::thread, which the toolchain's
# C++ library lacks.
include_directories(BEFORE "${PROJECT_SOURCE_DIR}/ps3/include" "${PROJECT_SOURCE_DIR}/ps3/base")
# The toolchain's <limits.h> leaves it out.
add_compile_definitions(PATH_MAX=1024)

# The engine's warnings and mono output go to the log and the console.
option(PS3_MESSAGES "Print the engine's warnings" ON)
if(PS3_MESSAGES)
  add_compile_definitions(WARN_ON)
endif()

# Prints every place that uses an unaligned pointer (ps3/base/ps3_checks.cpp).
# For a build of its own: PS3_BUILD=build-align tools/ps3/build.sh thief2
option(PS3_CHECK_ALIGNMENT "Find unaligned accesses" OFF)
if(PS3_CHECK_ALIGNMENT)
  # Every check adds a word to the table of contents, which is limited to 64 KB.
  add_compile_options(-fsanitize=alignment -g -mminimal-toc)
  # Some field tables (h/diskorder.h) are only mentioned in code that the
  # optimizer removes, but not from this build.
  add_link_options(-Wl,--unresolved-symbols=ignore-all)
endif()

# Prints every place that reads or writes beyond the end of an array, or shifts by too
# many bits (ps3/base/ps3_checks.cpp).
# For a build of its own: PS3_BUILD=build-bounds tools/ps3/build.sh thief2
option(PS3_CHECK_BOUNDS "Find accesses beyond arrays" OFF)
if(PS3_CHECK_BOUNDS)
  add_compile_options(-fsanitize=bounds,shift-exponent -g -mminimal-toc)
endif()

# Memory that is never freed: "!leaks" on the console (ps3/base/ps3_leaks.c).
# For a build of its own: PS3_BUILD=build-leaks tools/ps3/build.sh thief2
option(PS3_FIND_LEAKS "Remember who allocates memory" OFF)
if(PS3_FIND_LEAKS)
  add_compile_definitions(PS3_FIND_LEAKS)
endif()

# Small blocks for the engine: ps3/base/ps3_small.cpp
add_link_options(LINKER:--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=memalign,--wrap=free)

# How long the parts of a frame take: "!zones" on the console
# (ps3/base/ps3_profile.h).
# For a build of its own: PS3_BUILD=build-profile tools/ps3/build.sh thief2
option(PS3_PROFILE "Measure the engine's zones" OFF)
if(PS3_PROFILE)
  add_compile_definitions(PS3_PROFILE)
endif()

# ---- Third-party libraries -------------------------------------------------

set(DARK_ENABLE_SQUIRREL OFF CACHE BOOL "Only fan missions need it" FORCE)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Bison.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Zlib.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/LibPng.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Squirrel.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/OggVorbis.cmake")

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)

# ---- Engine ----------------------------------------------------------------

# Without a profiler Tracy's header only defines empty macros.
add_library(dark_profiling INTERFACE)
if(PS3_PROFILE)
  target_include_directories(dark_profiling INTERFACE "${PROJECT_SOURCE_DIR}/ps3/profile")
else()
  target_include_directories(dark_profiling SYSTEM INTERFACE
    "${PROJECT_SOURCE_DIR}/3rdparty/tracy/public")
endif()
add_library(dark_sanitizers INTERFACE)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/EngineConfig.cmake")

add_subdirectory(ps3)
# The engine calculates like the PC version: no fused multiply-add. The physics
# has code like sqrt(r * r - a * a) with a <= r, which is never negative with
# rounded products, but is with a fused one. Our own code may use it.
add_compile_options(-ffp-contract=off)
add_subdirectory(libsrc)
add_subdirectory(src)
# A float at an address that is not a multiple of four ends the thread on the
# PS3. GCC respects that in packed structures behind a pointer, but neither in
# those on the stack nor after a memcpy(), unless it is told that the machine has
# no unaligned accesses at all. tools/ps3/checkfloats.py finds the files that need
# it.
set_source_files_properties("${PROJECT_SOURCE_DIR}/libsrc/mp/mpinit.c"
  TARGET_DIRECTORY dark_mp PROPERTIES COMPILE_OPTIONS "-mstrict-align")
set_source_files_properties(
  "${PROJECT_SOURCE_DIR}/src/framewrk/netmsg.cpp"
  "${PROJECT_SOURCE_DIR}/src/sim/ghostrcv.cpp" "${PROJECT_SOURCE_DIR}/src/sim/ghostsnd.cpp"
  TARGET_DIRECTORY dark_game_core PROPERTIES COMPILE_OPTIONS "-mstrict-align")
if(PS3_CHECK_ALIGNMENT)
  # Too many checks for the table of contents of one file.
  set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/src/ai/aiprrngd.cpp" "${PROJECT_SOURCE_DIR}/src/ai/aiprcore.cpp"
    TARGET_DIRECTORY dark_game_core PROPERTIES COMPILE_OPTIONS "-fno-sanitize=alignment")
endif()
