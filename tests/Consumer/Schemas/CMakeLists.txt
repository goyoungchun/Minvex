cmake_minimum_required(VERSION 3.24)
if(POLICY CMP0141)
    # Match SdkConsumer so compiler detection also works without an MSVC PDB server.
    cmake_policy(SET CMP0141 NEW)
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()
project(MinvexSchemaContracts LANGUAGES CXX)

find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS data_binding behavior interaction timeline exchange field project_profile)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)

add_executable(schema_probe Probe.cpp)
target_compile_features(schema_probe PRIVATE cxx_std_20)
target_link_libraries(schema_probe PRIVATE minvex::data_binding minvex::behavior minvex::interaction
    minvex::timeline minvex::exchange minvex::field minvex::project_profile)

enable_testing()
add_test(NAME schemas.installed COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/Contracts.py"
    "$<TARGET_FILE:schema_probe>" "${Minvex_DATA_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/schema-results.json")
