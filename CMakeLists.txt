cmake_minimum_required(VERSION 3.22)
project(NeuralChain VERSION 0.5.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS YES)

# Optional: path to the Steinberg ASIO SDK root (the folder that contains "common" and "host").
# Without it the app still builds and uses WASAPI / DirectSound.
#   cmake -B build -DNEURALCHAIN_ASIO_SDK_PATH=C:/SDKs/asiosdk_2.3.3_2019-06-14
set(NEURALCHAIN_ASIO_SDK_PATH "$ENV{ASIO_SDK_DIR}" CACHE PATH "Path to the ASIO SDK root (optional, enables ASIO)")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(NeuralChain
    PRODUCT_NAME "NeuralChain"
    COMPANY_NAME "NeuralChain"
    VERSION      ${PROJECT_VERSION})

file(GLOB_RECURSE NC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h")
# Files from older versions (0.1-0.3) that may still sit in a repo after uploading a newer zip over it.
# They no longer match the engine, so they are ignored instead of breaking the build.
set(NC_OBSOLETE Bars ChainBoard ChainView KnobPicker SlotCard ModuleFaces ModulePicker)
foreach (name IN LISTS NC_OBSOLETE)
    list(FILTER NC_SOURCES EXCLUDE REGEX "/Source/UI/${name}\\.(cpp|h)$")
endforeach()
target_sources(NeuralChain PRIVATE ${NC_SOURCES})
target_include_directories(NeuralChain PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")

target_compile_definitions(NeuralChain PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:NeuralChain,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:NeuralChain,JUCE_VERSION>")

# Always produce a .pdb (also in Release) so addresses in crash reports can be mapped back to source lines.
if(MSVC)
    target_compile_options(NeuralChain PRIVATE /Zi)
    target_link_options(NeuralChain PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()

if(WIN32 AND NEURALCHAIN_ASIO_SDK_PATH AND EXISTS "${NEURALCHAIN_ASIO_SDK_PATH}/common/asio.h")
    message(STATUS "NeuralChain: ASIO enabled (${NEURALCHAIN_ASIO_SDK_PATH})")
    target_compile_definitions(NeuralChain PRIVATE JUCE_ASIO=1)
    target_include_directories(NeuralChain PRIVATE
        "${NEURALCHAIN_ASIO_SDK_PATH}/common"
        "${NEURALCHAIN_ASIO_SDK_PATH}/host"
        "${NEURALCHAIN_ASIO_SDK_PATH}/host/pc")
else()
    message(WARNING "NeuralChain: ASIO SDK not found - building without ASIO (WASAPI/DirectSound only). "
                    "Set -DNEURALCHAIN_ASIO_SDK_PATH=<path to ASIO SDK> to enable it.")
endif()

target_link_libraries(NeuralChain
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
