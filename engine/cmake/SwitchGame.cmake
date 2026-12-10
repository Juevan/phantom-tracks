# Shared Nintendo Switch (.nro) build target helper for Phantom Tracks games.
function(ntr_add_switch_game)
  cmake_parse_arguments(SW "" "TARGET;GAME_LIB;GENERATED_DIR;TITLE;AUTHOR;VERSION;LABEL_DEFINE;BUILD_LABEL;APP_DIR" "SOURCES" ${ARGN})
  if(NOT EXISTS "${SW_GENERATED_DIR}/func_table.c")
    message(FATAL_ERROR "${SW_GAME_LIB} GENERATED_DIR ('${SW_GENERATED_DIR}') must contain func_table.c")
  endif()

  file(GLOB sw_shards CONFIGURE_DEPENDS "${SW_GENERATED_DIR}/funcs_*.c")
  add_library(${SW_GAME_LIB} STATIC "${SW_GENERATED_DIR}/func_table.c" ${sw_shards})
  target_include_directories(${SW_GAME_LIB} PRIVATE "${SW_GENERATED_DIR}" "${NTR_ENGINE_DIR}/runtime/include")
  target_compile_definitions(${SW_GAME_LIB} PRIVATE NTR_GAME_MODULE=1)
  target_compile_options(${SW_GAME_LIB} PRIVATE -w -ffreestanding -fno-stack-protector -O3 -fomit-frame-pointer)
  target_compile_options(ntr_runtime PRIVATE -O3)
  target_compile_options(melonds_core PRIVATE -O3)
  target_compile_options(melonds_teakra PRIVATE -O3)

  add_executable(${SW_TARGET}
    "${NTR_ENGINE_DIR}/frontend/switch/sdl3_switch.cpp"
    ${SW_SOURCES})
  target_compile_definitions(${SW_TARGET} PRIVATE
    "${SW_LABEL_DEFINE}=\"${SW_BUILD_LABEL}\""
    "NTR_BUILD_LABEL=\"${SW_BUILD_LABEL}\""
    "PH_SWITCH_APP_DIR=\"${SW_APP_DIR}\"")
  target_include_directories(${SW_TARGET} BEFORE PRIVATE "${NTR_ENGINE_DIR}/frontend/switch/include")
  target_include_directories(${SW_TARGET} PRIVATE src "${NTR_ENGINE_SRC}" "${NTR_ENGINE_DIR}/third_party/stb"
                             /opt/devkitpro/portlibs/switch/include /opt/devkitpro/libnx/include)
  target_link_directories(${SW_TARGET} PRIVATE /opt/devkitpro/portlibs/switch/lib /opt/devkitpro/libnx/lib)
  target_compile_options(${SW_TARGET} PRIVATE -O2)
  target_link_libraries(${SW_TARGET} PRIVATE
    ${SW_GAME_LIB}
    ntr_runtime melonds_core ntr_runtime
    ntr_common
    EGL glapi drm_nouveau nx m pthread)

  set(sw_icon "${CMAKE_CURRENT_BINARY_DIR}/icon.jpg")
  set(sw_nacp "${CMAKE_CURRENT_BINARY_DIR}/${SW_TARGET}.nacp")
  set(sw_nro "${CMAKE_CURRENT_BINARY_DIR}/${SW_TARGET}.nro")
  add_custom_command(OUTPUT "${sw_icon}"
    COMMAND python3 -c "from PIL import Image; im = Image.open('${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico').convert('RGB').resize((256, 256)); im.save('${sw_icon}', 'JPEG', quality=95)"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico"
    COMMENT "Converting app.ico to 256x256 JPEG for Switch NRO"
    VERBATIM)
  add_custom_command(OUTPUT "${sw_nacp}"
    COMMAND /opt/devkitpro/tools/bin/nacptool --create "${SW_TITLE}" "${SW_AUTHOR}" "${SW_VERSION}" "${sw_nacp}"
    COMMENT "Creating ${SW_TARGET}.nacp"
    VERBATIM)
  add_custom_command(OUTPUT "${sw_nro}"
    COMMAND /opt/devkitpro/tools/bin/elf2nro $<TARGET_FILE:${SW_TARGET}> ${sw_nro} --icon=${sw_icon} --nacp=${sw_nacp}
    DEPENDS ${SW_TARGET} "${sw_icon}" "${sw_nacp}"
    COMMENT "Building ${SW_TARGET}.nro"
    VERBATIM)
  add_custom_target(${SW_TARGET}_nro ALL DEPENDS "${sw_nro}")
endfunction()
