#pragma once

#include <cstdint>

#ifdef _WIN32
#  ifdef PIXPEEK_PLUGIN_EXPORTS
#    define PP_API __declspec(dllexport)
#  else
#    define PP_API __declspec(dllimport)
#  endif
#  define PP_CALL __cdecl
#else
#  define PP_API
#  define PP_CALL
#endif

#define PIXPEEK_PLUGIN_API_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PPImageResult {
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint16_t bpp;
    uint8_t has_alpha;
    uint8_t is_animated;
    uint8_t* bgra_pixels;       // Frame 0 BGRA buffer (top-down), or contiguous if frame_count==1
    uint32_t frame_count;       // >= 1
    uint8_t** frame_buffers;    // Array of frame_count BGRA pointers (optional if frame_count > 1)
    uint32_t* frame_delays_ms;  // Array of frame_count delays in ms (optional if frame_count > 1)
    uint32_t loop_count;
    wchar_t format_name[64];
    void* internal_ctx;
} PPImageResult;

typedef uint32_t (PP_CALL *PFN_pp_get_api_version)(void);
typedef int32_t  (PP_CALL *PFN_pp_decode_file)(const wchar_t* path, uint32_t target_w, uint32_t target_h, PPImageResult* out_result);
typedef void     (PP_CALL *PFN_pp_free_result)(PPImageResult* result);
typedef void     (PP_CALL *PFN_pp_trim_caches)(void);
// Optional v1 extensions (resolved via GetProcAddress if exported by plugin)
typedef int32_t  (PP_CALL *PFN_pp_decode_page)(const wchar_t* path, uint32_t page_index, uint32_t target_w, uint32_t target_h, PPImageResult* out_result, uint32_t* out_total_pages);
typedef int32_t  (PP_CALL *PFN_pp_encode_file)(const wchar_t* path, const uint8_t* bgra_pixels, uint32_t width, uint32_t height, uint32_t stride, uint8_t has_alpha, int32_t quality);

#ifdef PIXPEEK_PLUGIN_EXPORTS
PP_API uint32_t PP_CALL pp_get_api_version(void);
PP_API int32_t  PP_CALL pp_decode_file(const wchar_t* path, uint32_t target_w, uint32_t target_h, PPImageResult* out_result);
PP_API void     PP_CALL pp_free_result(PPImageResult* result);
PP_API void     PP_CALL pp_trim_caches(void);
#endif

#ifdef __cplusplus
}
#endif
