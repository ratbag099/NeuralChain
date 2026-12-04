cmake_minimum_required(VERSION 3.22)
project(NeuralChain VERSION 0.10.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# Optional: path to the Steinberg ASIO SDK root (the folder that contains "common" and "host").
# Without it the app still builds and uses WASAPI / DirectSound.
#   cmake -B build -DNEURALCHAIN_ASIO_SDK_PATH=C:/SDKs/asiosdk_2.3.3_2019-06-14
set(NEURALCHAIN_ASIO_SDK_PATH "$ENV{ASIO_SDK_DIR}" CACHE PATH "Path to the ASIO SDK root (optional, enables ASIO)")

# Built-in NAM capture player (Neural Amp Modeler core, MIT). Downloaded at configure time like JUCE.
option(NEURALCHAIN_WITH_NAM "Build the built-in NAM capture block" ON)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

if(NEURALCHAIN_WITH_NAM)
    # Sources only (SOURCE_SUBDIR points nowhere, so their own CMake projects are not configured).
    FetchContent_Declare(nam_core
        GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
        GIT_TAG        v0.6.0
        GIT_SHALLOW    ON
        GIT_SUBMODULES ""
        SOURCE_SUBDIR  no-cmake)
    FetchContent_Declare(eigen
        GIT_REPOSITORY https://gitlab.com/libeigen/eigen.git
        GIT_TAG        3.4.0
        GIT_SHALLOW    ON
        SOURCE_SUBDIR  no-cmake)
    FetchContent_MakeAvailable(nam_core eigen)
endif()

juce_add_gui_app(NeuralChain
    PRODUCT_NAME "NeuralChain"
    COMPANY_NAME "NeuralChain"
    ICON_BIG     "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    ICON_SMALL   "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
    VERSION      ${PROJECT_VERSION})

# NeuralChain as a VST3 plugin for DAWs (same code; the DAW plays the audio). Off: -DNEURALCHAIN_PLUGIN=OFF
option(NEURALCHAIN_PLUGIN "Also build NeuralChain as a VST3 plugin" ON)
if(NEURALCHAIN_PLUGIN)
    juce_add_plugin(NeuralChainPlugin
        PRODUCT_NAME "NeuralChain"
        COMPANY_NAME "NeuralChain"
        ICON_BIG     "${CMAKE_CURRENT_SOURCE_DIR}/Resources/icon.png"
        VERSION      ${PROJECT_VERSION}
        FORMATS      VST3
        PLUGIN_MANUFACTURER_CODE Nchn
        PLUGIN_CODE  Nch1
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        VST3_CATEGORIES Fx
        COPY_PLUGIN_AFTER_BUILD FALSE)
endif()

file(GLOB_RECURSE NC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h")
# Files from older versions (0.1-0.3) that may still sit in a repo after uploading a newer zip over it.
# They no longer match the engine, so they are ignored instead of breaking the build.
set(NC_OBSOLETE Bars ChainBoard ChainView KnobPicker SlotCard ModuleFaces ModulePicker)
foreach (name IN LISTS NC_OBSOLETE)
    list(FILTER NC_SOURCES EXCLUDE REGEX "/Source/UI/${name}\\.(cpp|h)$")
endforeach()

# the app has Main.cpp, the plugin has Source/Plugin
set(NC_APP_SOURCES ${NC_SOURCES})
list(FILTER NC_APP_SOURCES EXCLUDE REGEX "/Source/Plugin/")
set(NC_PLUGIN_SOURCES ${NC_SOURCES})
list(FILTER NC_PLUGIN_SOURCES EXCLUDE REGEX "/Source/Main\\.cpp$")

if(NEURALCHAIN_WITH_NAM)
    file(GLOB NAM_SOURCES "${nam_core_SOURCE_DIR}/NAM/*.cpp" "${nam_core_SOURCE_DIR}/NAM/wavenet/*.cpp")
    # third-party code: no warnings, big objects on MSVC
    if(MSVC)
        set_source_files_properties(${NAM_SOURCES} PROPERTIES COMPILE_OPTIONS "/W0;/bigobj" COMPILE_DEFINITIONS "NOMINMAX;WIN32_LEAN_AND_MEAN")
    else()
        set_source_files_properties(${NAM_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")
    endif()
    message(STATUS "NeuralChain: built-in NAM block enabled")
endif()

# TONE3000 browsing needs HTTPS: WinINet on Windows, libcurl on Linux (libcurl4-openssl-dev). Without libcurl the
# Linux build still works, just without TONE3000 inside the app.
set(NC_USE_CURL 0)
if(UNIX AND NOT APPLE)
    find_package(CURL)
    if(CURL_FOUND)
        set(NC_USE_CURL 1)
    else()
        message(WARNING "NeuralChain: libcurl not found (apt install libcurl4-openssl-dev) - building without TONE3000 browsing")
    endif()
endif()

set(NC_ASIO OFF)
if(NOT WIN32)
    message(STATUS "NeuralChain: ${CMAKE_SYSTEM_NAME} build - built-in NAM / IR blocks; Neural DSP plugins are Windows / macOS only")
elseif(NEURALCHAIN_ASIO_SDK_PATH AND EXISTS "${NEURALCHAIN_ASIO_SDK_PATH}/common/asio.h")
    message(STATUS "NeuralChain: ASIO enabled (${NEURALCHAIN_ASIO_SDK_PATH})")
    set(NC_ASIO ON)
else()
    message(WARNING "NeuralChain: ASIO SDK not found - building without ASIO (WASAPI/DirectSound only). "
                    "Set -DNEURALCHAIN_ASIO_SDK_PATH=<path to ASIO SDK> to enable it.")
endif()

# everything the app and the plugin share
function(neuralchain_setup target sources)
    target_sources(${target} PRIVATE ${sources})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")

    if(NEURALCHAIN_WITH_NAM)
        target_sources(${target} PRIVATE ${NAM_SOURCES})
        target_include_directories(${target} SYSTEM PRIVATE
            "${nam_core_SOURCE_DIR}"
            "${nam_core_SOURCE_DIR}/Dependencies/nlohmann"
            "${eigen_SOURCE_DIR}")
        target_compile_definitions(${target} PRIVATE NEURALCHAIN_WITH_NAM=1 NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST)
    endif()

    target_compile_definitions(${target} PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=${NC_USE_CURL}         # TONE3000: Windows uses WinINet, Linux libcurl
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_VST=0
        JUCE_PLUGINHOST_AU=0
        JUCE_PLUGINHOST_LADSPA=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_JACK=1                         # Linux: JACK / PipeWire next to ALSA (ignored elsewhere)
        JUCE_APPLICATION_NAME_STRING="NeuralChain"
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")

    # Always produce a .pdb (also in Release) so addresses in crash reports can be mapped back to source lines.
    if(MSVC)
        target_compile_options(${target} PRIVATE /Zi)
        target_link_options(${target} PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    endif()

    if(NC_USE_CURL)
        target_link_libraries(${target} PRIVATE CURL::libcurl)
    endif()

    if(NC_ASIO)
        target_compile_definitions(${target} PRIVATE JUCE_ASIO=1)
        target_include_directories(${target} PRIVATE
            "${NEURALCHAIN_ASIO_SDK_PATH}/common"
            "${NEURALCHAIN_ASIO_SDK_PATH}/host"
            "${NEURALCHAIN_ASIO_SDK_PATH}/host/pc")
    endif()

    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_basics
            juce::juce_audio_devices
            juce::juce_audio_formats
            juce::juce_audio_processors
            juce::juce_audio_utils
            juce::juce_dsp
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endfunction()

neuralchain_setup(NeuralChain "${NC_APP_SOURCES}")
if(NEURALCHAIN_PLUGIN)
    neuralchain_setup(NeuralChainPlugin "${NC_PLUGIN_SOURCES}")
    target_compile_definitions(NeuralChainPlugin PRIVATE NEURALCHAIN_IS_PLUGIN=1)
endif()
