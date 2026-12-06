include(FetchContent)

FetchContent_Declare(libjxl
    URL "https://github.com/libjxl/libjxl/archive/refs/tags/v0.11.1.tar.gz"
)
FetchContent_GetProperties(libjxl)
if(NOT libjxl_POPULATED)
    FetchContent_Populate(libjxl)
endif()

FetchContent_Declare(jxl_highway
    URL "https://github.com/google/highway/archive/457c891775a7397bdb0376bb1031e6e027af1c48.tar.gz"
    SOURCE_DIR "${libjxl_SOURCE_DIR}/third_party/highway"
)
FetchContent_GetProperties(jxl_highway)
if(NOT jxl_highway_POPULATED)
    FetchContent_Populate(jxl_highway)
endif()

FetchContent_Declare(jxl_brotli
    URL "https://github.com/google/brotli/archive/36533a866ed1ca4b75cf049f4521e4ec5fe24727.tar.gz"
    SOURCE_DIR "${libjxl_SOURCE_DIR}/third_party/brotli"
)
FetchContent_GetProperties(jxl_brotli)
if(NOT jxl_brotli_POPULATED)
    FetchContent_Populate(jxl_brotli)
endif()

FetchContent_Declare(jxl_skcms
    URL "https://skia.googlesource.com/skcms/+archive/42030a771244ba67f86b1c1c76a6493f873c5f91.tar.gz"
    SOURCE_DIR "${libjxl_SOURCE_DIR}/third_party/skcms"
)
FetchContent_GetProperties(jxl_skcms)
if(NOT jxl_skcms_POPULATED)
    FetchContent_Populate(jxl_skcms)
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(JPEGXL_STATIC OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_TOOLS OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_JPEGLI OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_JPEGLI_LIBJPEG OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_DOXYGEN OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_MANPAGES OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_BENCHMARK OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_JNI OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_SJPEG OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_OPENEXR OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_SKCMS ON CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_VIEWERS OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_PLUGINS OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_TRANSCODE_JPEG OFF CACHE BOOL "" FORCE)
set(JPEGXL_BUNDLE_LIBPNG OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_AVX512 OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_AVX512_SPR OFF CACHE BOOL "" FORCE)
set(JPEGXL_ENABLE_AVX512_ZEN4 OFF CACHE BOOL "" FORCE)

add_subdirectory("${libjxl_SOURCE_DIR}" "${libjxl_BINARY_DIR}")

foreach(_t jxl jxl_dec jxl_cms jxl_threads jxl_extras_codec hwy brotlicommon brotlidec brotlienc skcms-obj)
    if(TARGET ${_t} AND MSVC)
        target_compile_options(${_t} PRIVATE /W0)
    endif()
endforeach()

add_library(pp_jxl SHARED pp_jxl.cpp)
set_target_properties(pp_jxl PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_jxl PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${libjxl_SOURCE_DIR}/lib/include"
    "${libjxl_BINARY_DIR}/lib/include"
)
target_compile_definitions(pp_jxl PRIVATE PIXPEEK_PLUGIN_EXPORTS JXL_STATIC_DEFINE JXL_THREADS_STATIC_DEFINE)
target_link_libraries(pp_jxl PRIVATE jxl jxl_threads)
