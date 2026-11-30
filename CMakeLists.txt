cmake_minimum_required(VERSION 3.22)

project(FirstBar VERSION 0.1.0 LANGUAGES C CXX)

if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static runtime: the exe runs on a clean Windows without extra redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.12
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Time-stretch without changing the pitch: Signalsmith Stretch + Signalsmith Linear (both MIT licensed).
# Header-only: only fetched, their own CMake files are not used.
FetchContent_Declare(signalsmith_linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG 0.6.4
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR no-cmake-here)
FetchContent_Declare(signalsmith_stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG 1.4.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR no-cmake-here)
FetchContent_MakeAvailable(signalsmith_linear signalsmith_stretch)

# ONNX Runtime (MIT): runs the key-detection network. The prebuilt DLL is embedded in the exe as a resource,
# unpacked into the settings folder on first use and loaded from there (the import is delay-loaded).
if(WIN32)
    if(CMAKE_GENERATOR_PLATFORM MATCHES "ARM64|arm64" OR CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64|aarch64")
        set(ORT_ARCH arm64)
    else()
        set(ORT_ARCH x64)
    endif()
    set(ORT_VERSION 1.22.0)
    FetchContent_Declare(onnxruntime
        URL https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/${ORT_VERSION}/microsoft.ml.onnxruntime.${ORT_VERSION}.nupkg
        DOWNLOAD_NAME microsoft.ml.onnxruntime.${ORT_VERSION}.zip
        URL_HASH SHA256=d571e63a2329baacb713f441e65ad75284de354db6e1ac435fe4bebbb417986a
        SOURCE_SUBDIR no-cmake-here)
    FetchContent_MakeAvailable(onnxruntime)
    set(ORT_NATIVE_DIR "${onnxruntime_SOURCE_DIR}/runtimes/win-${ORT_ARCH}/native")
    set(ORT_DLL_PATH "${ORT_NATIVE_DIR}/onnxruntime.dll")
    set(MODEL_PATH "${CMAKE_SOURCE_DIR}/Resources/nmp.onnx")
    configure_file(Resources/embedded.rc.in ${CMAKE_BINARY_DIR}/embedded.rc @ONLY)
endif()

# Steinberg ASIO SDK 2.3.4 (GPLv3 / proprietary dual licence): only its headers are needed, so that First Bar can open ASIO drivers
# (Behringer WING, RME, Focusrite, MOTU ... with all their channels, not only one stereo pair as through Windows Audio).
if(WIN32)
    FetchContent_Declare(asiosdk
        URL https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
        URL_HASH SHA256=d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca
        SOURCE_SUBDIR no-cmake-here)
    FetchContent_MakeAvailable(asiosdk)
    file(GLOB_RECURSE ASIO_DRV_HEADER "${asiosdk_SOURCE_DIR}/*iasiodrv.h")
    list(GET ASIO_DRV_HEADER 0 ASIO_DRV_HEADER)
    get_filename_component(ASIO_INCLUDE_DIR "${ASIO_DRV_HEADER}" DIRECTORY)
    message(STATUS "ASIO SDK headers: ${ASIO_INCLUDE_DIR}")
endif()

juce_add_gui_app(FirstBar
    PRODUCT_NAME "First Bar"
    COMPANY_NAME "First Bar"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/first-bar-icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/first-bar-icon-small.png"
    VERSION ${PROJECT_VERSION})
set_target_properties(FirstBar PROPERTIES OUTPUT_NAME "FirstBar")

juce_add_binary_data(first_bar_defaults
    HEADER_NAME FirstBarDefaults.h
    NAMESPACE FirstBarDefaults
    SOURCES Resources/DefaultPresets.xml)
target_link_libraries(FirstBar PRIVATE first_bar_defaults)

target_sources(FirstBar PRIVATE
    Source/Main.cpp
    Source/Engine.cpp
    Source/Track.cpp
    Source/MainComponent.cpp
    Source/TrackComponent.cpp
    Source/Timeline.cpp
    Source/PlayerBar.cpp
    Source/Clip.cpp
    Source/TempoDetect.cpp
    Source/Stretch.cpp
    Source/LiveStretch.cpp
    Source/KeyDetect.cpp
    Source/LiveKey.cpp
    Source/Lyrics.cpp
    Source/Builtin.cpp
    Source/Realtime.cpp)

if(WIN32)
    target_sources(FirstBar PRIVATE ${CMAKE_BINARY_DIR}/embedded.rc)
    target_include_directories(FirstBar PRIVATE ${onnxruntime_SOURCE_DIR}/build/native/include)
    target_link_libraries(FirstBar PRIVATE ${ORT_NATIVE_DIR}/onnxruntime.lib delayimp)
    target_link_options(FirstBar PRIVATE /DELAYLOAD:onnxruntime.dll)
    target_include_directories(FirstBar PRIVATE ${ASIO_INCLUDE_DIR})
endif()

target_compile_definitions(FirstBar PRIVATE
    JUCE_APPLICATION_NAME_STRING="First Bar"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_ASIO=$<IF:$<PLATFORM_ID:Windows>,1,0>
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_include_directories(FirstBar PRIVATE
    ${signalsmith_stretch_SOURCE_DIR}
    ${signalsmith_linear_SOURCE_DIR}/include)

# Source files are UTF-8 (Russian UI text); /bigobj for the template-heavy Signalsmith headers.
target_compile_options(FirstBar PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>" "$<$<CXX_COMPILER_ID:MSVC>:/bigobj>")

target_link_libraries(FirstBar PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_gui_basics
    juce::juce_gui_extra
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)
