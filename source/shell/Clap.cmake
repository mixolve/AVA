FetchContent_Declare(ava_clap_adapter
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG 6da5b6dc5b3c342c99409410c2251c3f95a0b761
    GIT_SUBMODULES_RECURSE TRUE)
FetchContent_MakeAvailable(ava_clap_adapter)
foreach(dependency clap_juce_extensions clap-core clap-helpers clap_juce_sources)
    get_target_property(includes ${dependency} INTERFACE_INCLUDE_DIRECTORIES)
    if(includes)
        target_include_directories(${dependency} SYSTEM INTERFACE ${includes})
    endif()
endforeach()

# REAPER's context API takes the host pointer for this exact plug-in instance.
# Pass it to the processor after the host has called init().
function(ava_patch_clap_adapter path original replacement)
    file(READ "${path}" source)
    string(FIND "${source}" "${replacement}" patched)
    if(patched GREATER_EQUAL 0)
        return()
    endif()
    string(FIND "${source}" "${original}" position)
    if(position LESS 0)
        message(FATAL_ERROR "The pinned CLAP adapter changed at ${path}")
    endif()
    string(REPLACE "${original}" "${replacement}" source "${source}")
    file(WRITE "${path}" "${source}")
endfunction()

ava_patch_clap_adapter(
    "${ava_clap_adapter_SOURCE_DIR}/include/clap-juce-extensions/clap-juce-extensions.h"
    [=[    virtual ~clap_juce_audio_processor_capabilities() = default;]=]
    [=[    virtual ~clap_juce_audio_processor_capabilities() = default;
    virtual void clapHostInitialized(const clap_host*) {}]=])
ava_patch_clap_adapter(
    "${ava_clap_adapter_SOURCE_DIR}/src/wrapper/clap-juce-wrapper.cpp"
    [=[    bool init() noexcept override
    {
#if JUCE_LINUX]=]
    [=[    bool init() noexcept override
    {
        if (processorAsClapExtensions != nullptr)
            processorAsClapExtensions->clapHostInitialized(_host.host());
#if JUCE_LINUX]=])

clap_juce_extensions_plugin(TARGET AVA CLAP_ID "com.mixolve.ava" CLAP_FEATURES audio-effect)
list(APPEND AVA_PLUGIN_FORMATS CLAP)

if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_link_options(AVA_CLAP PRIVATE -static)
endif()
