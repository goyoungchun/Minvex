cmake_minimum_required(VERSION 3.24)

# Exercise the same script as the tag workflow without creating Git refs.
function(check_tag tag accepted)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DRELEASE_TAG=${tag}" -P "${CMAKE_CURRENT_LIST_DIR}/../../cmake/VerifyReleaseVersion.cmake"
        RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE diagnostic)
    if(accepted)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "Valid tag '${tag}' failed: ${diagnostic}")
        endif()
    elseif(result EQUAL 0 OR NOT diagnostic MATCHES "does not match source version")
        message(FATAL_ERROR "Expected a tag mismatch for '${tag}': ${diagnostic}")
    endif()
endfunction()

check_tag("v${VERSION}" TRUE)
check_tag("v${VERSION}-rc.1" TRUE)
check_tag("v${VERSION}-rc.12" TRUE)
foreach(tag IN ITEMS "" "${VERSION}" "v0.0.0" "v0.0.0-rc.1" "v${VERSION}-rc" "v${VERSION}-rc."
                     "v${VERSION}-rc.a" "v${VERSION}-rc.1.2" "v${VERSION}-beta.1" "v${VERSION}+build")
    check_tag("${tag}" FALSE)
endforeach()
