cmake_minimum_required(VERSION 3.24)
project(MinvexUpgrade LANGUAGES CXX)

# The fixture writer and reader are separate processes built against distinct SDKs.
find_package(Minvex ${SDK_VERSION} EXACT REQUIRED CONFIG COMPONENTS scene_io ui quality
    OPTIONAL_COMPONENTS plugins PATHS "${Minvex_DIR}" NO_DEFAULT_PATH)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
if(EXPECT_PLUGINS)
    if(NOT Minvex_plugins_FOUND OR NOT TARGET minvex::plugins)
        message(FATAL_ERROR "Expected an SDK with plugins")
    endif()
elseif(Minvex_plugins_FOUND OR TARGET minvex::plugins)
    message(FATAL_ERROR "Expected an SDK without plugins")
endif()

add_executable(minvex_upgrade Projects.cpp)
target_link_libraries(minvex_upgrade PRIVATE minvex::scene_io minvex::ui minvex::quality)
target_compile_definitions(minvex_upgrade PRIVATE EXPECT_VERSION="${SDK_VERSION}")
