# Phantom Hourglass: the recompiled game (ph_game, from the player's ROM) and the program (PhantomHourglass).
# PH_CONFIG_CODE is selected and validated from scripts/game.json by the root project.
# The engine's frontend files (engine/frontend/src), shared by the games; this folder's src/ is the game's own.
set(NTR_ENGINE_SRC ${NTR_ENGINE_DIR}/frontend/src)
set(PH_CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/config/${PH_CONFIG_CODE})
if(PH_ROM)
  message(STATUS "Phantom Hourglass config: ${PH_CONFIG_CODE} (${PH_CONFIG})")
endif()
# The version and commit the program shows (menu header, window title): "v0.1.0 (abc1234)", "-dirty" with local changes.
execute_process(COMMAND git rev-parse --short=7 HEAD WORKING_DIRECTORY ${NTR_REPO_DIR}
                OUTPUT_VARIABLE PH_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
execute_process(COMMAND git status --porcelain --untracked-files=no WORKING_DIRECTORY ${NTR_REPO_DIR}
                OUTPUT_VARIABLE PH_GIT_DIRTY OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT PH_GIT_COMMIT)
  set(PH_GIT_COMMIT "unknown")
elseif(PH_GIT_DIRTY)
  string(APPEND PH_GIT_COMMIT "-dirty")
endif()
# CI passes -DPH_VERSION from the release tag (v0.2.1 -> 0.2.1), so the exe says what the Release says; local builds
# show the project's version.
set(PH_VERSION "${PROJECT_VERSION}" CACHE STRING "Version the program shows (CI: the release tag)")
set(PH_BUILD_LABEL "v${PH_VERSION} (${PH_GIT_COMMIT})")

# The game's identity for the engine's frontend files (engine/frontend/src/game_info.hpp.in -> generated/game_info.hpp),
# scripts/game.json: title, log tag, repository, and the app package (JNI names, module file names).
string(JSON NTR_GAME_TITLE GET "${PH_GAME_METADATA}" name)
string(JSON NTR_LOG_TAG GET "${PH_GAME_METADATA}" logTag)
string(JSON NTR_REPORT_REPO GET "${PH_GAME_METADATA}" github)
string(JSON ntr_package GET "${PH_GAME_METADATA}" package)
string(REGEX REPLACE "^.*[.]" "" NTR_GAME_SHORT "${ntr_package}")      # com.phrecomp.ph -> ph
configure_file(${NTR_ENGINE_SRC}/game_info.hpp.in ${CMAKE_CURRENT_BINARY_DIR}/generated/game_info.hpp @ONLY)
include_directories(${CMAKE_CURRENT_BINARY_DIR}/generated)
if(EXISTS ${NTR_REPO_DIR}/.git)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${NTR_REPO_DIR}/.git)
endif()

