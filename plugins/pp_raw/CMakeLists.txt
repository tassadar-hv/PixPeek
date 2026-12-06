include(FetchContent)

FetchContent_Declare(libraw
    URL "https://github.com/LibRaw/LibRaw/archive/refs/tags/0.21.3.tar.gz"
)
FetchContent_GetProperties(libraw)
if(NOT libraw_POPULATED)
    FetchContent_Populate(libraw)
endif()

file(GLOB_RECURSE LIBRAW_CPP_SOURCES
    "${libraw_SOURCE_DIR}/src/*.cpp"
)
list(FILTER LIBRAW_CPP_SOURCES EXCLUDE REGEX "_ph\\.cpp$")

add_library(pixpeek_libraw_static STATIC ${LIBRAW_CPP_SOURCES})
target_include_directories(pixpeek_libraw_static PUBLIC "${libraw_SOURCE_DIR}")
target_compile_definitions(pixpeek_libraw_static PUBLIC LIBRAW_NODLL WIN32 _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(pixpeek_libraw_static PRIVATE /W0 /EHsc /bigobj)
endif()

add_library(pp_raw SHARED pp_raw.cpp)
set_target_properties(pp_raw PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_raw PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${libraw_SOURCE_DIR}"
)
target_compile_definitions(pp_raw PRIVATE PIXPEEK_PLUGIN_EXPORTS LIBRAW_NODLL)
target_link_libraries(pp_raw PRIVATE pixpeek_libraw_static ws2_32)
