cmake_minimum_required(VERSION 3.22)

project(AVA VERSION 0.1.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_compile_options(-Wno-unknown-pragmas -Wno-array-bounds)
    add_compile_definitions(
        CaretPosition_Unknown=0
        CaretPosition_EndOfLine=1
        CaretPosition_BeginningOfLine=2
        D2D1_SATURATION_PROP_SATURATION=0
        "NS_E_NO_MORE_SAMPLES=((HRESULT)0xc00d0bcfL)"
    )
endif()

get_filename_component(AVA_PROJECT_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT EXISTS "${AVA_PROJECT_ROOT_DIR}/source/shell/Style.cpp")
    # Also support a standalone source archive, with CMakeLists.txt inside ava/.
    set(AVA_PROJECT_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}")
endif()
set(AVA_TEMP_DIR "${AVA_PROJECT_ROOT_DIR}/temp")
# Resolve either the normal source/ tree or a standalone source checkout.
if(EXISTS "${AVA_PROJECT_ROOT_DIR}/source/shell/Style.cpp")
    set(AVA_SOURCE_DIR "${AVA_PROJECT_ROOT_DIR}/source")
elseif(EXISTS "${AVA_PROJECT_ROOT_DIR}/shell/Style.cpp")
    set(AVA_SOURCE_DIR "${AVA_PROJECT_ROOT_DIR}")
else()
    message(FATAL_ERROR "AVA: missing the project source/shell/Style.cpp")
endif()
set(AVA_SHELL_DIR "${AVA_SOURCE_DIR}/shell")
set(AVA_MODULES_DIR "${AVA_SOURCE_DIR}/modules")
set(AVA_CROSSOVER_DIR "${AVA_SOURCE_DIR}/crossover")
set(AVA_EQL_MODULE_DIR "${AVA_MODULES_DIR}/eql")
set(AVA_SHARED_MODULE_DIR "${AVA_MODULES_DIR}/shared")
set(AVA_DYN_MODULE_DIR "${AVA_MODULES_DIR}/dyn")

option(MIXOLVE_AVA_USE_LOCAL_JUCE "Use a local JUCE checkout via JUCE_DIR" OFF)

option(MIXOLVE_AVA_ENABLE_NST "Build the NST offline module" ${APPLE})
if(APPLE)
    if(MIXOLVE_AVA_ENABLE_NST)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version" FORCE)
    else()
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
    endif()
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "macOS architectures" FORCE)
endif()

