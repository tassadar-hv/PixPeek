include(FetchContent)

set(WEBP_BUILD_ANIM_UTILS OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_CWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_DWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_GIF2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_IMG2WEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_VWEBP OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_WEBPINFO OFF CACHE BOOL "" FORCE)
set(WEBP_BUILD_LIBWEBPMUX ON CACHE BOOL "" FORCE)
set(WEBP_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(WEBP_UNICODE ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(libwebp
    URL "https://github.com/webmproject/libwebp/archive/refs/tags/v1.4.0.tar.gz"
)
FetchContent_MakeAvailable(libwebp)

# Suppress noisy upstream warnings in third-party WebP targets
foreach(_t webp webpdecoder webpdemux libwebpmux sharpyuv)
    if(TARGET ${_t} AND MSVC)
        target_compile_options(${_t} PRIVATE /W0)
    endif()
endforeach()

add_library(pixpeek_codecs STATIC
    FormatSniffer.cpp
    WicCoreCodec.cpp
    ApngDecoder.cpp
    WebpCodec.cpp
    ExtraCodecs.cpp
    PluginManager.cpp
    CodecService.cpp
)
target_include_directories(pixpeek_codecs PUBLIC
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/src"
    "${libwebp_SOURCE_DIR}/src"
)
target_link_libraries(pixpeek_codecs PUBLIC
    pixpeek_core
    pixpeek_zlib
    webp
    webpdemux
    windowscodecs
    ole32
    gdi32
)
target_compile_definitions(pixpeek_codecs PUBLIC PIXPEEK_HAS_CODECS=1)
