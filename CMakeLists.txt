cmake_minimum_required(VERSION 3.28)

project(borba-draw
    VERSION 10.0.0
    DESCRIPTION "BorbaDraw: vector illustration for Arch Linux and Windows"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(CTest)
include(warnings)
include(sanitizers)
include(dependencies)

add_subdirectory(src/domain)
add_subdirectory(src/application)
add_subdirectory(src/infra)
add_subdirectory(src/ui)
add_subdirectory(src/app)
add_subdirectory(tools)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
