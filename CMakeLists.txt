# =============================================================================
# SimTunes (Maxis, 1996) - static recompilation host (32-bit, MSVC x86)
#
#   py -3 tools/rebase.py && py -3 tools/catalog.py && py -3 run_lift.py
#   build.cmd                # vcvarsall amd64_x86 + CMake + Ninja -> build/simtunes.exe
#   build\simtunes.exe --run
# =============================================================================
cmake_minimum_required(VERSION 3.20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(simtunes C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "the host must be 32-bit: use build.cmd (vcvarsall amd64_x86)")
endif()
if(NOT MSVC)
  message(FATAL_ERROR "runtime/native32 is MSVC x86 inline assembly")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PCRECOMP "${CMAKE_SOURCE_DIR}/../pcrecomp" CACHE PATH "pcrecomp checkout")
# The window for softdd's fullscreen modes: pcrecomp's presenter (runtime/present).
include("${PCRECOMP}/cmake/pcrecomp_present.cmake")
option(PCRECOMP_GEN_OPT "optimise the generated C" ON)
include(${PCRECOMP}/cmake/pcrecomp_gen.cmake)

add_executable(simtunes
  src/runtime/host.c
  src/runtime/softdd.c
  ${PCRECOMP}/runtime/native32/native32.c
  ${PCRECOMP}/runtime/native32/modules32.c
  ${PCRECOMP}/runtime/recomp32/image_loader.c
  ${PCRECOMP}/runtime/recomp32/recomp_trace.c
)
set(ST_GEN_OPTIONS "/O1" CACHE STRING "extra compile options for the generated C (e.g. /O1)")
pcrecomp_gen_sources(simtunes OPTIONS ${ST_GEN_OPTIONS})
target_include_directories(simtunes PRIVATE
  src/runtime src/recomp/gen ${PCRECOMP}/runtime/native32 ${PCRECOMP}/runtime/recomp32)
target_compile_definitions(simtunes PRIVATE RECOMP_RETADDR=0u _CRT_SECURE_NO_WARNINGS
                                    RECOMP_FLAT_MEMORY RECOMP_LOCAL_REGS)
# Linked high and not relocatable, so the guest's 0x00400000..0x0068B000 (SIMTUNES.EXE)
# is free. /NXCOMPAT is load-bearing: a
# native call into guest code faults, and that fault is the callback
# trampoline. A 256 KB first stack (native32_hold_image); the guest runs on a
# 16 MB thread.
target_link_options(simtunes PRIVATE /BASE:0x70000000 /FIXED:NO /DYNAMICBASE:NO
                              /NXCOMPAT /LARGEADDRESSAWARE /STACK:0x40000
                              /MANIFESTUAC:NO)
set_source_files_properties(src/runtime/host.c src/runtime/softdd.c PROPERTIES COMPILE_OPTIONS "/W3")
pcrecomp_present(simtunes)
target_link_libraries(simtunes PRIVATE user32 gdi32 shell32 kernel32 advapi32 winmm ole32 uuid dxguid psapi dsound ddraw vfw32 version comctl32)

option(ST_TRACE "record a ring buffer of lifted function entries" OFF)
if(ST_TRACE)
  target_compile_definitions(simtunes PRIVATE RECOMP_TRACE=1)
endif()
