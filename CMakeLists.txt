cmake_minimum_required(VERSION 3.20)
project(PixPeek VERSION 1.0.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

option(PIXPEEK_BUILD_PLUGINS "Build lazy-loaded format plugins" ON)
option(PIXPEEK_EMBED_PLUGINS "Embed compressed plugin DLLs inside PixPeek.exe for single-file portability" ON)
option(PIXPEEK_BUILD_TESTS "Build unit tests" ON)

if(MSVC)
    add_compile_options(/W3 /MP /bigobj $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
    add_compile_definitions(
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
    # Keep release binaries lean without bloating WorkingSet
    add_link_options($<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF>)
endif()

add_library(pixpeek_core STATIC
    src/core/UtfUtils.cpp
    src/core/IniConfig.cpp
    src/core/CliParser.cpp
    src/core/FileList.cpp
    src/core/ParallelFor.cpp
    src/platform/ResidentHost.cpp
    src/platform/WinIntegration.cpp
    src/platform/DpiLayout.cpp
)
target_include_directories(pixpeek_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(pixpeek_core PUBLIC
    user32
    gdi32
    shell32
    shlwapi
    advapi32
    ole32
)

set(PIXPEEK_EXE_DEPS pixpeek_core)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PixPeekZlib.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/PixPeekZlib.cmake")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/codecs/CMakeLists.txt")
    add_subdirectory(src/codecs)
    list(APPEND PIXPEEK_EXE_DEPS pixpeek_codecs)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/editor/CMakeLists.txt")
    add_subdirectory(src/editor)
    list(APPEND PIXPEEK_EXE_DEPS pixpeek_editor)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/CMakeLists.txt")
    add_subdirectory(src/tools)
    list(APPEND PIXPEEK_EXE_DEPS pixpeek_tools)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/CMakeLists.txt")
    add_subdirectory(src/ui)
    list(APPEND PIXPEEK_EXE_DEPS pixpeek_ui)
endif()

if(PIXPEEK_BUILD_PLUGINS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/plugins/CMakeLists.txt")
    add_subdirectory(plugins)
endif()

set(PIXPEEK_EMBEDDED_PLUGINS_RC "")
if(PIXPEEK_BUILD_PLUGINS AND PIXPEEK_EMBED_PLUGINS)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(PIXPEEK_PLUGIN_TARGETS pp_heif pp_avif pp_raw pp_svg pp_jp2 pp_jls pp_jxl pp_pdf pp_ecw)
    set(PIXPEEK_PLUGIN_FILES "")
    foreach(_pt ${PIXPEEK_PLUGIN_TARGETS})
        if(TARGET ${_pt})
            list(APPEND PIXPEEK_PLUGIN_FILES "$<TARGET_FILE:${_pt}>")
        endif()
    endforeach()
    set(PIXPEEK_EMBED_DIR "${CMAKE_BINARY_DIR}/embedded_plugins")
    set(PIXPEEK_EMBEDDED_PLUGINS_RC "${PIXPEEK_EMBED_DIR}/embedded_plugins.rc")
    add_custom_command(
        OUTPUT "${PIXPEEK_EMBEDDED_PLUGINS_RC}"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pack_plugins.py"
                "${PIXPEEK_EMBED_DIR}" ${PIXPEEK_PLUGIN_FILES}
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pack_plugins.py" ${PIXPEEK_PLUGIN_TARGETS}
        COMMENT "Packing compressed lazy plugins into PixPeek.exe resources"
        VERBATIM
    )
endif()

add_executable(PixPeek WIN32
    src/main.cpp
    assets/PixPeek.rc
    ${PIXPEEK_EMBEDDED_PLUGINS_RC}
)
target_link_libraries(PixPeek PRIVATE ${PIXPEEK_EXE_DEPS} delayimp)
if(MSVC)
    target_link_options(PixPeek PRIVATE
        /DELAYLOAD:shell32.dll
        /DELAYLOAD:ole32.dll
        /DELAYLOAD:oleaut32.dll
        /DELAYLOAD:comdlg32.dll
        /DELAYLOAD:comctl32.dll
        /DELAYLOAD:shlwapi.dll
    )
endif()

if(PIXPEEK_BUILD_TESTS)
    enable_testing()
    add_executable(m1_tests tests/unit/m1_tests.cpp)
    target_link_libraries(m1_tests PRIVATE pixpeek_core)
    add_test(NAME m1_tests COMMAND m1_tests)

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit/CMakeLists.txt")
        add_subdirectory(tests/unit)
    endif()
endif()
