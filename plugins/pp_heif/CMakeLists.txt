include(FetchContent)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ENABLE_SDL OFF CACHE BOOL "" FORCE)
set(ENABLE_DECODER ON CACHE BOOL "" FORCE)
set(ENABLE_ENCODER OFF CACHE BOOL "" FORCE)

FetchContent_Declare(libde265
    URL "https://github.com/strukturag/libde265/archive/refs/tags/v1.0.15.tar.gz"
)
FetchContent_MakeAvailable(libde265)

if(TARGET de265)
    target_compile_definitions(de265 PUBLIC LIBDE265_STATIC_BUILD=1)
    if(MSVC)
        target_compile_options(de265 PRIVATE /W0)
    endif()
endif()

# Satisfy libheif's find_package(LIBDE265) directly with the static de265 target
set(LIBDE265_FOUND TRUE CACHE BOOL "" FORCE)
set(LIBDE265_VERSION "1.0.15" CACHE STRING "" FORCE)
set(LIBDE265_INCLUDE_DIR "${libde265_SOURCE_DIR}" CACHE PATH "" FORCE)
set(LIBDE265_INCLUDE_DIRS "${libde265_SOURCE_DIR};${libde265_BINARY_DIR}" CACHE STRING "" FORCE)
set(LIBDE265_LIBRARY "de265" CACHE STRING "" FORCE)
set(LIBDE265_LIBRARIES "de265" CACHE STRING "" FORCE)

set(ENABLE_PLUGIN_LOADING OFF CACHE BOOL "" FORCE)
set(WITH_LIBDE265 ON CACHE BOOL "" FORCE)
set(WITH_X265 OFF CACHE BOOL "" FORCE)
set(WITH_AOM_DECODER OFF CACHE BOOL "" FORCE)
set(WITH_AOM_ENCODER OFF CACHE BOOL "" FORCE)
set(WITH_RAV1E OFF CACHE BOOL "" FORCE)
set(WITH_DAV1D OFF CACHE BOOL "" FORCE)
set(WITH_SvtEnc OFF CACHE BOOL "" FORCE)
set(WITH_JPEG_DECODER OFF CACHE BOOL "" FORCE)
set(WITH_JPEG_ENCODER OFF CACHE BOOL "" FORCE)
set(WITH_OpenJPEG_DECODER OFF CACHE BOOL "" FORCE)
set(WITH_OpenJPEG_ENCODER OFF CACHE BOOL "" FORCE)
set(WITH_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(WITH_GDK_PIXBUF OFF CACHE BOOL "" FORCE)

FetchContent_Declare(libheif
    URL "https://github.com/strukturag/libheif/archive/refs/tags/v1.19.5.tar.gz"
)
FetchContent_MakeAvailable(libheif)

if(TARGET heif)
    get_target_property(_heif_defs heif COMPILE_DEFINITIONS)
    if(_heif_defs)
        list(REMOVE_ITEM _heif_defs HAVE_VISIBILITY LIBHEIF_EXPORTS)
    else()
        set(_heif_defs "")
    endif()
    list(APPEND _heif_defs LIBHEIF_STATIC_BUILD=1 LIBDE265_STATIC_BUILD=1)
    set_target_properties(heif PROPERTIES COMPILE_DEFINITIONS "${_heif_defs}")

    get_target_property(_heif_idefs heif INTERFACE_COMPILE_DEFINITIONS)
    if(_heif_idefs)
        list(REMOVE_ITEM _heif_idefs HAVE_VISIBILITY LIBHEIF_EXPORTS)
    else()
        set(_heif_idefs "")
    endif()
    list(APPEND _heif_idefs LIBHEIF_STATIC_BUILD=1 LIBDE265_STATIC_BUILD=1)
    set_target_properties(heif PROPERTIES INTERFACE_COMPILE_DEFINITIONS "${_heif_idefs}")

    if(MSVC)
        target_compile_options(heif PRIVATE /W0)
    endif()
endif()

if(TARGET heifio)
    set_target_properties(heifio PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()
foreach(_t heif-dec heif-enc heif-thumbnailer dec265)
    if(TARGET ${_t})
        set_target_properties(${_t} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
endforeach()

add_library(pp_heif SHARED pp_heif.cpp)
set_target_properties(pp_heif PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_heif PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${libheif_SOURCE_DIR}/libheif/api"
    "${libheif_BINARY_DIR}"
)
target_compile_definitions(pp_heif PRIVATE PIXPEEK_PLUGIN_EXPORTS LIBHEIF_STATIC_BUILD=1 LIBDE265_STATIC_BUILD=1)
target_link_libraries(pp_heif PRIVATE heif de265)
