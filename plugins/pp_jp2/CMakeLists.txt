include(FetchContent)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_STATIC_LIBS ON CACHE BOOL "" FORCE)
set(BUILD_CODEC OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_DOC OFF CACHE BOOL "" FORCE)
set(BUILD_THIRDPARTY OFF CACHE BOOL "" FORCE)
set(BUILD_PKGCONFIG_FILES OFF CACHE BOOL "" FORCE)
set(BUILD_JPIP OFF CACHE BOOL "" FORCE)
set(BUILD_JAVA OFF CACHE BOOL "" FORCE)
set(BUILD_VIEWER OFF CACHE BOOL "" FORCE)

FetchContent_Declare(openjpeg
    URL "https://github.com/uclouvain/openjpeg/archive/refs/tags/v2.5.2.tar.gz"
)
FetchContent_MakeAvailable(openjpeg)

foreach(_t openjp2 openjp2_static)
    if(TARGET ${_t} AND MSVC)
        target_compile_options(${_t} PRIVATE /W0)
    endif()
endforeach()

set(_opj_target openjp2)
if(TARGET openjp2_static)
    set(_opj_target openjp2_static)
endif()

add_library(pp_jp2 SHARED pp_jp2.cpp)
set_target_properties(pp_jp2 PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_jp2 PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${openjpeg_SOURCE_DIR}/src/lib/openjp2"
    "${openjpeg_BINARY_DIR}/src/lib/openjp2"
)
target_compile_definitions(pp_jp2 PRIVATE PIXPEEK_PLUGIN_EXPORTS OPJ_STATIC)
target_link_libraries(pp_jp2 PRIVATE ${_opj_target})
