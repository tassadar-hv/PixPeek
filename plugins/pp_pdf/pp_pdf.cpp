#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#undef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000000
#ifndef PIXPEEK_PLUGIN_EXPORTS
#define PIXPEEK_PLUGIN_EXPORTS
#endif
#include "PixPeekPlugin.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <d2d1_1.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <roapi.h>
#include <shcore.h>
#include <thread>
#include <windows.data.pdf.h>
#include <windows.data.pdf.interop.h>
#include <windows.foundation.h>
#include <windows.h>
#include <windows.storage.streams.h>
#include <winstring.h>
#include <wrl/client.h>
#include <wrl/implements.h>

using Microsoft::WRL::ComPtr;
using namespace ABI::Windows::Data::Pdf;
using namespace ABI::Windows::Foundation;
using namespace ABI::Windows::Storage;
using namespace ABI::Windows::Storage::Streams;

namespace {

struct PdfAllocCtx {
    uint8_t* pixels = nullptr;
    bool isVirtual = false;
};

uint8_t* AllocPixels(size_t bytes, bool& outIsVirtual) {
    if (bytes >= 256 * 1024) {
        outIsVirtual = true;
        return static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    }
    outIsVirtual = false;
    return static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), 0, bytes));
}

using PFN_PdfCreateRenderer = HRESULT (WINAPI*)(IDXGIDevice*, IPdfRendererNative**);

template <typename TOpArg, typename TOutIface>
HRESULT WaitForAsyncOp(IAsyncOperation<TOpArg>* op, TOutIface* outVal) {
    if (!op || !outVal) return E_POINTER;
    HANDLE evt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!evt) return E_OUTOFMEMORY;

    struct Handler : Microsoft::WRL::RuntimeClass<
        Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
        IAsyncOperationCompletedHandler<TOpArg>> {
        HANDLE hEvent = nullptr;
        HRESULT STDMETHODCALLTYPE Invoke(IAsyncOperation<TOpArg>*, AsyncStatus) override {
            if (hEvent) SetEvent(hEvent);
            return S_OK;
        }
    };

    auto handler = Microsoft::WRL::Make<Handler>();
    handler->hEvent = evt;
    HRESULT hr = op->put_Completed(handler.Get());
    if (SUCCEEDED(hr)) {
        DWORD wait = WaitForSingleObject(evt, 30000);
        if (wait == WAIT_OBJECT_0) {
            hr = op->GetResults(outVal);
        } else {
            hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
    }
    CloseHandle(evt);
    return hr;
}

