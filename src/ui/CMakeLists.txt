# Qt Widgets interface: canvas, tools, panels, dialogs and the main window.
file(GLOB_RECURSE BORBA_UI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp")
file(GLOB BORBA_UI_HEADERS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/include/borba/draw/ui/*.hpp")

qt_add_library(borba_draw_ui STATIC ${BORBA_UI_SOURCES} ${BORBA_UI_HEADERS})
target_include_directories(borba_draw_ui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# One version for the window, the About box and the packages: the project's.
target_compile_definitions(borba_draw_ui PUBLIC BORBADRAW_VERSION="${PROJECT_VERSION}")
target_link_libraries(borba_draw_ui
    PRIVATE borba_warnings
    PUBLIC borba_draw_application borba_draw_infra Qt6::Widgets)

# The BORBA fonts travel inside the executable: no installation needed on Windows.
qt_add_resources(borba_draw_ui "fonts"
    PREFIX "/fonts"
    BASE "${CMAKE_SOURCE_DIR}/resources/fonts"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/fonts/Inter.ttf"
        "${CMAKE_SOURCE_DIR}/resources/fonts/Inter-Italic.ttf"
        "${CMAKE_SOURCE_DIR}/resources/fonts/JetBrainsMono.ttf")

qt_add_translations(borba_draw_ui
    TS_FILES "${CMAKE_SOURCE_DIR}/translations/borbadraw_pt_BR.ts"
    RESOURCE_PREFIX "/i18n"
    SOURCES ${BORBA_UI_SOURCES} ${BORBA_UI_HEADERS}
    LUPDATE_OPTIONS -no-obsolete -locations none)
