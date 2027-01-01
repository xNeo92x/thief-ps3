# Everything written for the PS3.
include("${PROJECT_SOURCE_DIR}/cmake/Ps3.cmake")

add_library(ps3_base STATIC
  base/ps3_checks.cpp
  base/ps3_crash.cpp
  base/ps3_log.cpp
  base/ps3_memory.c
  base/ps3_small.cpp
  base/ps3_stdio.c
  base/ps3_system.cpp
  base/ps3_thread.cpp
  base/ps3_watch.cpp)
if(PS3_FIND_LEAKS)
  target_sources(ps3_base PRIVATE base/ps3_leaks.c)
endif()
if(PS3_PROFILE)
  target_sources(ps3_base PRIVATE base/ps3_profile.cpp)
endif()
target_include_directories(ps3_base PUBLIC base)
# These functions must not be turned into calls of themselves.
set_source_files_properties(base/ps3_memory.c PROPERTIES
  COMPILE_OPTIONS "-fno-builtin;-fno-tree-loop-distribute-patterns")
target_compile_options(ps3_base PRIVATE -Wall -fno-sanitize=all)
target_link_libraries(ps3_base PUBLIC lv2dbg net sysutil sysmodule io rt lv2 m)

add_library(ps3_gfx STATIC
  gfx/debug_text.cpp
  gfx/rsx_device.cpp)
target_include_directories(ps3_gfx PUBLIC gfx)
target_compile_options(ps3_gfx PRIVATE -Wall)
ps3_shaders(ps3_gfx shaders/basic.vcg shaders/basic_color.fcg shaders/basic_texture.fcg)
target_link_libraries(ps3_gfx PUBLIC ps3_base rsx gcm_sys sysutil simdmath)

add_library(ps3_sound_out STATIC sound/sound_out.cpp)
target_include_directories(ps3_sound_out PUBLIC sound)
target_compile_options(ps3_sound_out PRIVATE -Wall)
ps3_spu_program(ps3_sound_out spu_mixer sound/spu_mixer.c sound/spu_reverb.h sound/mix.h)
target_link_libraries(ps3_sound_out PUBLIC ps3_base audio sysmodule lv2)

add_executable(ps3_hwtest hwtest/main.cpp hwtest/sound_test.cpp)
target_compile_options(ps3_hwtest PRIVATE -Wall)
ps3_shaders(ps3_hwtest shaders/test_lightmap.fcg)
target_link_libraries(ps3_hwtest PRIVATE ps3_gfx ps3_sound_out ps3_base)
ps3_program(ps3_hwtest "Thief Gold hardware test" THGD00001)
