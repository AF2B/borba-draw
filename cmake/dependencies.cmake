# Qt 6 comes from the system (pacman on Arch, the Qt installer or aqt on Windows).
# Catch2 is used when installed; otherwise it is fetched at a pinned tag.
set(BORBA_QT_MINIMUM 6.8)

find_package(Qt6 ${BORBA_QT_MINIMUM} REQUIRED COMPONENTS Core Gui Widgets Svg Network LinguistTools)
qt_standard_project_setup(REQUIRES ${BORBA_QT_MINIMUM})

if(BUILD_TESTING)
    find_package(Qt6 ${BORBA_QT_MINIMUM} REQUIRED COMPONENTS Test)
    find_package(Catch2 3 QUIET)
    if(NOT Catch2_FOUND)
        include(FetchContent)
        message(STATUS "Catch2: not installed, fetching v3.16.1")
        FetchContent_Declare(Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG v3.16.1
            GIT_SHALLOW ON
            SYSTEM)
        FetchContent_MakeAvailable(Catch2)
        list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
    endif()
endif()
