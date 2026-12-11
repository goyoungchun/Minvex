function(minvex_compile_shader target source)
    get_filename_component(shader_name "${source}" NAME)
    set(output_directory "${CMAKE_CURRENT_BINARY_DIR}/generated/${target}")
    set(output "${output_directory}/${shader_name}.h")
    set(shader_input "${source}")
    set(includes)
    foreach(dependency IN LISTS ARGN)
        if(CMAKE_HOST_WIN32 OR EMSCRIPTEN)
            get_filename_component(include_name "${dependency}" NAME)
            set(copied "${output_directory}/${include_name}")
            get_property(copied_includes TARGET ${target} PROPERTY MINVEX_SHADER_INCLUDES)
            if(NOT copied IN_LIST copied_includes)
                add_custom_command(OUTPUT "${copied}"
                    COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_directory}"
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${dependency}" "${copied}"
                    DEPENDS "${dependency}" VERBATIM)
                set_property(TARGET ${target} APPEND PROPERTY MINVEX_SHADER_INCLUDES "${copied}")
            endif()
            list(APPEND includes "${copied}")
        else()
            list(APPEND includes "${dependency}")
        endif()
    endforeach()
    set(slang hlsl5:metal_macos)
    # Windows embeds DXBC to avoid runtime D3DCompile stalls. Other backend
    # source remains available; no full-Xcode requirement is added on macOS.
    set(bytecode)
    if(CMAKE_HOST_WIN32 AND NOT EMSCRIPTEN)
        set(bytecode --bytecode)
    endif()
    if(EMSCRIPTEN)
        set(bytecode)
        set(slang glsl300es)
        set(shader_input "${output_directory}/${shader_name}")
        add_custom_command(OUTPUT "${shader_input}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_directory}"
            COMMAND "${CMAKE_COMMAND}" "-DINPUT=${source}" "-DOUTPUT=${shader_input}" -P "${PROJECT_SOURCE_DIR}/cmake/WebShader.cmake"
            DEPENDS "${source}" "${PROJECT_SOURCE_DIR}/cmake/WebShader.cmake" VERBATIM)
    endif()
    set(compile_input "${shader_input}")
    set(compile_output "${output}")
    set(compile_directory "${CMAKE_CURRENT_BINARY_DIR}")
    set(prepare_input)
    if(CMAKE_HOST_WIN32)
        # sokol-shdc reads narrow argv on Windows. Use ASCII file names and
        # let CMake handle the source paths and the Unicode working directory.
        file(MAKE_DIRECTORY "${output_directory}")
        set(compile_directory "${output_directory}")
        set(compile_input "${shader_name}")
        set(compile_output "${shader_name}.h")
        if(NOT EMSCRIPTEN)
            set(prepare_input COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${shader_input}" "${output_directory}/${shader_name}")
        endif()
    endif()
    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_directory}"
        ${prepare_input}
        COMMAND "${MINVEX_SOKOL_SHDC}" --input "${compile_input}" --output "${compile_output}"
            --slang "${slang}" --ifdef ${bytecode}
        DEPENDS "${shader_input}" "${MINVEX_SOKOL_SHDC}" ${includes}
        WORKING_DIRECTORY "${compile_directory}"
        COMMENT "Compiling ${shader_name} to ${slang}"
        VERBATIM
    )
    target_sources(${target} PRIVATE "${output}")
    target_include_directories(${target} PRIVATE "${output_directory}")
endfunction()
