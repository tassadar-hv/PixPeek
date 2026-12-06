add_library(pixpeek_ui STATIC
    SelectionPasteController.cpp
    PaintTools.cpp
    PaintPopups.cpp
    FolderTreePanel.cpp
    ImageCanvas.cpp
    ViewerDialogs.cpp
    ViewerWindow.cpp
)
target_include_directories(pixpeek_ui PUBLIC
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/src"
)
target_link_libraries(pixpeek_ui PUBLIC
    pixpeek_core
    pixpeek_codecs
    pixpeek_editor
    pixpeek_tools
    comctl32
    comdlg32
    dwmapi
)
target_compile_definitions(pixpeek_ui PUBLIC PIXPEEK_HAS_UI=1)
