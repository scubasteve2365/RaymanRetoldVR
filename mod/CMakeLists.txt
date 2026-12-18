cmake_minimum_required(VERSION 3.20)
project(RaymanRetoldVR LANGUAGES C CXX ASM_MASM)

# 64-bit only. Build with build.bat (MSVC Build Tools 2022, Release).
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Configure with -A x64. The game is 64-bit.")
endif()

add_library(minhook STATIC
  third_party/minhook/src/buffer.c
  third_party/minhook/src/hook.c
  third_party/minhook/src/trampoline.c
  third_party/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC third_party/minhook/include)
set_property(TARGET minhook PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")

add_library(version SHARED src/main.cpp src/capture.cpp src/hud.cpp src/sl.cpp src/xr.cpp src/perf.cpp src/rebuild.cpp src/rebuild_cap.cpp src/rebuild_gpu.cpp src/uiprobe.cpp src/promptfix.cpp src/version_stubs.asm src/version.def)
target_compile_features(version PRIVATE cxx_std_17)
target_compile_definitions(version PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(version PRIVATE psapi minhook)
# Folder the lab commands write captures to (lab builds only).
set(LAB_DIR "lab" CACHE STRING "Folder for lab captures")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/lab_dir.h "#define LAB_DIR \"${LAB_DIR}\"\n")
target_include_directories(version PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
set(OPENXR_DIR "C:/sdk/openxr_loader_1.1.65" CACHE PATH "Khronos OpenXR loader for Windows (include and x64/bin)")
target_include_directories(version PRIVATE ${OPENXR_DIR}/include)
set_property(TARGET version PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
# Player build (release.bat): no lab command file, no lab probes, version label from RRVR_VERSION. Goes to build\release.
option(RRVR_RELEASE "Player build without lab commands" OFF)
set(RRVR_VERSION "1.0" CACHE STRING "Version shown to players")
if(RRVR_RELEASE)
  target_compile_definitions(version PRIVATE RRVR_RELEASE)  # the version text goes in a header: ml64 breaks on a /D value with spaces
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/rrvr_version.h "#define RRVR_VERSION \"${RRVR_VERSION}\"
")
  target_include_directories(version PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  set(RRVR_OUT ${CMAKE_CURRENT_SOURCE_DIR}/../build/release)
else()
  set(RRVR_OUT ${CMAKE_CURRENT_SOURCE_DIR}/../build)
endif()
add_custom_command(TARGET version POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${RRVR_OUT}
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:version> ${RRVR_OUT}/version.dll
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OPENXR_DIR}/x64/bin/openxr_loader.dll ${RRVR_OUT}/openxr_loader.dll)
