add_library(dark_lgd3d STATIC
  legacy_driver.cpp
  legacy_textures.cpp
  legacy_primitives.c
  legacy_texture_manager.c
)
dark_configure_library(dark_lgd3d)

if(PS3)
  target_sources(dark_lgd3d PRIVATE
    "${PS3_ENGINE_DIR}/ps3_light.c"
    "${PS3_ENGINE_DIR}/ps3_mesh.cpp"
    "${PS3_ENGINE_DIR}/ps3_render.cpp"
    "${PS3_ENGINE_DIR}/ps3_scene.cpp")
  include("${PROJECT_SOURCE_DIR}/cmake/Ps3.cmake")
  set(shader_directory "${PROJECT_SOURCE_DIR}/ps3/shaders")
  ps3_shaders(dark_lgd3d
    "${shader_directory}/model.vcg"
    "${shader_directory}/model.fcg"
    "${shader_directory}/scene.vcg"
    "${shader_directory}/scene_color.fcg"
    "${shader_directory}/scene_color_fog.fcg"
    "${shader_directory}/scene_texture.fcg"
    "${shader_directory}/scene_texture_fog.fcg"
    "${shader_directory}/scene_light.fcg"
    "${shader_directory}/scene_light_fog.fcg"
    "${shader_directory}/sky.vcg"
    "${shader_directory}/sky.fcg"
    "${shader_directory}/sprite.vcg"
    "${shader_directory}/sprite.fcg"
    "${shader_directory}/world.vcg"
    "${shader_directory}/world.fcg"
    "${shader_directory}/world_fog.fcg")
  target_link_libraries(dark_lgd3d PUBLIC ps3_gfx)
  return()
endif()

target_sources(dark_lgd3d PRIVATE
  vulkan.cpp
  vulkan_context.cpp
  vulkan_render_backend.cpp
  vulkan_scene_renderer.cpp
)

target_link_libraries(dark_lgd3d PRIVATE Vulkan::Vulkan)
if(ANDROID)
  target_include_directories(dark_lgd3d SYSTEM PRIVATE
    "${DARK_VULKAN_HEADERS_SOURCE}/include")
endif()
if(DEFINED DARK_VULKAN_SHADER_DIR)
  target_compile_definitions(dark_lgd3d PRIVATE
    DARK_VULKAN_SHADER_DIR="${DARK_VULKAN_SHADER_DIR}")
endif()
if(TARGET dark_vulkan_shaders)
  add_dependencies(dark_lgd3d dark_vulkan_shaders)
endif()
