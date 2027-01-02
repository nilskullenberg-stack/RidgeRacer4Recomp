# Patch disposable build-tree copies only. Reconfigure when upstream or the
# patch changes, and fail if the pinned runtime no longer matches.
find_program(PSX_PATCH patch REQUIRED)
set(web_runtime "${CMAKE_CURRENT_BINARY_DIR}/web-runtime")
configure_file("${CMAKE_CURRENT_LIST_DIR}/present-cache.h" "${web_runtime}/src/present-cache.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/interp-alu.h" "${web_runtime}/src/interp-alu.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/movie-row.h" "${web_runtime}/src/movie-row.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/movie-timing.h" "${web_runtime}/src/movie-timing.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/hires.h" "${web_runtime}/src/hires.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/detail.h" "${web_runtime}/src/detail.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/stretch.h" "${web_runtime}/src/stretch.h" COPYONLY)
set(web_patch "${CMAKE_CURRENT_LIST_DIR}/runtime.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${web_patch}")
set(web_sources spu.c cdrom.c gte.cpp psx_cycles.c main.cpp interrupts.c memory.c gpu.c gpu_sw_renderer.c dirty_ram_interp.c mdec.c frame_pacing.c host_time.c crash_trace.c
    debug_server.c overlay_capture.c gpu_gl_renderer.c)
configure_file("${PSXRECOMP_ROOT}/runtime/runtime.cmake"
               "${web_runtime}/runtime.cmake" COPYONLY)
configure_file("${PSXRECOMP_ROOT}/runtime/src/gpu_sw_edges.h"
               "${web_runtime}/src/gpu_sw_edges.h" COPYONLY)
configure_file("${PSXRECOMP_ROOT}/runtime/src/recomp_audio_drc.h"
               "${web_runtime}/src/recomp_audio_drc.h" COPYONLY)
foreach(source IN LISTS web_sources)
  configure_file("${PSXRECOMP_ROOT}/runtime/src/${source}"
                 "${web_runtime}/src/${source}" COPYONLY)
endforeach()
execute_process(COMMAND "${PSX_PATCH}" -p1 --batch --forward --fuzz=0
                INPUT_FILE "${web_patch}" WORKING_DIRECTORY "${web_runtime}"
                COMMAND_ERROR_IS_FATAL ANY)
include("${web_runtime}/runtime.cmake")
foreach(source IN LISTS web_sources)
  list(REMOVE_ITEM PSXRECOMP_RUNTIME_SOURCES "${PSXRECOMP_ROOT}/runtime/src/${source}")
  list(APPEND PSXRECOMP_RUNTIME_SOURCES "${web_runtime}/src/${source}")
endforeach()

# wasm32 has no POSIX ucontext. Keep the existing scheduler and fiber ABI.
list(REMOVE_ITEM PSXRECOMP_RUNTIME_SOURCES "${PSXRECOMP_ROOT}/runtime/src/psx_fiber.c")
list(APPEND PSXRECOMP_RUNTIME_SOURCES "${CMAKE_CURRENT_LIST_DIR}/psx_fiber.c")

# Select the decoder's checked SSE2 kernels via Emscripten's Wasm SIMD headers.
set_property(SOURCE "${web_runtime}/src/mdec.c" APPEND PROPERTY COMPILE_OPTIONS -msse2)

if(R4_DISC_ONLY)
  # The BIOS dispatcher still needs the disc adapter. The RAM interpreter
  # has no generated game functions to probe or call back into.
  set_property(SOURCE "${web_runtime}/src/memory.c" APPEND PROPERTY
    COMPILE_DEFINITIONS R4_DISC_ONLY=1)
  set_property(SOURCE "${web_runtime}/src/dirty_ram_interp.c" APPEND PROPERTY
    COMPILE_OPTIONS -UPSX_HAS_GAME_DISPATCH)
  set_property(SOURCE "${web_runtime}/src/dirty_ram_interp.c" APPEND PROPERTY
    COMPILE_DEFINITIONS R4_DISC_ONLY=1)
  set_property(SOURCE "${web_runtime}/src/main.cpp" APPEND PROPERTY COMPILE_DEFINITIONS R4_DISC_ONLY=1)

  # Optimize the disc interpreter together with its timing, cache and memory
  # helpers. Leave generated BIOS shards and frontend libraries out of LTO.
  set_property(SOURCE
    "${web_runtime}/src/dirty_ram_interp.c"
    "${web_runtime}/src/psx_cycles.c"
    "${web_runtime}/src/interrupts.c"
    "${web_runtime}/src/memory.c"
    "${web_runtime}/src/gpu.c"
    "${PSXRECOMP_ROOT}/runtime/src/pgxp.cpp"
    "${PSXRECOMP_ROOT}/runtime/src/psx_icache.c"
    "${PSXRECOMP_ROOT}/runtime/src/overlay_loader.c"
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Release>:-flto>")
endif()
