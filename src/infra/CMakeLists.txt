# Adapters: Qt engines behind the domain ports, painting, files, SVG, exports. No widgets.
file(GLOB BORBA_INFRA_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

add_library(borba_draw_infra STATIC ${BORBA_INFRA_SOURCES})
target_link_libraries(borba_draw_infra
    PRIVATE borba_warnings
    PUBLIC borba_draw_domain Qt6::Core Qt6::Gui Qt6::Svg)
