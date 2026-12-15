# Apply the local patch to a build-tree copy, never to the Git submodule.
function(fragmentoy_patch_glslang source_dir staged_dir)
    set(patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/glslang-hoist-constant-arrays.patch")
    if(NOT EXISTS "${source_dir}/CMakeLists.txt")
        message(FATAL_ERROR "glslang submodule is missing; run git submodule update --init --recursive")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse HEAD
        OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${source_dir}" rev-parse --absolute-git-dir
        OUTPUT_VARIABLE git_dir OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${patch}" "${git_dir}/HEAD" "${source_dir}/CMakeLists.txt"
        "${source_dir}/SPIRV/SpvBuilder.cpp" "${source_dir}/SPIRV/SpvBuilder.h")

    file(SHA256 "${patch}" patch_hash)
    file(SHA256 "${source_dir}/SPIRV/SpvBuilder.cpp" cpp_hash)
    file(SHA256 "${source_dir}/SPIRV/SpvBuilder.h" header_hash)
    string(SHA256 key "${revision};${patch_hash};${cpp_hash};${header_hash}")
    set(stamp "${staged_dir}/.fragmentoy-patch")
    if(EXISTS "${stamp}")
        file(READ "${stamp}" previous_key)
        if(previous_key STREQUAL key)
            return()
        endif()
    endif()

    message(STATUS "Applying Fragmentoy glslang constant-array patch")
    file(REMOVE_RECURSE "${staged_dir}")
    file(COPY "${source_dir}/" DESTINATION "${staged_dir}" PATTERN ".git" EXCLUDE)

    # Normalize CRLF from Windows Git checkouts before applying the patch.
    file(READ "${patch}" patch_text)
    string(REPLACE "\r\n" "\n" patch_text "${patch_text}")
    set(local_patch "${staged_dir}/.fragmentoy.patch")
    file(WRITE "${local_patch}" "${patch_text}")
    foreach(file IN ITEMS SPIRV/SpvBuilder.cpp SPIRV/SpvBuilder.h)
        file(READ "${staged_dir}/${file}" content)
        string(REPLACE "\r\n" "\n" content "${content}")
        file(WRITE "${staged_dir}/${file}" "${content}")
    endforeach()
    # Do not let git apply discover the enclosing Fragmentoy repository.
    get_filename_component(ceiling "${staged_dir}" DIRECTORY)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${ceiling}"
        "${GIT_EXECUTABLE}" -c core.autocrlf=false apply --no-index "${local_patch}"
        WORKING_DIRECTORY "${staged_dir}"
        RESULT_VARIABLE result ERROR_VARIABLE error)
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "Cannot apply glslang patch to ${revision}: ${error}")
    endif()
    file(REMOVE "${local_patch}")
    file(WRITE "${stamp}" "${key}")
endfunction()
