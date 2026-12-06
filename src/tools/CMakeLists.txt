add_library(pixpeek_tools STATIC
    ThumbnailWindow.cpp
    Slideshow.cpp
    BatchProcessor.cpp
)
target_include_directories(pixpeek_tools PUBLIC
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/src"
)
target_link_libraries(pixpeek_tools PUBLIC
    pixpeek_core
    pixpeek_codecs
    pixpeek_editor
    comctl32
    comdlg32
)
target_compile_definitions(pixpeek_tools PUBLIC PIXPEEK_HAS_TOOLS=1)
