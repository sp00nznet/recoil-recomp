# =============================================================================
# Recoil - static recompilation host (32-bit, MSVC or clang-cl x86, on
# pcrecomp's runtime/native32)
#
#   py -3 tools/catalog.py && py -3 run_lift.py   # -> src/recomp/gen/
#   build.cmd                # vcvarsall amd64_x86 + CMake + Ninja -> build/recoil.exe
#   build\recoil.exe         # dry run: map and bind Recoil.exe
# =============================================================================
cmake_minimum_required(VERSION 3.20)
# The C runtime linked in: a test VM has no 32-bit VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(recoil C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "the host must be 32-bit: use build.cmd (vcvarsall amd64_x86)")
endif()
if(NOT MSVC)
  message(FATAL_ERROR "runtime/native32 is MSVC x86 inline assembly (MSVC or clang-cl)")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(PCRECOMP "${CMAKE_SOURCE_DIR}/../pcrecomp" CACHE PATH "pcrecomp checkout")
include(${PCRECOMP}/cmake/pcrecomp_gen.cmake)

add_executable(recoil
  src/runtime/host.c
  src/runtime/sound.c
  ${PCRECOMP}/runtime/native32/native32.c
  ${PCRECOMP}/runtime/recomp32/image_loader.c
  ${PCRECOMP}/runtime/recomp32/recomp_trace.c
)
# The generated C at /Od (-DPCRECOMP_GEN_OPT=ON for /O2).
pcrecomp_gen_sources(recoil)
target_include_directories(recoil PRIVATE
  src/runtime src/recomp/gen ${PCRECOMP}/runtime ${PCRECOMP}/runtime/native32 ${PCRECOMP}/runtime/recomp32)
# RECOMP_RETADDR=0u: a stack imbalance during bring-up leaks a harmless 0, not
# 0xDEAD0000 into a size argument (forcecommander).
target_compile_definitions(recoil PRIVATE RECOMP_RETADDR=0u _CRT_SECURE_NO_WARNINGS
                                          RECOMP_FLAT_MEMORY RECOMP_LOCAL_REGS)
# Linked high and not relocatable, so Recoil.exe's 0x00400000..0x007C8000 is
# free for the guest image. /NXCOMPAT is load-bearing: a native call into
# guest code faults, and that fault is the callback trampoline.
target_link_options(recoil PRIVATE /BASE:0x60000000 /FIXED:NO /DYNAMICBASE:NO
                                   /NXCOMPAT /LARGEADDRESSAWARE /STACK:0x1000000 /MANIFESTUAC:NO)
set_source_files_properties(src/runtime/host.c PROPERTIES COMPILE_OPTIONS "/W3")
# Direct3D 6 on Direct3D 11 (pcrecomp gpu3d/d3d6): WARP on a VM, any GPU.
include(${PCRECOMP}/cmake/pcrecomp_gpu3d.cmake)
pcrecomp_gpu3d(recoil)
include(${PCRECOMP}/cmake/pcrecomp_present.cmake)
pcrecomp_present(recoil)         # the window: F10, F11, the ini, the pad
target_link_libraries(recoil PRIVATE user32 gdi32 kernel32 advapi32 vfw32 winmm ole32)

option(RECOIL_TRACE "record a ring buffer of lifted function entries" OFF)
if(RECOIL_TRACE)
  target_compile_definitions(recoil PRIVATE RECOMP_TRACE=1)
endif()