int32_t RenderPdfPageMta(const wchar_t* path,
                         uint32_t pageIndex,
                         uint32_t targetW,
                         uint32_t targetH,
                         PPImageResult* outResult,
                         uint32_t* outTotalPages) {
    HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
    bool didInit = SUCCEEDED(hrInit);

    int32_t rc = 0;
    do {
        HMODULE hPdfDll = LoadLibraryW(L"windows.data.pdf.dll");
        if (!hPdfDll) { rc = 10; break; }
        auto fnCreateRenderer = reinterpret_cast<PFN_PdfCreateRenderer>(
            GetProcAddress(hPdfDll, "PdfCreateRenderer"));
        if (!fnCreateRenderer) { FreeLibrary(hPdfDll); rc = 11; break; }

        ComPtr<IRandomAccessStream> stream;
        HRESULT hr = CreateRandomAccessStreamOnFile(path, FileAccessMode_Read, IID_PPV_ARGS(&stream));
        if (FAILED(hr) || !stream) { FreeLibrary(hPdfDll); rc = 12; break; }

        HSTRING hClassName = nullptr;
        HSTRING_HEADER hHeader{};
        hr = WindowsCreateStringReference(RuntimeClass_Windows_Data_Pdf_PdfDocument,
                                          static_cast<UINT32>(std::wcslen(RuntimeClass_Windows_Data_Pdf_PdfDocument)),
                                          &hHeader, &hClassName);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 13; break; }

        ComPtr<IPdfDocumentStatics> statics;
        hr = RoGetActivationFactory(hClassName, IID_PPV_ARGS(&statics));
        if (FAILED(hr) || !statics) { FreeLibrary(hPdfDll); rc = 14; break; }

        ComPtr<IAsyncOperation<PdfDocument*>> loadOp;
        hr = statics->LoadFromStreamAsync(stream.Get(), &loadOp);
        if (FAILED(hr) || !loadOp) { FreeLibrary(hPdfDll); rc = 15; break; }

        ComPtr<IPdfDocument> doc;
        hr = WaitForAsyncOp<PdfDocument*, IPdfDocument*>(loadOp.Get(), &doc);
        if (FAILED(hr) || !doc) { FreeLibrary(hPdfDll); rc = 16; break; }

        UINT32 pageCount = 0;
        doc->get_PageCount(&pageCount);
        if (pageCount == 0) { FreeLibrary(hPdfDll); rc = 17; break; }
        if (outTotalPages) *outTotalPages = pageCount;

        uint32_t clampedPage = (pageIndex < pageCount) ? pageIndex : 0u;
        ComPtr<IPdfPage> page;
        hr = doc->GetPage(clampedPage, &page);
        if (FAILED(hr) || !page) { FreeLibrary(hPdfDll); rc = 18; break; }

        Size pageSize{};
        page->get_Size(&pageSize);
        if (pageSize.Width <= 0.0f || pageSize.Height <= 0.0f) { FreeLibrary(hPdfDll); rc = 19; break; }

        // Render at native 96-DPI DIP size (or scaled to targetW/targetH if requested)
        double outW = pageSize.Width;
        double outH = pageSize.Height;
        if (targetW > 0 && targetH > 0) {
            outW = targetW;
            outH = targetH;
        }
        constexpr double kMaxPdfDim = 8192.0;
        if (outW > kMaxPdfDim || outH > kMaxPdfDim) {
            double s = std::min(kMaxPdfDim / outW, kMaxPdfDim / outH);
            outW *= s;
            outH *= s;
        }
        uint32_t w = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(outW)));
        uint32_t h = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(outH)));

        // Software WARP D3D11 + D2D1 device so rendering works cleanly on any machine/headless session
        ComPtr<ID3D11Device> d3dDev;
        ComPtr<ID3D11DeviceContext> d3dCtx;
        D3D_FEATURE_LEVEL fl{};
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                               D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                               D3D11_SDK_VERSION, &d3dDev, &fl, &d3dCtx);
        if (FAILED(hr) || !d3dDev) { FreeLibrary(hPdfDll); rc = 20; break; }

        ComPtr<IDXGIDevice> dxgiDev;
        hr = d3dDev.As(&dxgiDev);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 21; break; }

        ComPtr<ID2D1Factory1> d2dFactory;
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2dFactory));
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 22; break; }

        ComPtr<ID2D1Device> d2dDev;
        hr = d2dFactory->CreateDevice(dxgiDev.Get(), &d2dDev);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 23; break; }

        ComPtr<ID2D1DeviceContext> d2dCtx;
        hr = d2dDev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &d2dCtx);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 24; break; }

        ComPtr<IPdfRendererNative> renderer;
        hr = fnCreateRenderer(dxgiDev.Get(), &renderer);
        if (FAILED(hr) || !renderer) { FreeLibrary(hPdfDll); rc = 25; break; }

        D3D11_TEXTURE2D_DESC td{};
        td.Width = w;
        td.Height = h;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET;

        ComPtr<ID3D11Texture2D> rtTex;
        hr = d3dDev->CreateTexture2D(&td, nullptr, &rtTex);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 26; break; }

        ComPtr<IDXGISurface> dxgiSurf;
        hr = rtTex.As(&dxgiSurf);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 27; break; }

        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        ComPtr<ID2D1Bitmap1> targetBmp;
        hr = d2dCtx->CreateBitmapFromDxgiSurface(dxgiSurf.Get(), &bp, &targetBmp);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 28; break; }

        d2dCtx->SetTarget(targetBmp.Get());
        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(D2D1::ColorF::White, 1.0f));

        PDF_RENDER_PARAMS params = PdfRenderParams(
            D2D1::RectF(0.0f, 0.0f, pageSize.Width, pageSize.Height),
            w, h,
            D2D1::ColorF(D2D1::ColorF::White, 1.0f),
            FALSE);
        hr = renderer->RenderPageToDeviceContext(page.Get(), d2dCtx.Get(), &params);
        HRESULT hrEnd = d2dCtx->EndDraw();
        if (FAILED(hr) || FAILED(hrEnd)) { FreeLibrary(hPdfDll); rc = 29; break; }

        // Readback via staging texture
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        hr = d3dDev->CreateTexture2D(&td, nullptr, &staging);
        if (FAILED(hr)) { FreeLibrary(hPdfDll); rc = 30; break; }

        d3dCtx->CopyResource(staging.Get(), rtTex.Get());

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = d3dCtx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr) || !mapped.pData) { FreeLibrary(hPdfDll); rc = 31; break; }

        uint32_t dstStride = w * 4u;
        auto* ctx = new PdfAllocCtx();
        ctx->pixels = AllocPixels(static_cast<size_t>(dstStride) * h, ctx->isVirtual);
        if (!ctx->pixels) {
            delete ctx;
            d3dCtx->Unmap(staging.Get(), 0);
            FreeLibrary(hPdfDll);
            rc = 32;
            break;
        }

        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* srcRow = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
            uint8_t* dstRow = ctx->pixels + static_cast<size_t>(y) * dstStride;
            std::memcpy(dstRow, srcRow, dstStride);
            for (uint32_t x = 0; x < w; ++x) dstRow[x * 4 + 3] = 255;
        }
        d3dCtx->Unmap(staging.Get(), 0);

        outResult->width = w;
        outResult->height = h;
        outResult->stride = dstStride;
        outResult->bpp = 24;
        outResult->has_alpha = 0;
        outResult->is_animated = 0;
        outResult->bgra_pixels = ctx->pixels;
        outResult->frame_count = 1;
        outResult->internal_ctx = ctx;
        wcscpy_s(outResult->format_name, L"PDF (Windows.Data.Pdf)");

        // Release COM objects before FreeLibrary(hPdfDll)
        staging.Reset();
        targetBmp.Reset();
        dxgiSurf.Reset();
        rtTex.Reset();
        renderer.Reset();
        d2dCtx.Reset();
        d2dDev.Reset();
        d2dFactory.Reset();
        dxgiDev.Reset();
        d3dCtx.Reset();
        d3dDev.Reset();
        page.Reset();
        doc.Reset();
        loadOp.Reset();
        statics.Reset();
        stream.Reset();
        FreeLibrary(hPdfDll);
        rc = 0;
    } while (false);

    if (didInit) RoUninitialize();
    return rc;
}

} // namespace

