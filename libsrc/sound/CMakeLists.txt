add_library(dark_sound STATIC
  factory.cpp
  fade.cpp
  lgsndid.cpp
  mixer.cpp
  $<IF:$<BOOL:${PS3}>,${PS3_ENGINE_DIR}/ps3_sound.cpp,openal.cpp>
  $<$<NOT:$<BOOL:${PS3}>>:openal_loader.cpp>
  platform.cpp
  sample.cpp
  sndfmt.cpp
  timelog.cpp
  volconv.cpp
)
dark_configure_library(dark_sound)
if(PS3)
  target_link_libraries(dark_sound PUBLIC ps3_sound_out)
endif()
