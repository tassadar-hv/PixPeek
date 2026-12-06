include(FetchContent)

FetchContent_Declare(lunasvg
    URL "https://github.com/sammycage/lunasvg/archive/refs/tags/v3.5.0.tar.gz"
)
FetchContent_GetProperties(lunasvg)
if(NOT lunasvg_POPULATED)
    FetchContent_Populate(lunasvg)
endif()

# Populate plutovg submodule into lunasvg/plutovg
FetchContent_Declare(plutovg
    URL "https://github.com/sammycage/plutovg/archive/refs/tags/v1.3.3.tar.gz"
    SOURCE_DIR "${lunasvg_SOURCE_DIR}/plutovg"
)
FetchContent_GetProperties(plutovg)
if(NOT plutovg_POPULATED)
    FetchContent_Populate(plutovg)
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(USE_SYSTEM_PLUTOVG OFF CACHE BOOL "" FORCE)
set(PLUTOVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LUNASVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

add_subdirectory("${lunasvg_SOURCE_DIR}" "${lunasvg_BINARY_DIR}")

foreach(_t lunasvg plutovg)
    if(TARGET ${_t} AND MSVC)
        target_compile_options(${_t} PRIVATE /W0)
    endif()
endforeach()

add_library(pp_svg SHARED pp_svg.cpp)
set_target_properties(pp_svg PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_svg PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${lunasvg_SOURCE_DIR}/include"
)
target_compile_definitions(pp_svg PRIVATE PIXPEEK_PLUGIN_EXPORTS LUNASVG_BUILD_STATIC PLUTOVG_BUILD_STATIC)
target_link_libraries(pp_svg PRIVATE lunasvg pixpeek_zlib)
