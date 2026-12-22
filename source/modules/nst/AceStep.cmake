# ACE-Step 1.5, the second NST engine: the synthesis core of acestep.cpp on top of ggml.
set(NST_ACESTEP_SOURCE "${AVA_NST_DEPS_DIR}/acestep-src")
if(NOT EXISTS "${NST_ACESTEP_SOURCE}/ggml/CMakeLists.txt")
    FetchContent_Declare(nst_acestep GIT_REPOSITORY https://github.com/ServeurpersoCom/acestep.cpp.git
        GIT_TAG dea01b490beb0a58dfd6d4b8d37bfb8392236176 GIT_SUBMODULES ggml
        SOURCE_DIR "${NST_ACESTEP_SOURCE}")
    cmake_policy(SET CMP0169 OLD)
    FetchContent_Populate(nst_acestep)
endif()

# std::from_chars for float needs macOS 26 at run time; use the parser acestep.cpp
# already carries for older standard libraries.
set(NST_ACESTEP_OPS "${NST_ACESTEP_SOURCE}/src/pipeline-synth-ops.cpp")
file(READ "${NST_ACESTEP_OPS}" NST_ACESTEP_OPS_TEXT)
string(REPLACE "#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 200000" "#if defined(_LIBCPP_VERSION)"
    NST_ACESTEP_OPS_PATCHED "${NST_ACESTEP_OPS_TEXT}")
if(NOT NST_ACESTEP_OPS_PATCHED STREQUAL NST_ACESTEP_OPS_TEXT)
    file(WRITE "${NST_ACESTEP_OPS}" "${NST_ACESTEP_OPS_PATCHED}")
endif()

# ggml compiles its Metal source at run time. Without an explicit language version Metal
# picks one from the SDK of the host application; an old host (REAPER: 11.0) then gets a
# library without the bfloat kernels and ggml crashes on the missing pipeline.
set(NST_GGML_METAL "${NST_ACESTEP_SOURCE}/ggml/src/ggml-metal/ggml-metal-device.m")
file(READ "${NST_GGML_METAL}" NST_GGML_METAL_TEXT)
if(NOT NST_GGML_METAL_TEXT MATCHES "0x30001")
    string(REPLACE "    if (!has_tensor) {" "    if (!has_tensor) {\n        options.languageVersion = (MTLLanguageVersion) 0x30001; // Metal 3.1"
        NST_GGML_METAL_TEXT "${NST_GGML_METAL_TEXT}")
    if(NOT NST_GGML_METAL_TEXT MATCHES "0x30001")
        message(FATAL_ERROR "ggml Metal language version patch no longer applies")
    endif()
    file(WRITE "${NST_GGML_METAL}" "${NST_GGML_METAL_TEXT}")
endif()

# The library polls cancel only between DiT steps. Poll it between the loading and encoding
# stages as well, so that STOP does not wait for all of them.
set(NST_ACESTEP_SYNTH "${NST_ACESTEP_SOURCE}/src/pipeline-synth.cpp")
file(READ "${NST_ACESTEP_SYNTH}" NST_ACESTEP_SYNTH_TEXT)
if(NOT NST_ACESTEP_SYNTH_TEXT MATCHES "nst_stopped")
    macro(nst_patch_synth from to)
        string(REPLACE "${from}" "${to}" NST_PATCHED "${NST_ACESTEP_SYNTH_TEXT}")
        if(NST_PATCHED STREQUAL NST_ACESTEP_SYNTH_TEXT)
            message(FATAL_ERROR "ACE-Step cancel patch no longer applies: ${from}")
        endif()
        set(NST_ACESTEP_SYNTH_TEXT "${NST_PATCHED}")
    endmacro()
    nst_patch_synth("static bool pinned_encode_src_and_timbre("
        "static thread_local bool (*nst_cancel)(void *) = nullptr;\nstatic thread_local void * nst_cancel_data = nullptr;\nstatic bool nst_stopped() {\n    return nst_cancel && nst_cancel(nst_cancel_data);\n}\n\nstatic bool pinned_encode_src_and_timbre(")
    nst_patch_synth("    bool        need_vae_pin" "    if (nst_stopped()) {\n        return false;\n    }\n    bool        need_vae_pin")
    nst_patch_synth("    ops_encode_timbre(ctx, ref_audio, ref_len"
        "    if (nst_stopped()) {\n        return false;\n    }\n    ops_encode_timbre(ctx, ref_audio, ref_len")
    foreach(stage IN ITEMS "ops_resolve_params(ctx" "ops_encode_text(ctx" "ops_build_context(ctx")
        nst_patch_synth("    if (${stage}" "    if (nst_stopped() || ${stage}")
    endforeach()
    nst_patch_synth("    const std::string & task = reqs[0].task_type;\n    if (task == TASK_TEXT2MUSIC)"
        "    nst_cancel      = cancel;\n    nst_cancel_data = cancel_data;\n    const std::string & task = reqs[0].task_type;\n    if (task == TASK_TEXT2MUSIC)")
    file(WRITE "${NST_ACESTEP_SYNTH}" "${NST_ACESTEP_SYNTH_TEXT}")
endif()

set(GGML_NATIVE OFF CACHE BOOL "" FORCE) # The plug-in runs on other Macs too.
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_METAL ON CACHE BOOL "" FORCE)
set(GGML_METAL_EMBED_LIBRARY ON CACHE BOOL "" FORCE)
set(GGML_BLAS ON CACHE BOOL "" FORCE)
set(GGML_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GGML_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${NST_ACESTEP_SOURCE}/ggml" "${CMAKE_CURRENT_BINARY_DIR}/_deps/nst_ggml-build" EXCLUDE_FROM_ALL)

add_library(nst-acestep STATIC
    "${NST_ACESTEP_SOURCE}/src/request.cpp"
    "${NST_ACESTEP_SOURCE}/src/model-store.cpp"
    "${NST_ACESTEP_SOURCE}/src/pipeline-synth.cpp"
    "${NST_ACESTEP_SOURCE}/src/pipeline-synth-ops.cpp"
    "${NST_ACESTEP_SOURCE}/vendor/yyjson/yyjson.c")
target_include_directories(nst-acestep SYSTEM PUBLIC
    "${NST_ACESTEP_SOURCE}/src" "${NST_ACESTEP_SOURCE}/ggml/include"
    "${NST_ACESTEP_SOURCE}/vendor/yyjson")
target_include_directories(nst-acestep PRIVATE "${NST_ACESTEP_SOURCE}" "${NST_ACESTEP_SOURCE}/vendor/yyjson")
target_compile_options(nst-acestep PRIVATE -w)
target_link_libraries(nst-acestep PRIVATE ggml ggml-base ggml-cpu ggml-metal ggml-blas)
# DiT tensor names are longer than ggml's default limit; every ggml user must agree on it.
target_compile_definitions(nst-acestep PUBLIC GGML_MAX_NAME=128)
foreach(target IN ITEMS ggml ggml-base ggml-cpu ggml-metal ggml-blas)
    target_compile_definitions(${target} PRIVATE GGML_MAX_NAME=128)
endforeach()
