# Use cases over the domain: still no Qt and no I/O; engines come in through domain ports.
file(GLOB BORBA_APPLICATION_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_library(borba_draw_application STATIC ${BORBA_APPLICATION_SOURCES})
target_link_libraries(borba_draw_application PRIVATE borba_warnings PUBLIC borba_draw_domain)