extern "C" {

PP_API uint32_t PP_CALL pp_get_api_version(void) {
    return PIXPEEK_PLUGIN_API_VERSION;
}

PP_API int32_t PP_CALL pp_decode_page(const wchar_t* path,
                                      uint32_t page_index,
                                      uint32_t target_w,
                                      uint32_t target_h,
                                      PPImageResult* out_result,
                                      uint32_t* out_total_pages) {
    if (!path || !out_result) return 1;
    std::memset(out_result, 0, sizeof(*out_result));
    if (out_total_pages) *out_total_pages = 0;

    int32_t rc = 1;
    std::thread worker([&]() {
        rc = RenderPdfPageMta(path, page_index, target_w, target_h, out_result, out_total_pages);
    });
    worker.join();
    return rc;
}

PP_API int32_t PP_CALL pp_decode_file(const wchar_t* path, uint32_t target_w, uint32_t target_h, PPImageResult* out_result) {
    return pp_decode_page(path, 0, target_w, target_h, out_result, nullptr);
}

PP_API void PP_CALL pp_free_result(PPImageResult* result) {
    if (!result) return;
    if (result->internal_ctx) {
        auto* ctx = static_cast<PdfAllocCtx*>(result->internal_ctx);
        if (ctx->pixels) {
            if (ctx->isVirtual) VirtualFree(ctx->pixels, 0, MEM_RELEASE);
            else HeapFree(GetProcessHeap(), 0, ctx->pixels);
        }
        delete ctx;
    }
    std::memset(result, 0, sizeof(*result));
}

PP_API void PP_CALL pp_trim_caches(void) {}

} // extern "C"
