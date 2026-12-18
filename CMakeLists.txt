cmake_minimum_required(VERSION 3.20)
project(MultiWavPlayer C CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static runtime: the result is a single .exe with no DLL dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build as 64-bit (x64): large WAV files are memory-mapped.")
endif()

# Third-party libraries, downloaded at configure time at fixed versions.
# SOURCE_SUBDIR points to a folder that does not exist so that only the sources are downloaded.
include(FetchContent)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.9b
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  do_not_build)
FetchContent_Declare(miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG        0.11.23
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  do_not_build)
FetchContent_Declare(dr_libs
    GIT_REPOSITORY https://github.com/mackron/dr_libs.git
    GIT_TAG        dfbebc36e7a17a0f9511798c1bd77d96f0e74413
    SOURCE_SUBDIR  do_not_build)
FetchContent_MakeAvailable(imgui miniaudio dr_libs)

set(PROJECT_SOURCES
    src/main.cpp
    src/PlayerWindow.cpp
    src/PlayerWindow.h
    src/WavFile.cpp
    src/WavFile.h
    src/AudioPlayer.cpp
    src/AudioPlayer.h
    src/WaveformOverview.cpp
    src/WaveformOverview.h
    resources/app.rc)

set(IMGUI_SOURCES
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)

add_executable(MultiWavPlayer WIN32 ${PROJECT_SOURCES} ${IMGUI_SOURCES})

target_include_directories(MultiWavPlayer PRIVATE
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${miniaudio_SOURCE_DIR}
    ${dr_libs_SOURCE_DIR})

target_compile_definitions(MultiWavPlayer PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(MultiWavPlayer PRIVATE d3d11 dxgi d3dcompiler comdlg32 shell32)

set_source_files_properties(src/main.cpp src/PlayerWindow.cpp src/WavFile.cpp
    src/AudioPlayer.cpp src/WaveformOverview.cpp PROPERTIES COMPILE_OPTIONS "/W4")

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT MultiWavPlayer)
