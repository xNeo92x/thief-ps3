add_library(dark_dispdev STATIC
  dispbase.cpp
  display.cpp
)
dark_configure_library(dark_dispdev)

if(PS3)
  target_sources(dark_dispdev PRIVATE "${PS3_ENGINE_DIR}/ps3_window.cpp")
  return()
endif()

target_sources(dark_dispdev PRIVATE
  sdl_window.cpp
  sdl_vulkan.cpp
)
target_link_libraries(dark_dispdev PUBLIC Vulkan::Vulkan)
if(ANDROID)
  target_include_directories(dark_dispdev SYSTEM PRIVATE
    "${DARK_VULKAN_HEADERS_SOURCE}/include")
endif()
