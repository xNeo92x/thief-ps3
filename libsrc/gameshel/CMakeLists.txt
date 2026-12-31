add_library(dark_gameshel STATIC
  gameshell.cpp
  $<IF:$<BOOL:${PS3}>,${PS3_ENGINE_DIR}/ps3_events.cpp,sdl_events.cpp>
)
dark_configure_library(dark_gameshel)

if(PS3 AND DARK_TEST_COMMANDS)
  set_source_files_properties(${PS3_ENGINE_DIR}/ps3_events.cpp
    PROPERTIES COMPILE_DEFINITIONS DARK_TEST_COMMANDS)
endif()
