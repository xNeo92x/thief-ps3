add_library(dark_gameshel STATIC
  gameshell.cpp
  $<IF:$<BOOL:${PS3}>,${PS3_ENGINE_DIR}/ps3_events.cpp,sdl_events.cpp>
)
dark_configure_library(dark_gameshel)
