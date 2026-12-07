# Qt Widgets interface: canvas, tools, panels, dialogs and the main window.
file(GLOB_RECURSE BORBA_UI_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp")
file(GLOB BORBA_UI_HEADERS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/include/borba/draw/ui/*.hpp")

qt_add_library(borba_draw_ui STATIC ${BORBA_UI_SOURCES} ${BORBA_UI_HEADERS})
target_include_directories(borba_draw_ui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# One version for the window, the About box and the packages: the project's.
target_compile_definitions(borba_draw_ui PUBLIC BORBADRAW_VERSION="${PROJECT_VERSION}")
target_link_libraries(borba_draw_ui
    PRIVATE borba_warnings
    PUBLIC borba_draw_application borba_draw_infra Qt6::Widgets Qt6::Network)

# How releases of this build get installed, hence how it updates itself: the Windows installer
# (msi), the Arch package (pacman, set by the PKGBUILD) or by hand (manual: the release page).
if(WIN32)
    set(BORBADRAW_DEFAULT_UPDATE_CHANNEL msi)
else()
    set(BORBADRAW_DEFAULT_UPDATE_CHANNEL manual)
endif()
set(BORBADRAW_UPDATE_CHANNEL "${BORBADRAW_DEFAULT_UPDATE_CHANNEL}" CACHE STRING
    "How this build updates itself: msi, pacman or manual")
set_property(CACHE BORBADRAW_UPDATE_CHANNEL PROPERTY STRINGS msi pacman manual)
if(NOT BORBADRAW_UPDATE_CHANNEL MATCHES "^(msi|pacman|manual)$")
    message(FATAL_ERROR "BORBADRAW_UPDATE_CHANNEL must be msi, pacman or manual")
endif()
string(TOUPPER "${BORBADRAW_UPDATE_CHANNEL}" BORBADRAW_UPDATE_CHANNEL_NAME)
target_compile_definitions(borba_draw_ui PRIVATE BORBADRAW_UPDATE_CHANNEL_${BORBADRAW_UPDATE_CHANNEL_NAME})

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