# Embedded HD font (Inter Bold, SIL OFL 1.1) for optional vector text rendering.
set(PH_HD_FONT_SRC ${CMAKE_CURRENT_BINARY_DIR}/hd_font_data.cpp)
add_custom_command(
  OUTPUT ${PH_HD_FONT_SRC}
  COMMAND ${CMAKE_COMMAND}
          -D INPUT=${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf
          -D OUTPUT=${PH_HD_FONT_SRC} -D NS=ph
          -P ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
  DEPENDS ${NTR_ENGINE_DIR}/frontend/res/fonts/Inter-Bold.ttf ${NTR_ENGINE_DIR}/cmake/EmbedFont.cmake
  COMMENT "Embedding HD font (Inter-Bold.ttf)"
  VERBATIM)

# ---- Nintendo Switch (.nro): static game module from PC's recomp_generated + libnx/EGL/Mesa shim ----
if(SWITCH)
  set(PH_GENERATED_DIR "" CACHE PATH "The recomp_generated folder of a PC build")
  include(${NTR_ENGINE_DIR}/cmake/SwitchGame.cmake)
  ntr_add_switch_game(
    TARGET PhantomHourglass
    GAME_LIB ph_game
    GENERATED_DIR "${PH_GENERATED_DIR}"
    TITLE "The Legend of Zelda: Phantom Hourglass"
    AUTHOR "PH-Recomp"
    VERSION "${PH_VERSION}"
    LABEL_DEFINE PH_BUILD_LABEL
    BUILD_LABEL "${PH_BUILD_LABEL}"
    APP_DIR "sdmc:/switch/PhantomHourglass/"
    SOURCES
      src/main.cpp ${NTR_ENGINE_SRC}/pad_input.cpp ${NTR_ENGINE_SRC}/game_module.cpp src/ph_game.cpp src/ph_hooks.cpp
      src/ph_stick.cpp src/ph_temple.cpp src/ph_warp.cpp src/ph_dev.cpp ${NTR_ENGINE_SRC}/dev_menu.cpp
      ${NTR_ENGINE_SRC}/save_sink.cpp ${NTR_ENGINE_SRC}/dev_save.cpp ${NTR_ENGINE_SRC}/dev_states.cpp src/ph_text.cpp
      ${PH_HD_FONT_SRC} ${NTR_ENGINE_SRC}/png.cpp ${NTR_ENGINE_SRC}/gl_present.cpp src/menu.cpp src/achievements.cpp
      ${NTR_ENGINE_SRC}/log_file.cpp ${NTR_ENGINE_SRC}/perf_log.cpp ${NTR_ENGINE_SRC}/bug_report.cpp
      ${NTR_ENGINE_SRC}/cpu_info.cpp ${NTR_ENGINE_SRC}/button_map.cpp ${NTR_ENGINE_SRC}/touch_seq.cpp
      ${NTR_ENGINE_SRC}/aim_hud.cpp ${NTR_ENGINE_SRC}/stroke.cpp ${NTR_ENGINE_SRC}/item_aim.cpp
      ${NTR_ENGINE_SRC}/vehicle_input.cpp ${NTR_ENGINE_SRC}/touch_zones.cpp ${NTR_ENGINE_SRC}/vehicle_binds.cpp
      src/ph_actions.cpp src/ph_aim.cpp src/ph_boat.cpp src/ph_pad_hooks.cpp
  )
  return()
endif()

# ---- the recompiled game: built only with PH_ROM (it is generated from the player's own ROM, never committed) ----
if(PH_ROM)
  set(PH_GEN_DIR ${CMAKE_BINARY_DIR}/recomp_generated)
  # ntr-recomp writes func_table.c and 64 shards funcs_000.c .. funcs_063.c (plus funcs.h).
  set(PH_GEN_SOURCES ${PH_GEN_DIR}/func_table.c)
  foreach(i RANGE 63)
    if(i LESS 10)
      set(n "00${i}")
    else()
      set(n "0${i}")
    endif()
    list(APPEND PH_GEN_SOURCES ${PH_GEN_DIR}/funcs_${n}.c)
  endforeach()

  add_custom_command(
    OUTPUT ${PH_GEN_SOURCES} ${PH_GEN_DIR}/funcs.h
    COMMAND ntr-recomp --rom "${PH_ROM}" --config "${PH_CONFIG}" --out "${PH_GEN_DIR}"
            --report "${CMAKE_BINARY_DIR}/recomp_report.txt"
    DEPENDS ntr-recomp ${PH_CONFIG}/functions.txt ${PH_CONFIG}/hooks.txt ${PH_CONFIG}/regions.txt "${PH_ROM}"
    COMMENT "Recompiling the game's code from your ROM"
    VERBATIM)
  # Only the C (what the Android build needs): cmake --build --preset release --target ph_generate
  add_custom_target(ph_generate DEPENDS ${PH_GEN_SOURCES} ${PH_GEN_DIR}/funcs.h)

  # A freestanding shared library: the runtime's services reach it through a table when it is loaded (ntr/recomp.h).
  add_library(ph_game MODULE ${PH_GEN_SOURCES})
  if(APPLE)
    set_target_properties(ph_game PROPERTIES SUFFIX ".dylib")
  endif()
  target_include_directories(ph_game PRIVATE ${PH_GEN_DIR} ${NTR_ENGINE_DIR}/runtime/include)
  target_compile_definitions(ph_game PRIVATE NTR_GAME_MODULE=1)
  set_target_properties(ph_game PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    C_VISIBILITY_PRESET hidden)
  set(PH_GAME_OPT "" CACHE STRING "Optimization flag for the recompiled game (default /O1 or -O1)")
  if(MSVC)
    if(NOT PH_GAME_OPT)
      set(PH_GAME_OPT /O1)
    endif()
    target_compile_options(ph_game PRIVATE /w /GS- /Zl ${PH_GAME_OPT})
    target_link_options(ph_game PRIVATE /NODEFAULTLIB /NOENTRY)
  else()
    if(NOT PH_GAME_OPT)
      set(PH_GAME_OPT -O1)
    endif()
    target_compile_options(ph_game PRIVATE -w -ffreestanding -fno-stack-protector ${PH_GAME_OPT})
    if(NOT APPLE)
      target_link_options(ph_game PRIVATE -nostdlib)
    endif()
  endif()
else()
  message(STATUS "PH_ROM not set: building the program only (it needs ph_game next to it to play)")
endif()

# ---- the program ----
add_executable(PhantomHourglass src/main.cpp ${NTR_ENGINE_SRC}/pad_input.cpp ${NTR_ENGINE_SRC}/game_module.cpp src/ph_game.cpp src/ph_hooks.cpp src/ph_stick.cpp src/ph_temple.cpp src/ph_warp.cpp src/ph_dev.cpp ${NTR_ENGINE_SRC}/dev_menu.cpp ${NTR_ENGINE_SRC}/save_sink.cpp ${NTR_ENGINE_SRC}/dev_save.cpp ${NTR_ENGINE_SRC}/dev_states.cpp src/ph_text.cpp
               ${PH_HD_FONT_SRC} ${NTR_ENGINE_SRC}/png.cpp ${NTR_ENGINE_SRC}/gl_present.cpp src/menu.cpp src/achievements.cpp
               ${NTR_ENGINE_SRC}/log_file.cpp ${NTR_ENGINE_SRC}/perf_log.cpp ${NTR_ENGINE_SRC}/bug_report.cpp ${NTR_ENGINE_SRC}/cpu_info.cpp ${NTR_ENGINE_SRC}/button_map.cpp ${NTR_ENGINE_SRC}/touch_seq.cpp ${NTR_ENGINE_SRC}/aim_hud.cpp ${NTR_ENGINE_SRC}/stroke.cpp ${NTR_ENGINE_SRC}/item_aim.cpp ${NTR_ENGINE_SRC}/vehicle_input.cpp ${NTR_ENGINE_SRC}/touch_zones.cpp ${NTR_ENGINE_SRC}/vehicle_binds.cpp src/ph_actions.cpp src/ph_aim.cpp src/ph_boat.cpp src/ph_pad_hooks.cpp)
target_compile_definitions(PhantomHourglass PRIVATE "PH_BUILD_LABEL=\"${PH_BUILD_LABEL}\"" "NTR_BUILD_LABEL=\"${PH_BUILD_LABEL}\"")
target_include_directories(PhantomHourglass PRIVATE src ${NTR_ENGINE_SRC} ${NTR_ENGINE_DIR}/third_party/stb)
set_target_properties(PhantomHourglass PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
ntr_dev_save(PhantomHourglass)  # (developer builds: a save for the dev sandbox, cmake/DevSave.cmake)
if(PH_ROM)
  add_dependencies(PhantomHourglass ph_game)  # (built together, next to the program)
endif()
target_link_libraries(PhantomHourglass PRIVATE ntr_runtime ntr_common SDL3::SDL3-static)

set(PH_DATA_NAME "" CACHE STRING "PC data folder name under %APPDATA%\\PH-Recomp (empty: PhantomHourglass; test builds: their own)")
if(PH_DATA_NAME)
  target_compile_definitions(PhantomHourglass PRIVATE "PH_DATA_NAME=\"${PH_DATA_NAME}\"")
endif()
if(APPLE)
  # Apple's ld64 resolves circular dependencies between static libraries automatically.
  target_link_libraries(PhantomHourglass PRIVATE ntr_runtime melonds_core)
elseif(NOT MSVC)
  # melonDS calls the Platform:: functions ntr_runtime defines and ntr_runtime calls melonDS: rescan them (GNU ld).
  target_link_libraries(PhantomHourglass PRIVATE "$<LINK_GROUP:RESCAN,ntr_runtime,melonds_core>")
endif()
if(WIN32)
  enable_language(RC)
  target_sources(PhantomHourglass PRIVATE ${NTR_ENGINE_DIR}/frontend/app.rc)
  set_source_files_properties(${NTR_ENGINE_DIR}/frontend/app.rc PROPERTIES
    OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(PhantomHourglass PRIVATE opengl32 user32 advapi32 shell32 ws2_32 iphlpapi)
  # A windowed program (no console window behind it); its output still goes to a redirected stdout/stderr.
  if(MSVC)
    target_link_options(PhantomHourglass PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
  else()
    target_link_options(PhantomHourglass PRIVATE -mwindows)
  endif()
endif()
