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
  include(web/runtime.cmake)
else()
  include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")
endif()
file(GLOB GAME_FULL CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_full.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_full_*.c")
file(GLOB GAME_DISPATCH "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_dispatch.c")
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
  set_target_properties(psx-runtime PROPERTIES OUTPUT_NAME index SUFFIX ".html")
  target_include_directories(psx-runtime PRIVATE "${PSXRECOMP_ROOT}/runtime/src")
  target_compile_options(psx-runtime PRIVATE -mbulk-memory -msimd128 -sUSE_SDL=2 $<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
  target_link_options(psx-runtime PRIVATE
    # Keep runtime waits, disc selection and fiber swaps instrumented.
    -mbulk-memory -msimd128
    -sASYNCIFY -sASYNCIFY_STACK_SIZE=65536
    "-sASYNCIFY_REMOVE=bc_80*,func_80*"
    --shell-file "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
    --pre-js "${CMAKE_CURRENT_SOURCE_DIR}/web/disc-picker.js"
    -sSTACK_SIZE=8388608 -sMINIFY_HTML=0
    -fexceptions -sUSE_SDL=2 -sUSE_WEBGL2=1 -sFULL_ES3=1 -sALLOW_MEMORY_GROWTH=1
    "SHELL:--preload-file \"${PSXRECOMP_BUNDLED_BIOS_SOURCE}@/${PSXRECOMP_BUNDLED_BIOS_PATH}\""
    "SHELL:--preload-file \"${CMAKE_CURRENT_SOURCE_DIR}/game.toml@/game.toml\"")
  set_property(TARGET psx-runtime APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/disc-picker.js"
    "${PSXRECOMP_BUNDLED_BIOS_SOURCE}" "${CMAKE_CURRENT_SOURCE_DIR}/game.toml")
endif()
