include(FetchContent)

# Help libaom locate Perl automatically on Windows (Git for Windows bundles usr/bin/perl.exe)
if(WIN32 AND NOT PERL_EXECUTABLE)
    find_program(PERL_EXECUTABLE NAMES perl
        HINTS
            "C:/Program Files/Git/usr/bin"
            "C:/Program Files (x86)/Git/usr/bin"
            "$ENV{ProgramFiles}/Git/usr/bin"
            "C:/Strawberry/perl/bin"
    )
endif()

# Pre-populate libaom v3.12.0 from storage.googleapis.com because aomedia.googlesource.com
# tarball URL returns HTTP 503 for automated requests.
FetchContent_Declare(aom_mirror
    URL "https://storage.googleapis.com/aom-releases/libaom-3.12.0.tar.gz"
)
FetchContent_GetProperties(aom_mirror)
if(NOT aom_mirror_POPULATED)
    FetchContent_Populate(aom_mirror)
endif()

set(FETCHCONTENT_SOURCE_DIR_LIBAOM "${aom_mirror_SOURCE_DIR}" CACHE PATH "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(AVIF_CODEC_AOM "LOCAL" CACHE STRING "" FORCE)
set(AVIF_CODEC_AOM_DECODE ON CACHE BOOL "" FORCE)
set(AVIF_CODEC_AOM_ENCODE OFF CACHE BOOL "" FORCE)
set(AVIF_LIBYUV "OFF" CACHE STRING "" FORCE)
set(AVIF_LIBSHARPYUV "OFF" CACHE STRING "" FORCE)
set(AVIF_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(AVIF_BUILD_APPS OFF CACHE BOOL "" FORCE)
set(AVIF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(AVIF_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
set(AOM_TARGET_CPU "generic" CACHE STRING "" FORCE)
set(ENABLE_NASM OFF CACHE BOOL "" FORCE)
set(ENABLE_DOCS OFF CACHE BOOL "" FORCE)
set(ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ENABLE_TOOLS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(libavif
    URL "https://github.com/AOMediaCodec/libavif/archive/refs/tags/v1.2.1.tar.gz"
)
FetchContent_MakeAvailable(libavif)

if(TARGET avif AND MSVC)
    target_compile_options(avif PRIVATE /W0)
endif()
if(TARGET aom AND MSVC)
    target_compile_options(aom PRIVATE /W0)
endif()

add_library(pp_avif SHARED pp_avif.cpp)
set_target_properties(pp_avif PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_avif PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${libavif_SOURCE_DIR}/include"
)
target_compile_definitions(pp_avif PRIVATE PIXPEEK_PLUGIN_EXPORTS)
target_link_libraries(pp_avif PRIVATE avif)
