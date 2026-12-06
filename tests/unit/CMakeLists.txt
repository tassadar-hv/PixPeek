add_executable(m2_codec_tests m2_codec_tests.cpp)
target_link_libraries(m2_codec_tests PRIVATE pixpeek_codecs psapi)
add_test(NAME m2_codec_tests COMMAND m2_codec_tests)

if(TARGET pixpeek_ui)
    add_executable(m34_editor_paste_tests m34_editor_paste_tests.cpp)
    target_link_libraries(m34_editor_paste_tests PRIVATE pixpeek_ui pixpeek_editor pixpeek_tools pixpeek_codecs)
    add_test(NAME m34_editor_paste_tests COMMAND m34_editor_paste_tests)
endif()
