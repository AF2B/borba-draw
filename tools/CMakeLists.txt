# Developer tools, never installed.

# The README showcase, drawn by the real engine. `make showcase` refreshes the published copy;
# the test below keeps the generator working.
add_executable(borbadraw_showcase showcase/main.cpp)
target_link_libraries(borbadraw_showcase PRIVATE borba_draw_application borba_draw_infra borba_warnings)

# Timings of a large, finely cut drawing: `make bench`.
add_executable(borbadraw_bench bench/main.cpp)
target_link_libraries(borbadraw_bench PRIVATE borba_draw_application borba_draw_infra borba_warnings)

# The same drawing in the real window: panning, zooming, dragging, guides. `make bench`.
find_package(Qt6 ${BORBA_QT_MINIMUM} REQUIRED COMPONENTS Test)
add_executable(borbadraw_ui_bench ui_bench/main.cpp)
target_link_libraries(borbadraw_ui_bench PRIVATE borba_draw_ui Qt6::Test borba_warnings)

if(BUILD_TESTING)
    add_test(NAME tools.showcase
        COMMAND borbadraw_showcase
            "${CMAKE_SOURCE_DIR}/resources/fonts"
            "${CMAKE_CURRENT_BINARY_DIR}/showcase.bdraw"
            "${CMAKE_CURRENT_BINARY_DIR}/showcase.png")
    set_tests_properties(tools.showcase PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The banner and side panel of the Windows installer, in the BORBA look: `make installer-windows`.
add_executable(borbadraw_installer_art installer_art/main.cpp)
target_link_libraries(borbadraw_installer_art PRIVATE borba_draw_domain Qt6::Gui borba_warnings)
# `cmake --build --target installer_art` draws them into <build>/installer_art.
add_custom_target(installer_art
    COMMAND "${CMAKE_COMMAND}" -E env QT_QPA_PLATFORM=offscreen
        "$<TARGET_FILE:borbadraw_installer_art>"
        "${CMAKE_SOURCE_DIR}/resources/fonts"
        "${CMAKE_BINARY_DIR}/installer_art"
        "${PROJECT_VERSION}"
    DEPENDS borbadraw_installer_art
    VERBATIM)

if(BUILD_TESTING)
    add_test(NAME tools.installer_art
        COMMAND borbadraw_installer_art
            "${CMAKE_SOURCE_DIR}/resources/fonts"
            "${CMAKE_CURRENT_BINARY_DIR}/installer_art"
            "0.0.0")
    set_tests_properties(tools.installer_art PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
