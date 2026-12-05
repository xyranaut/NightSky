# NightSky.asi: a 32-bit Windows DLL (MSVC or clang-cl, x86).
cmake_minimum_required(VERSION 3.20)
project(NightSky CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")  # the C runtime in the plugin: no DLLs needed
add_library(NightSky SHARED src/main.cpp src/astro.cpp)
set_target_properties(NightSky PROPERTIES SUFFIX ".asi")
target_compile_options(NightSky PRIVATE /O2 /GS- /W3)
