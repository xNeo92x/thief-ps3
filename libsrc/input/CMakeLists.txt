add_library(dark_input STATIC
  $<IF:$<BOOL:${PS3}>,${PS3_ENGINE_DIR}/ps3_gamepad.cpp,gamepad.cpp>
  guids.c
  input.cpp
  inpinit.c
  kbasctab.cpp
  kbcntry.c
)
dark_configure_library(dark_input)
