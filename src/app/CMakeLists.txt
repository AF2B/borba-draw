# The executable: wires the window, the BORBA theme and the translations together.
qt_add_executable(borbadraw main.cpp)
# The Windows executable carries the BORBA mark as its icon.
if(WIN32)
    target_sources(borbadraw PRIVATE "${CMAKE_SOURCE_DIR}/resources/windows/borbadraw.rc")
endif()
target_link_libraries(borbadraw PRIVATE borba_draw_ui borba_warnings)
set_target_properties(borbadraw PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    OUTPUT_NAME borbadraw)

include(GNUInstallDirs)
install(TARGETS borbadraw
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    BUNDLE DESTINATION .)

# Desktop integration on Linux: menu entry and icon.
if(UNIX AND NOT APPLE)
    install(FILES "${CMAKE_SOURCE_DIR}/resources/linux/borbadraw.desktop"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES "${CMAKE_SOURCE_DIR}/resources/linux/borbadraw.svg"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
