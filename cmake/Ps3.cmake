# Helpers for PS3 targets: shaders and program files.
set(PS3_CGC "${PS3DEV}/bin/rsx-cgc")
set(PS3_BIN2S "${PS3DEV}/bin/bin2s")

# ps3_shaders(target file...): compiles .vcg/.fcg files and links them into the
# target. shaders/foo.vcg becomes the symbol foo_vpo, foo.fcg becomes foo_fpo.
function(ps3_shaders target)
  foreach(file IN LISTS ARGN)
    get_filename_component(name "${file}" NAME_WE)
    get_filename_component(extension "${file}" EXT)
    get_filename_component(source "${file}" ABSOLUTE)
    if(extension STREQUAL ".vcg")
      set(binary "${name}.vpo")
      set(profile rsx_vp)
    else()
      set(binary "${name}.fpo")
      set(profile rsx_fp)
    endif()
    set(directory "${CMAKE_CURRENT_BINARY_DIR}/shaders/${target}")
    file(MAKE_DIRECTORY "${directory}")
    add_custom_command(
      OUTPUT "${directory}/${binary}.s"
      COMMAND "${PS3_CGC}" -quiet -profile ${profile} -bin -o "${binary}" "${source}"
      COMMAND "${PS3_BIN2S}" -a 64 "${binary}" > "${binary}.s"
      DEPENDS "${source}"
      WORKING_DIRECTORY "${directory}"
      COMMENT "Shader ${file}"
      VERBATIM)
    target_sources(${target} PRIVATE "${directory}/${binary}.s")
    set_source_files_properties("${directory}/${binary}.s" PROPERTIES LANGUAGE ASM)
  endforeach()
endfunction()

# ps3_program(target): makes EBOOT.BIN (signed for the hard disk) and a plain
# .self (for the emulator) from the target's ELF file.
function(ps3_program target title title_id)
  set(content_id "UP0001-${title_id}_00-0000000000000000")
  set(directory "${CMAKE_CURRENT_BINARY_DIR}/${target}-app")
  file(MAKE_DIRECTORY "${directory}/USRDIR")
  add_custom_command(TARGET ${target} POST_BUILD
    COMMAND "${PS3DEV}/ppu/bin/ppu-strip" "$<TARGET_FILE:${target}>" -o "${directory}/stripped.elf"
    COMMAND "${PS3DEV}/bin/sprxlinker" "${directory}/stripped.elf"
    COMMAND "${PS3DEV}/bin/fself" "${directory}/stripped.elf" "${directory}/${target}.fake.self"
    COMMAND "${PS3DEV}/bin/make_self_npdrm" "${directory}/stripped.elf" "${directory}/USRDIR/EBOOT.BIN" "${content_id}" > /dev/null
    COMMAND "${PS3DEV}/bin/sfo" --title "${title}" --appid "${title_id}" -f "${PROJECT_SOURCE_DIR}/ps3/pkg/sfo.xml" "${directory}/PARAM.SFO"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/ps3/pkg/ICON0.PNG" "${directory}/ICON0.PNG"
    COMMENT "PS3 program ${target}"
    VERBATIM)
endfunction()
