cmake_minimum_required(VERSION 3.20)
project(RetroViz VERSION 0.10.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)   # C++/WinRT needs standard coroutines
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static C++ runtime so the exe runs without installing the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(RetroViz WIN32
    src/main.cpp
    src/audio.cpp
    src/dsp.cpp
    src/render.cpp
    src/palette.cpp
    src/settings.cpp
    src/nowplaying.cpp
)

target_compile_definitions(RetroViz PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
target_link_libraries(RetroViz PRIVATE d2d1 dwrite ole32 uuid winmm shell32 advapi32 user32 gdi32)

if(MSVC)
    target_compile_options(RetroViz PRIVATE /W3 /utf-8 /permissive- /bigobj)
    target_link_libraries(RetroViz PRIVATE windowsapp)   # C++/WinRT media session API
else()
    target_compile_options(RetroViz PRIVATE -O2 -Wall)
    target_link_options(RetroViz PRIVATE -municode -static)
endif()