if(MIXOLVE_AVA_USE_LOCAL_JUCE)
    if(NOT DEFINED JUCE_DIR AND DEFINED ENV{JUCE_DIR})
        set(JUCE_DIR "$ENV{JUCE_DIR}")
    endif()

    if(NOT DEFINED JUCE_DIR OR JUCE_DIR STREQUAL "")
        message(FATAL_ERROR "Set JUCE_DIR (or environment variable JUCE_DIR) when MIXOLVE_AVA_USE_LOCAL_JUCE=ON")
    endif()

    get_filename_component(AVA_JUCE_DIR "${JUCE_DIR}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_LIST_DIR}")

    if(NOT EXISTS "${AVA_JUCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "JUCE_DIR does not point to a JUCE source tree: ${AVA_JUCE_DIR}")
    endif()

    set(AVA_JUCE_SOURCE_DIR "${AVA_JUCE_DIR}")
    add_subdirectory("${AVA_JUCE_SOURCE_DIR}" JUCE)
else()
    set(AVA_CACHED_JUCE_DIR "${AVA_TEMP_DIR}/_deps/juce-src")
    set(AVA_JUCE_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/_deps/juce-build")

    if(EXISTS "${AVA_CACHED_JUCE_DIR}/CMakeLists.txt")
        set(AVA_JUCE_SOURCE_DIR "${AVA_CACHED_JUCE_DIR}")
    else()
        include(FetchContent)
        set(FETCHCONTENT_BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}/_deps")

        FetchContent_Declare(
            juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 9.0.5
            SOURCE_DIR "${AVA_CACHED_JUCE_DIR}"
            BINARY_DIR "${AVA_JUCE_BINARY_DIR}"
        )

        FetchContent_GetProperties(juce)
        if(NOT juce_POPULATED)
            if(POLICY CMP0169)
                cmake_policy(PUSH)
                cmake_policy(SET CMP0169 OLD)
            endif()

            FetchContent_Populate(juce)

            if(POLICY CMP0169)
                cmake_policy(POP)
            endif()
        endif()

        set(AVA_JUCE_SOURCE_DIR "${juce_SOURCE_DIR}")
    endif()

    if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        set(ava_target_platform "${AVA_JUCE_SOURCE_DIR}/modules/juce_core/system/juce_TargetPlatform.h")
        file(READ "${ava_target_platform}" ava_target_platform_source)
        set(ava_original_target_platform_source "${ava_target_platform_source}")

        set(ava_original_windows_arch [=[  #ifdef _MSC_VER
    #ifdef _WIN64
      #define JUCE_64BIT 1
    #else
      #define JUCE_32BIT 1
    #endif
  #endif]=])
        set(ava_llvm_mingw_windows_arch [=[  #ifdef _WIN64
    #define JUCE_64BIT 1
  #else
    #define JUCE_32BIT 1
  #endif]=])
        set(ava_original_mingw_guard [=[  #ifdef __MINGW32__
    #error "MinGW is not supported. Please use an alternative compiler."
  #endif]=])
        set(ava_llvm_mingw_guard [=[  #if defined (__MINGW32__) && ! defined (__clang__)
    #error "MinGW is not supported. Please use an alternative compiler."
  #endif]=])

        string(REPLACE "${ava_original_windows_arch}" "${ava_llvm_mingw_windows_arch}"
            ava_target_platform_source "${ava_target_platform_source}")
        string(REPLACE "${ava_original_mingw_guard}" "${ava_llvm_mingw_guard}"
            ava_target_platform_source "${ava_target_platform_source}")
        if(NOT ava_target_platform_source STREQUAL ava_original_target_platform_source)
            file(WRITE "${ava_target_platform}" "${ava_target_platform_source}")
        endif()

        foreach(ava_windows_source IN ITEMS
            "${AVA_JUCE_SOURCE_DIR}/modules/juce_gui_basics/native/juce_Direct2DHwndContext_windows.cpp"
            "${AVA_JUCE_SOURCE_DIR}/modules/juce_graphics/native/juce_DirectX_windows.cpp"
            "${AVA_JUCE_SOURCE_DIR}/modules/juce_graphics/native/juce_Direct2DGraphicsContext_windows.cpp"
            "${AVA_JUCE_SOURCE_DIR}/modules/juce_audio_devices/native/juce_Midi_windows.cpp")
            file(READ "${ava_windows_source}" ava_windows_source_text)
            set(ava_original_windows_source_text "${ava_windows_source_text}")
            string(REPLACE "__uuidof (device)" "__uuidof (IDXGIDevice)"
                ava_windows_source_text "${ava_windows_source_text}")
            string(REPLACE "__uuidof (surface)" "__uuidof (IDXGISurface)"
                ava_windows_source_text "${ava_windows_source_text}")
            # MinGW's IDWriteFactory4 hides the six-argument base overload.
            string(REPLACE "factory->CreateCustomRenderingParams (oldParams->GetGamma(),"
                "static_cast<IDWriteFactory*> (factory.get())->CreateCustomRenderingParams (oldParams->GetGamma(),"
                ava_windows_source_text "${ava_windows_source_text}")
            # MinGW lacks the Microsoft SAL annotation. CALLBACK preserves the ABI.
            string(REPLACE "static __callback DWORD CALLBACK callback (HCMNOTIFICATION,"
                "static DWORD CALLBACK callback (HCMNOTIFICATION,"
                ava_windows_source_text "${ava_windows_source_text}")
            if(NOT ava_windows_source_text STREQUAL ava_original_windows_source_text)
                file(WRITE "${ava_windows_source}" "${ava_windows_source_text}")
            endif()
        endforeach()
    endif()

    # JUCE 9 builds the VST3 manifest helper through a nested CMake build.
    # This target is not marked as jobserver-aware by JUCE, so the nested make
    # cannot use the parent's jobserver descriptors. Clear only those inherited
    # flags for the helper build to avoid GNU Make's jobserver warning.
    set(ava_juce_utils "${AVA_JUCE_SOURCE_DIR}/extras/Build/CMake/JUCEUtils.cmake")
    file(READ "${ava_juce_utils}" ava_juce_utils_text)
    set(ava_juce_helper_build [=[        COMMAND "${CMAKE_COMMAND}" --build "${build_dir}"]=])
    set(ava_juce_helper_build_no_jobserver [=[        COMMAND "${CMAKE_COMMAND}" -E env --unset=MAKEFLAGS --unset=MFLAGS "${CMAKE_COMMAND}" --build "${build_dir}"]=])
    string(FIND "${ava_juce_utils_text}" "${ava_juce_helper_build_no_jobserver}" ava_juce_helper_patch_position)
    if(ava_juce_helper_patch_position EQUAL -1)
        string(FIND "${ava_juce_utils_text}" "${ava_juce_helper_build}" ava_juce_helper_build_position)
        if(ava_juce_helper_build_position EQUAL -1)
            message(FATAL_ERROR "JUCE VST3 helper build command changed; update the Make jobserver compatibility patch")
        endif()
        string(REPLACE "${ava_juce_helper_build}" "${ava_juce_helper_build_no_jobserver}"
            ava_juce_utils_text "${ava_juce_utils_text}")
        file(WRITE "${ava_juce_utils}" "${ava_juce_utils_text}")
    endif()

    add_subdirectory("${AVA_JUCE_SOURCE_DIR}" "${AVA_JUCE_BINARY_DIR}")
endif()

# JUCE's VST3 view leaves onKeyDown/onKeyUp unimplemented. Include AVA's
# focused text-field handler so REAPER can deliver space before its own shortcuts.
if(APPLE)
    set(ava_vst3_wrapper "${AVA_JUCE_SOURCE_DIR}/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp")
    file(READ "${ava_vst3_wrapper}" ava_vst3_wrapper_source)
    set(ava_text_input_anchor "        ~JuceVST3Editor() override = default; // NOLINT")
    set(ava_text_input_include "#include \"${AVA_SHELL_DIR}/Vst3TextInput.inc\"")
    string(FIND "${ava_vst3_wrapper_source}" "${ava_text_input_include}" ava_text_input_position)
    if(ava_text_input_position EQUAL -1)
        string(FIND "${ava_vst3_wrapper_source}" "${ava_text_input_anchor}" ava_text_input_anchor_position)
        if(ava_text_input_anchor_position EQUAL -1)
            message(FATAL_ERROR "JUCE VST3 editor changed; update the AVA text input integration")
        endif()
        string(REPLACE "${ava_text_input_anchor}" "${ava_text_input_anchor}\n\n${ava_text_input_include}"
            ava_vst3_wrapper_source "${ava_vst3_wrapper_source}")
        file(WRITE "${ava_vst3_wrapper}" "${ava_vst3_wrapper_source}")
    endif()
endif()

include("${AVA_SHELL_DIR}/ManualText.cmake")

# Pinned Rubber Band 4.0.0, using its supported single-file static build.
include(FetchContent)
set(AVA_RUBBERBAND_DIR "${AVA_TEMP_DIR}/_deps/rubberband-src")
if(NOT EXISTS "${AVA_RUBBERBAND_DIR}/single/RubberBandSingle.cpp")
    FetchContent_Declare(ava_rubberband_source
        GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
        GIT_TAG 1d95888bec3ae0a17c0c4af791810d5a63f6bc35
        SOURCE_DIR "${AVA_RUBBERBAND_DIR}")
    FetchContent_MakeAvailable(ava_rubberband_source)
endif()
add_library(AVA_rubberband STATIC "${AVA_RUBBERBAND_DIR}/single/RubberBandSingle.cpp")
set_target_properties(AVA_rubberband PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(AVA_rubberband PUBLIC "${AVA_RUBBERBAND_DIR}")
if(APPLE)
    target_link_libraries(AVA_rubberband PUBLIC "-framework Accelerate")
endif()

# SoundTouch 2.4.1, used for the finite-fragment preserve-pitch mode.
set(AVA_SOUNDTOUCH_DIR "${AVA_TEMP_DIR}/_deps/soundtouch-src")
if(NOT EXISTS "${AVA_SOUNDTOUCH_DIR}/include/SoundTouch.h")
    FetchContent_Declare(ava_soundtouch_source
        GIT_REPOSITORY https://codeberg.org/soundtouch/soundtouch.git
        GIT_TAG 0047e0b1ecfceb041348579119bf79b73a322a3a
        SOURCE_DIR "${AVA_SOUNDTOUCH_DIR}")
    FetchContent_MakeAvailable(ava_soundtouch_source)
endif()
add_library(AVA_soundtouch STATIC
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/AAFilter.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/cpu_detect_x86.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/FIFOSampleBuffer.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/FIRFilter.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/InterpolateCubic.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/InterpolateLinear.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/InterpolateShannon.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/RateTransposer.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/SoundTouch.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/TDStretch.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/mmx_optimized.cpp"
    "${AVA_SOUNDTOUCH_DIR}/source/SoundTouch/sse_optimized.cpp"
)
set_target_properties(AVA_soundtouch PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(AVA_soundtouch PUBLIC "${AVA_SOUNDTOUCH_DIR}/include")
target_compile_definitions(AVA_soundtouch PUBLIC SOUNDTOUCH_FLOAT_SAMPLES)

# r8brain-free-src: pinned, header-only sample-rate converter.
set(AVA_R8BRAIN_DIR "${AVA_TEMP_DIR}/_deps/r8brain-src")
if(NOT EXISTS "${AVA_R8BRAIN_DIR}/CDSPResampler.h")
    FetchContent_Declare(ava_r8brain_source
        GIT_REPOSITORY https://github.com/avaneev/r8brain-free-src.git
        GIT_TAG cb2abb9977efe2471979b380ed95daa56ab4fdb9
        SOURCE_DIR "${AVA_R8BRAIN_DIR}")
    FetchContent_MakeAvailable(ava_r8brain_source)
endif()
add_library(AVA_r8brain INTERFACE)
target_include_directories(AVA_r8brain SYSTEM INTERFACE "${AVA_R8BRAIN_DIR}")

# Embedded typeface and offline documents.
set(AVA_RESOURCES_DIR "${AVA_PROJECT_ROOT_DIR}/resources")
juce_add_binary_data(AVA_assets
    SOURCES
        "${AVA_RESOURCES_DIR}/ui.svg"
        "${AVA_RESOURCES_DIR}/fonts/IosevkaCharonMono-Bold.ttf"
        "${AVA_RESOURCES_DIR}/fonts/IosevkaCharonMono-OFL.txt"
        "${AVA_RESOURCES_DIR}/about.md"
        "${AVA_RESOURCES_DIR}/kofi-qr.png"
        "${AVA_RESOURCES_DIR}/licenses.md")

set(AVA_PLUGIN_ARGS
    COMPANY_NAME "mixolve"
    BUNDLE_ID "com.mixolve.ava"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    # Allow the native VST3 view to receive text input while a field has focus.
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    PLUGIN_MANUFACTURER_CODE Mxol
    PLUGIN_CODE Ava1
    FORMATS VST3
    PRODUCT_NAME "AVA"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "This app needs microphone access to process audio."
)

if(WIN32 AND CMAKE_CROSSCOMPILING)
    list(APPEND AVA_PLUGIN_ARGS VST3_AUTO_MANIFEST FALSE)
endif()

juce_add_plugin(AVA ${AVA_PLUGIN_ARGS})

juce_generate_juce_header(AVA)

target_include_directories(AVA
    PRIVATE
        ${AVA_DYN_MODULE_DIR}
        ${AVA_SHARED_MODULE_DIR}
        ${AVA_CROSSOVER_DIR}
        ${AVA_SHELL_DIR}
        ${AVA_EQL_MODULE_DIR}
)

file(GLOB_RECURSE AVA_SHARED_SOURCE_FILES CONFIGURE_DEPENDS
    ${AVA_SOURCE_DIR}/*.h
    ${AVA_SOURCE_DIR}/*.cpp)
list(FILTER AVA_SHARED_SOURCE_FILES EXCLUDE REGEX "/tests/")
if(NOT MIXOLVE_AVA_ENABLE_NST)
    list(FILTER AVA_SHARED_SOURCE_FILES EXCLUDE REGEX "/modules/nst/(Job|Networks|TextEncoder|Weights)[.]cpp$")
endif()


target_sources(AVA
    PRIVATE
        ${AVA_SHARED_SOURCE_FILES}
)

if(APPLE)
    if(NOT EXISTS "${AVA_SHELL_DIR}/WindowGeometry_mac.mm")
        message(FATAL_ERROR "Missing ${AVA_SHELL_DIR}/WindowGeometry_mac.mm; copy the complete source/ directory, not just CMakeLists.txt")
    endif()
    target_sources(AVA PRIVATE
        "${AVA_SHELL_DIR}/WindowGeometry_mac.mm")
endif()

target_compile_definitions(AVA
    PUBLIC
        AVA_MANUAL_TEXT_WHEEL=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

if(APPLE)
    # CoreGraphics font smoothing adds weight absent from JUCE's software text.
    target_compile_definitions(AVA PUBLIC JUCE_DISABLE_COREGRAPHICS_FONT_SMOOTHING=1)
endif()

if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_definitions(AVA PUBLIC JUCE_DONT_AUTOLINK_TO_WIN32_LIBRARIES=1)
endif()

target_link_libraries(AVA
    PRIVATE
        AVA_assets
        AVA_rubberband
        AVA_soundtouch
        AVA_r8brain
        juce::juce_dsp
        juce::juce_audio_utils
        juce::juce_osc
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(WIN32 AND MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_link_libraries(AVA PRIVATE
        wininet ws2_32 version shlwapi winmm
        vfw32 imm32 comctl32 dwmapi shcore
        dwrite d2d1 dxgi d3d11 dcomp dxguid
        dbghelp sapi opengl32 cfgmgr32
    )
    target_compile_options(AVA PRIVATE -Wno-unknown-pragmas -Wno-array-bounds)
    # The VST3 SDK includes windows.h before JUCE can set its Windows 10 baseline.
    target_compile_definitions(AVA_VST3 PRIVATE
        WINVER=_WIN32_WINNT_WIN10 _WIN32_WINNT=_WIN32_WINNT_WIN10)
    target_link_options(AVA_VST3 PRIVATE -static)
endif()


# Release binaries carry no debugging symbols. Exported entry points stay.
if(APPLE)
    target_link_options(AVA_VST3 PRIVATE "$<$<CONFIG:Release>:-Wl,-x;-Wl,-S>")
elseif(WIN32)
    target_link_options(AVA_VST3 PRIVATE "$<$<CONFIG:Release>:-Wl,-s>")
endif()

if(MIXOLVE_AVA_ENABLE_NST)
    include("${AVA_SOURCE_DIR}/modules/nst/Engine.cmake")
endif()
