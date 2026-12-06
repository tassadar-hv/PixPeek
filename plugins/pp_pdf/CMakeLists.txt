add_library(pp_pdf SHARED pp_pdf.cpp)
set_target_properties(pp_pdf PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_pdf PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
)
target_compile_definitions(pp_pdf PRIVATE PIXPEEK_PLUGIN_EXPORTS)
target_link_libraries(pp_pdf PRIVATE
    d3d11
    d2d1
    dxgi
    ole32
    shcore
    runtimeobject
)
