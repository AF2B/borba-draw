# Pure C++: no Qt, no I/O. Nothing in here may depend on another layer.
file(GLOB BORBA_DOMAIN_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_library(borba_draw_domain STATIC ${BORBA_DOMAIN_SOURCES})
target_include_directories(borba_draw_domain PUBLIC "${CMAKE_SOURCE_DIR}/include")
target_link_libraries(borba_draw_domain PRIVATE borba_warnings PUBLIC borba_sanitizers)
