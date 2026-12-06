if(NOT TARGET pixpeek_zlib)
    include(FetchContent)
    FetchContent_Declare(zlib
        URL "https://github.com/madler/zlib/archive/refs/tags/v1.3.1.tar.gz"
    )
    FetchContent_GetProperties(zlib)
    if(NOT zlib_POPULATED)
        FetchContent_Populate(zlib)
    endif()

    set(ZLIB_SOURCES
        "${zlib_SOURCE_DIR}/adler32.c"
        "${zlib_SOURCE_DIR}/compress.c"
        "${zlib_SOURCE_DIR}/crc32.c"
        "${zlib_SOURCE_DIR}/deflate.c"
        "${zlib_SOURCE_DIR}/gzclose.c"
        "${zlib_SOURCE_DIR}/gzlib.c"
        "${zlib_SOURCE_DIR}/gzread.c"
        "${zlib_SOURCE_DIR}/gzwrite.c"
        "${zlib_SOURCE_DIR}/infback.c"
        "${zlib_SOURCE_DIR}/inffast.c"
        "${zlib_SOURCE_DIR}/inflate.c"
        "${zlib_SOURCE_DIR}/inftrees.c"
        "${zlib_SOURCE_DIR}/trees.c"
        "${zlib_SOURCE_DIR}/uncompr.c"
        "${zlib_SOURCE_DIR}/zutil.c"
    )
    add_library(pixpeek_zlib STATIC ${ZLIB_SOURCES})
    target_include_directories(pixpeek_zlib PUBLIC "${zlib_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(pixpeek_zlib PRIVATE /W0)
    endif()
endif()
