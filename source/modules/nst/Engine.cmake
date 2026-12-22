set(AVA_NST_DEPS_DIR "${AVA_TEMP_DIR}/_deps")
include("${CMAKE_CURRENT_LIST_DIR}/Dependencies.cmake")

target_include_directories(AVA SYSTEM PRIVATE
    "${nst_sentencepiece_SOURCE_DIR}/src"
    "${AVA_NST_DEPS_DIR}/soxr-src/src")
target_link_libraries(AVA PRIVATE mlx sentencepiece-static soxr)
target_compile_definitions(AVA PRIVATE AVA_NST_RENDERER=1)
if(APPLE)
    include("${CMAKE_CURRENT_LIST_DIR}/AceStep.cmake")
    target_link_libraries(AVA PRIVATE nst-acestep)
    target_compile_definitions(AVA PRIVATE AVA_NST_ACE=1)
endif()

if(APPLE)
    foreach(format IN LISTS AVA_PLUGIN_FORMATS)
        if(TARGET AVA_${format})
            add_custom_command(TARGET AVA_${format} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_BINARY_DIR}/_deps/nst_mlx-build/mlx/backend/metal/kernels/mlx.metallib"
                    "$<TARGET_FILE_DIR:AVA_${format}>/mlx.metallib"
                VERBATIM)
        endif()
    endforeach()
endif()
