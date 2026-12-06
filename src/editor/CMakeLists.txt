add_library(pixpeek_editor STATIC
    UndoStack.cpp
    ImageOps.cpp
    EditorDialogs.cpp
)
target_include_directories(pixpeek_editor PUBLIC
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/src"
)
target_link_libraries(pixpeek_editor PUBLIC
    pixpeek_core
    pixpeek_codecs
    comctl32
    comdlg32
)
