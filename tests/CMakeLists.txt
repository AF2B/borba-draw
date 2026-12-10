include(Catch)

# Domain and application suites are pure C++; infra and ui suites start a Qt application.
function(borba_test_suite name library)
    file(GLOB suite_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${name}/*.cpp")
    add_executable(borba_${name}_tests ${suite_sources} ${ARGN})
    target_include_directories(borba_${name}_tests PRIVATE "${CMAKE_SOURCE_DIR}/tests")
    target_link_libraries(borba_${name}_tests PRIVATE ${library} borba_warnings)
    # GCC at -O2 reports false "maybe uninitialized" warnings for std::variant and std::optional
    # members built inside test fixtures; the production libraries keep the warning on.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(borba_${name}_tests PRIVATE -Wno-maybe-uninitialized)
    endif()
    # PRE_TEST: on Windows the Qt DLLs are only on PATH when the tests run, not at build time.
    catch_discover_tests(borba_${name}_tests
        TEST_PREFIX "${name}."
        DISCOVERY_MODE PRE_TEST
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

borba_test_suite(domain borba_draw_domain)
target_link_libraries(borba_domain_tests PRIVATE Catch2::Catch2WithMain)

borba_test_suite(application borba_draw_application "${CMAKE_SOURCE_DIR}/tests/support/fake_engines.cpp")
target_link_libraries(borba_application_tests PRIVATE Catch2::Catch2WithMain)

borba_test_suite(infra borba_draw_infra "${CMAKE_SOURCE_DIR}/tests/support/qt_main.cpp")
target_link_libraries(borba_infra_tests PRIVATE Catch2::Catch2 Qt6::Widgets)

borba_test_suite(ui borba_draw_ui "${CMAKE_SOURCE_DIR}/tests/support/ui_main.cpp")
target_link_libraries(borba_ui_tests PRIVATE Catch2::Catch2 Qt6::Test)
# The interface suite once more in Brazilian Portuguese, in one run: a translated text that no
# longer fits, or a test that reads English text, shows up here.
add_test(NAME ui.pt_BR COMMAND borba_ui_tests)
set_tests_properties(ui.pt_BR
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;BORBADRAW_LANGUAGE=pt_BR")
