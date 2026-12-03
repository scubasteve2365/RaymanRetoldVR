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

add_library(version SHARED src/main.cpp src/capture.cpp src/version_stubs.asm src/version.def)
target_compile_features(version PRIVATE cxx_std_17)
target_compile_definitions(version PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(version PRIVATE psapi minhook)
set_property(TARGET version PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_custom_command(TARGET version POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:version> ${CMAKE_CURRENT_SOURCE_DIR}/../build/version.dll)
