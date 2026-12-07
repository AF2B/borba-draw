# Developer tools, never installed.

# The README showcase, drawn by the real engine. `make showcase` refreshes the published copy;
# the test below keeps the generator working.
add_executable(borbadraw_showcase showcase/main.cpp)
target_link_libraries(borbadraw_showcase PRIVATE borba_draw_application borba_draw_infra borba_warnings)

# Timings of a large, finely cut drawing: `make bench`.
add_executable(borbadraw_bench bench/main.cpp)
target_link_libraries(borbadraw_bench PRIVATE borba_draw_application borba_draw_infra borba_warnings)

if(BUILD_TESTING)
    add_test(NAME tools.showcase
        COMMAND borbadraw_showcase
            "${CMAKE_SOURCE_DIR}/resources/fonts"
            "${CMAKE_CURRENT_BINARY_DIR}/showcase.bdraw"
            "${CMAKE_CURRENT_BINARY_DIR}/showcase.png")
    set_tests_properties(tools.showcase PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
