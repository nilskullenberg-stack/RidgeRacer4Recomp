cmake_minimum_required(VERSION 3.20)
project(RidgeRacer4Recomp C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp")
set(PSX_LAUNCHER OFF CACHE BOOL "" FORCE)
set(PSX_RECOMP_UI OFF CACHE BOOL "" FORCE)
if(EMSCRIPTEN)
  set(PSX_SDL_BACKEND SDL2 CACHE STRING "SDL backend" FORCE)
  set(PSX_ENABLE_VULKAN OFF)
  set(PSX_DEBUG_TOOLS OFF)
  set(PSX_NETPLAY OFF)

  # Use the SDK port for runtime compression. libchdr uses its own miniz.
  add_library(ZLIB::ZLIB INTERFACE IMPORTED)
  target_compile_options(ZLIB::ZLIB INTERFACE -sUSE_ZLIB=1)
  target_link_options(ZLIB::ZLIB INTERFACE -sUSE_ZLIB=1)
  option(R4_DISC_ONLY "Interpret game code from local disc files" OFF)
  if(R4_DISC_ONLY)
    set(PSXRECOMP_BIOS_STEMS "OpenBIOS")
  endif()
  include(web/runtime.cmake)
  foreach(cover IN ITEMS apex.webp paddock.webp)
    configure_file("web/${cover}" "${CMAKE_CURRENT_BINARY_DIR}/${cover}" COPYONLY)
  endforeach()
else()
  include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")
endif()
if(EMSCRIPTEN AND R4_DISC_ONLY)
  # Never link generated game shards or the personal dispatch table here.
  set(GAME_FULL "")
  set(GAME_DISPATCH "${CMAKE_CURRENT_SOURCE_DIR}/web/disc-dispatch.c")
else()
  file(GLOB GAME_FULL CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_full.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_full_*.c")
  file(GLOB GAME_DISPATCH "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_dispatch.c")
endif()
psxrecomp_add_runtime_target(psx-runtime
  GAME_GENERATED_FULL_C "${GAME_FULL}"
  GAME_GENERATED_DISPATCH_C "${GAME_DISPATCH}"
  BIOS_GENERATED_FULL_C "${CMAKE_CURRENT_SOURCE_DIR}/bios-generated/OpenBIOS_full.c"
  BIOS_GENERATED_DISPATCH_C "${CMAKE_CURRENT_SOURCE_DIR}/bios-generated/OpenBIOS_dispatch.c"
  WINDOW_TITLE "Ridge Racer 4 Recompiled"
  DEFAULT_GAME_CONFIG_PATH "game.toml"
)
target_compile_definitions(psx-runtime PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

if(EMSCRIPTEN)
  target_sources(psx-runtime PRIVATE web/scanout.c)
  set_target_properties(psx-runtime PROPERTIES OUTPUT_NAME index SUFFIX ".html")
  # Limit the substitutions to generated game shards. The runtime, BIOS and
  # dispatch table retain their original helper definitions and entry points.
  if(GAME_FULL)
    set_property(SOURCE ${GAME_FULL} APPEND PROPERTY COMPILE_OPTIONS
      "-include" "${CMAKE_CURRENT_SOURCE_DIR}/web/compiled-cpu.h")
  endif()
  # Embed the configured revision in Wasm so the player can identify a stale
  # build even when index.html is current. Source archives have no Git metadata.
  set(web_revision "local")
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(COMMAND git rev-parse --short=7 HEAD
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
      OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(revision MATCHES "^[0-9a-f]+$")
      set(web_revision "${revision}")
    endif()
  endif()
  set_property(SOURCE "${web_runtime}/src/main.cpp" APPEND PROPERTY
    COMPILE_DEFINITIONS "WEB_REVISION=\"${web_revision}\"")
  target_include_directories(psx-runtime PRIVATE "${PSXRECOMP_ROOT}/runtime/src")
  target_compile_options(psx-runtime PRIVATE -mbulk-memory -msimd128 -sUSE_SDL=2 $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
  target_link_options(psx-runtime PRIVATE
    # Generated functions can yield through interrupt checks and fiber swaps.
    -mbulk-memory -msimd128
    -sASYNCIFY -sASYNCIFY_STACK_SIZE=65536
    --shell-file "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
    "SHELL:--extern-pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/audio.js\""
    "SHELL:--extern-pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/presenter.js\""
    "SHELL:--extern-pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/worker-bridge.js\""
    "SHELL:--extern-pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/performance.js\""
    "SHELL:--extern-pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/disc-picker.js\""
    "SHELL:--extern-pre-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/worker-runtime.js\""
    "SHELL:--extern-post-js \"${CMAKE_CURRENT_SOURCE_DIR}/web/worker-end.js\""
    -sSTACK_SIZE=8388608 -sMINIFY_HTML=0
    -fexceptions -sUSE_SDL=2 -sUSE_WEBGL2=1 -sFULL_ES3=1 -sALLOW_MEMORY_GROWTH=1
    "SHELL:--preload-file \"${PSXRECOMP_BUNDLED_BIOS_SOURCE}@/${PSXRECOMP_BUNDLED_BIOS_PATH}\""
    "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/game.toml@/game.toml\"")
  set_property(TARGET psx-runtime APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/audio.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/worker-bridge.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/presenter.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/performance.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/disc-picker.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/worker-runtime.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/worker-end.js"
    "${PSXRECOMP_BUNDLED_BIOS_SOURCE}" "${CMAKE_CURRENT_SOURCE_DIR}/game.toml")
endif()
