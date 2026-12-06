include(FetchContent)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CHARLS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CHARLS_BUILD_FUZZ_TEST OFF CACHE BOOL "" FORCE)
set(CHARLS_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(CHARLS_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(charls
    URL "https://github.com/team-charls/charls/archive/refs/tags/2.4.2.tar.gz"
)
FetchContent_MakeAvailable(charls)

if(TARGET charls AND MSVC)
    target_compile_options(charls PRIVATE /W0)
endif()

add_library(pp_jls SHARED pp_jls.cpp)
set_target_properties(pp_jls PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
    LIBRARY_OUTPUT_DIRECTORY "${PIXPEEK_PLUGINS_OUT}"
)
target_include_directories(pp_jls PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
    "${charls_SOURCE_DIR}/include"
)
target_compile_definitions(pp_jls PRIVATE PIXPEEK_PLUGIN_EXPORTS CHARLS_STATIC)
target_link_libraries(pp_jls PRIVATE charls)
