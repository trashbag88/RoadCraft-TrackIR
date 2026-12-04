cmake_minimum_required(VERSION 3.24)
project(RoadCraftTrackIR VERSION 0.2.0 LANGUAGES CXX ASM_MASM)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "RoadCraft TrackIR must be built for x64 (use -A x64).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static CRT so the only file to ship is version.dll.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG        c3fcafdc10146beb5919319d0683e44e3c30d537  # v1.3.4
)
FetchContent_MakeAvailable(minhook)

add_library(rctir SHARED
    src/dllmain.cpp
    src/log.cpp
    src/trackir.cpp
    src/game_addresses.cpp
    src/camera.cpp
    src/display.cpp
    src/input.cpp
    src/proxy/version_proxy.cpp
    src/proxy/version_stubs.asm
    src/proxy/version.def
    src/version.rc
)

# The game imports VERSION.dll and looks in its own folder before System32.
set_target_properties(rctir PROPERTIES OUTPUT_NAME "version")

target_include_directories(rctir PRIVATE src)
target_link_libraries(rctir PRIVATE minhook)
target_compile_definitions(rctir PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE
    RCTIR_VERSION="${PROJECT_VERSION}")
target_compile_options(rctir PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /utf-8>)

# The TrackIR reader on its own, no game: checks the connection and which way each axis goes.
add_executable(trackir_probe tools/trackir_probe.cpp src/trackir.cpp src/log.cpp)
target_include_directories(trackir_probe PRIVATE src)
target_compile_definitions(trackir_probe PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE RCTIR_PROBE=1)
target_compile_options(trackir_probe PRIVATE /W4 /permissive- /utf-8)
