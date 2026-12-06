#include "SelectionPasteController.h"
#include <algorithm>
#include <cstring>
#include <vector>
#include <objbase.h>
#include <wincodec.h>

namespace pixpeek {

namespace {

int32_t ClampRange(int32_t val, int32_t lo, int32_t hi) {
    if (lo > hi) return lo;
    return std::max(lo, std::min(hi, val));
}

// ---- Clipboard decoding -------------------------------------------------------------
// Order of preference: "PNG" (exact pixels + real alpha, written by browsers, Snipping Tool,
// Photoshop, Telegram...) -> CF_DIB (original data of most apps) -> CF_DIBV5.
// The old reader preferred CF_DIBV5 and guessed the BI_BITFIELDS mask offset: when the
// guess was off by the 12 mask bytes the whole image shifted by 3 px, and the right
// edge wrapped around as a thin strip on the left. Offsets are now derived from the
// header *and* validated against the buffer size, channels are extracted via masks.

UINT PngClipboardFormat() {
    static UINT fmt = RegisterClipboardFormatW(L"PNG");
    return fmt;
}

int MaskShift(uint32_t m) { int s = 0; if (!m) return 0; while (!(m & 1u)) { m >>= 1; ++s; } return s; }
int MaskBits(uint32_t m) { int b = 0; while (m) { b += (m & 1u); m >>= 1; } return b; }
uint8_t ExpandBits(uint32_t v, int bits) {
    if (bits <= 0) return 0;
    if (bits >= 8) return static_cast<uint8_t>(v >> (bits - 8));
    uint32_t maxv = (1u << bits) - 1u;
    return static_cast<uint8_t>((v * 255u + maxv / 2) / maxv);
}

bool DecodeDibToImageBuffer(const uint8_t* dib, size_t dibBytes, ImageBuffer& outImg) {
    outImg.Reset();
    if (!dib || dibBytes < sizeof(BITMAPINFOHEADER)) return false;
    BITMAPINFOHEADER bih;
    std::memcpy(&bih, dib, sizeof(bih));
    if (bih.biSize < sizeof(BITMAPINFOHEADER) || bih.biSize > dibBytes || bih.biWidth <= 0 || bih.biHeight == 0 ||
        bih.biWidth > 65535 || bih.biHeight > 65535 || bih.biHeight < -65535) {
        return false;
    }
    const uint32_t w = static_cast<uint32_t>(bih.biWidth);
    const bool topDown = (bih.biHeight < 0);
    uint32_t h = static_cast<uint32_t>(topDown ? -bih.biHeight : bih.biHeight);
    const uint16_t bpp = bih.biBitCount;
    const DWORD comp = bih.biCompression;
    constexpr DWORD kAlphaBitfields = 6; // BI_ALPHABITFIELDS
    if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32)) return false;
    if (comp != BI_RGB && comp != BI_BITFIELDS && comp != kAlphaBitfields) return false; // no RLE/JPEG/PNG DIBs

    // Channel masks
    uint32_t rM = 0, gM = 0, bM = 0, aM = 0;
    size_t extraMaskBytes = 0;
    if (comp == BI_BITFIELDS || comp == kAlphaBitfields) {
        if (bih.biSize >= 52) {              // V2+ headers carry masks inside
            std::memcpy(&rM, dib + 40, 4); std::memcpy(&gM, dib + 44, 4); std::memcpy(&bM, dib + 48, 4);
            if (bih.biSize >= 56) std::memcpy(&aM, dib + 52, 4);
        } else {                             // plain BITMAPINFOHEADER: masks follow it
            extraMaskBytes = (comp == kAlphaBitfields) ? 16 : 12;
            if (dibBytes < 40 + extraMaskBytes) return false;
            std::memcpy(&rM, dib + 40, 4); std::memcpy(&gM, dib + 44, 4); std::memcpy(&bM, dib + 48, 4);
            if (comp == kAlphaBitfields) std::memcpy(&aM, dib + 52, 4);
        }
    } else if (bpp == 16) {
        rM = 0x7C00; gM = 0x03E0; bM = 0x001F;
    } else if (bpp == 32) {
        rM = 0x00FF0000; gM = 0x0000FF00; bM = 0x000000FF; aM = 0xFF000000;
    }

    uint32_t clrUsed = 0;
    if (bpp <= 8) {
        clrUsed = bih.biClrUsed ? bih.biClrUsed : (1u << bpp);
        if (clrUsed > 256) return false;
    }
    const size_t stride = ((static_cast<size_t>(w) * bpp + 31u) / 32u) * 4u;
    const size_t pixelBytes = stride * h;
    const size_t paletteOff = bih.biSize + extraMaskBytes;
    size_t offset = paletteOff + static_cast<size_t>(clrUsed) * 4;

    // Validate against the real buffer. Some writers omit the 12 BI_BITFIELDS mask bytes
    // (or add them after a V5 header): pick the layout whose pixel block actually fits.
    if (offset + pixelBytes > dibBytes) {
        if (extraMaskBytes && offset - extraMaskBytes + pixelBytes <= dibBytes) {
            offset -= extraMaskBytes;
            // The "masks" we read were really the first pixels: use the standard layout
            if (bpp == 32) { rM = 0x00FF0000; gM = 0x0000FF00; bM = 0x000000FF; aM = 0xFF000000; }
            else { rM = 0xF800; gM = 0x07E0; bM = 0x001F; aM = 0; }
        } else {
            size_t rows = (dibBytes > offset) ? (dibBytes - offset) / stride : 0; // truncated: keep full rows
            if (rows == 0) return false;
            h = static_cast<uint32_t>(rows);
        }
    } else if (!extraMaskBytes && (comp == BI_BITFIELDS) && bih.biSize > 40) {
        // Masks were already read from the header; a writer that ALSO appended 12 mask bytes
        // leaves exactly 12 spare bytes at the end of an exact-size buffer.
        size_t slack = dibBytes - (offset + pixelBytes);
        if (slack == 12 && bih.biSizeImage == pixelBytes) offset += 12;
    }

    if (!outImg.Allocate(w, h, 32, false, L"Clipboard")) return false;
    const uint8_t* pixels = dib + offset;
    const uint8_t* palette = (bpp <= 8) ? dib + paletteOff : nullptr;
    const int rs = MaskShift(rM), gs = MaskShift(gM), bs = MaskShift(bM), as = MaskShift(aM);
    const int rb = MaskBits(rM), gb = MaskBits(gM), bb = MaskBits(bM), ab = MaskBits(aM);
    const bool std32 = (bpp == 32 && rM == 0x00FF0000 && gM == 0x0000FF00 && bM == 0x000000FF);
    bool anyAlpha = false;

    for (uint32_t y = 0; y < h; ++y) {
        const uint32_t sy = topDown ? y : (h - 1 - y);
        const uint8_t* s = pixels + static_cast<size_t>(sy) * stride;
        uint8_t* d = outImg.Row(y);
        if (std32) {
            std::memcpy(d, s, static_cast<size_t>(w) * 4);
            if (aM) for (uint32_t x = 0; x < w; ++x) anyAlpha |= (d[x * 4 + 3] != 0);
            continue;
        }
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t* o = d + x * 4;
            switch (bpp) {
            case 32: case 16: {
                uint32_t v = 0;
                if (bpp == 32) std::memcpy(&v, s + x * 4, 4);
                else { uint16_t v16; std::memcpy(&v16, s + x * 2, 2); v = v16; }
                o[2] = ExpandBits((v & rM) >> rs, rb);
                o[1] = ExpandBits((v & gM) >> gs, gb);
                o[0] = ExpandBits((v & bM) >> bs, bb);
                o[3] = aM ? ExpandBits((v & aM) >> as, ab) : 255;
                if (aM && o[3]) anyAlpha = true;
                break;
            }
            case 24:
                o[0] = s[x * 3 + 0]; o[1] = s[x * 3 + 1]; o[2] = s[x * 3 + 2]; o[3] = 255;
                break;
            default: { // 1/4/8 bpp palette
                uint32_t idx;
                if (bpp == 8) idx = s[x];
                else if (bpp == 4) idx = (s[x >> 1] >> ((x & 1) ? 0 : 4)) & 0x0F;
                else idx = (s[x >> 3] >> (7 - (x & 7))) & 1;
                if (idx >= clrUsed) idx = 0;
                const uint8_t* c = palette + idx * 4;
                o[0] = c[0]; o[1] = c[1]; o[2] = c[2]; o[3] = 255;
                break;
            }
            }
        }
    }

    if (aM && anyAlpha) {
        outImg.hasAlpha = true;
    } else if (bpp == 32) {
        // Most Windows apps leave the alpha byte of 32bpp DIBs at 0 -> opaque
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* d = outImg.Row(y);
            for (uint32_t x = 0; x < w; ++x) d[x * 4 + 3] = 255;
        }
    }
    return true;
}

struct ComInit {
    HRESULT hr;
    ComInit() : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComInit() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

template <class T> void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

bool DecodePngToImageBuffer(const uint8_t* data, size_t bytes, ImageBuffer& outImg) {
    outImg.Reset();
    if (!data || bytes < 8 || bytes > 0x7FFFFFFF) return false;
    ComInit com;
    IWICImagingFactory* fac = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    UINT w = 0, h = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac))) &&
        SUCCEEDED(fac->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(bytes))) &&
        SUCCEEDED(fac->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) &&
        SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 &&
        SUCCEEDED(fac->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                   nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
        outImg.Allocate(w, h, 32, true, L"Clipboard")) {
        ok = SUCCEEDED(conv->CopyPixels(nullptr, outImg.strideBytes, static_cast<UINT>(outImg.buffer.Size()),
                                        outImg.Pixels()));
    }
    SafeRelease(conv); SafeRelease(frame); SafeRelease(dec); SafeRelease(stream); SafeRelease(fac);
    if (!ok) { outImg.Reset(); return false; }
    bool anyTransparent = false;
    for (uint32_t y = 0; y < outImg.height && !anyTransparent; ++y) {
        const uint8_t* r = outImg.Row(y);
        for (uint32_t x = 0; x < outImg.width; ++x) if (r[x * 4 + 3] != 255) { anyTransparent = true; break; }
    }
    outImg.hasAlpha = anyTransparent;
    return true;
}

bool EncodePng(const ImageBuffer& img, std::vector<uint8_t>& out) {
    out.clear();
    ComInit com;
    IWICImagingFactory* fac = nullptr;
    IStream* mem = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* fr = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac))) &&
        SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &mem)) &&
        SUCCEEDED(fac->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
        SUCCEEDED(enc->Initialize(mem, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) &&
        SUCCEEDED(fr->Initialize(nullptr)) &&
        SUCCEEDED(fr->SetSize(img.width, img.height))) {
        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
        if (SUCCEEDED(fr->SetPixelFormat(&pf)) && IsEqualGUID(pf, GUID_WICPixelFormat32bppBGRA) &&
            SUCCEEDED(fr->WritePixels(img.height, img.strideBytes, static_cast<UINT>(img.buffer.Size()),
                                      const_cast<BYTE*>(img.Pixels()))) &&
            SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit())) {
            STATSTG st{};
            LARGE_INTEGER zero{};
            if (SUCCEEDED(mem->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart > 0 &&
                SUCCEEDED(mem->Seek(zero, STREAM_SEEK_SET, nullptr))) {
                out.resize(static_cast<size_t>(st.cbSize.QuadPart));
                ULONG got = 0;
                ok = SUCCEEDED(mem->Read(out.data(), static_cast<ULONG>(out.size()), &got)) && got == out.size();
            }
        }
    }
    SafeRelease(fr); SafeRelease(enc); SafeRelease(mem); SafeRelease(fac);
    if (!ok) out.clear();
    return ok;
}

bool TryReadFormat(UINT fmt, ImageBuffer& outImg) {
    if (!fmt || !IsClipboardFormatAvailable(fmt)) return false;
    HANDLE hData = GetClipboardData(fmt);
    if (!hData) return false;
    SIZE_T sz = GlobalSize(hData);
    const void* ptr = GlobalLock(hData);
    if (!ptr) return false;
    bool ok = (fmt == PngClipboardFormat())
                  ? DecodePngToImageBuffer(static_cast<const uint8_t*>(ptr), sz, outImg)
                  : DecodeDibToImageBuffer(static_cast<const uint8_t*>(ptr), sz, outImg);
    GlobalUnlock(hData);
    return ok;
}

HGLOBAL MakeGlobal(const void* a, size_t aBytes, const void* b, size_t bBytes) {
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, aBytes + bBytes);
    if (!h) return nullptr;
    auto* p = static_cast<uint8_t*>(GlobalLock(h));
    if (!p) { GlobalFree(h); return nullptr; }
    if (aBytes) std::memcpy(p, a, aBytes);
    if (bBytes) std::memcpy(p + aBytes, b, bBytes);
    GlobalUnlock(h);
    return h;
}

} // namespace

void SelectionPasteController::ClearAll() noexcept {
    mode_ = OverlayMode::None;
    selRect_ = {};
    paste_.clipNative.Reset();
    paste_.imageX = 0;
    paste_.imageY = 0;
    paste_.commitW = 0;
    paste_.commitH = 0;
    paste_.isNative1to1 = true;
}

void SelectionPasteController::SetSelection(const PixelRect& rect, uint32_t imgW, uint32_t imgH) noexcept {
    paste_.clipNative.Reset();
    PixelRect clamped = rect.ClampedTo(static_cast<int32_t>(imgW), static_cast<int32_t>(imgH));
    if (clamped.IsEmpty()) {
        selRect_ = {};
        mode_ = OverlayMode::None;
        return;
    }
    selRect_ = clamped;
    mode_ = OverlayMode::Selection;
}

void SelectionPasteController::MoveSelectionBy(int32_t dx, int32_t dy, uint32_t imgW, uint32_t imgH) noexcept {
    if (mode_ != OverlayMode::Selection || selRect_.IsEmpty()) return;
    int32_t maxX = static_cast<int32_t>(imgW) - selRect_.w;
    int32_t maxY = static_cast<int32_t>(imgH) - selRect_.h;
    selRect_.x = ClampRange(selRect_.x + dx, 0, std::max(0, maxX));
    selRect_.y = ClampRange(selRect_.y + dy, 0, std::max(0, maxY));
}

void SelectionPasteController::ResizeSelectionBy(int32_t dw, int32_t dh, uint32_t imgW, uint32_t imgH) noexcept {
    if (mode_ != OverlayMode::Selection || selRect_.IsEmpty()) return;
    selRect_.w = ClampRange(selRect_.w + dw, 1, static_cast<int32_t>(imgW) - selRect_.x);
    selRect_.h = ClampRange(selRect_.h + dh, 1, static_cast<int32_t>(imgH) - selRect_.y);
}

bool SelectionPasteController::ClipboardHasImage() {
    return IsClipboardFormatAvailable(PngClipboardFormat()) != FALSE ||
           IsClipboardFormatAvailable(CF_DIB) != FALSE ||
           IsClipboardFormatAvailable(CF_DIBV5) != FALSE;
}

bool SelectionPasteController::ReadClipboardImage(HWND owner, ImageBuffer& outImg) {
    outImg.Reset();
    if (!OpenClipboard(owner)) return false;
    bool ok = TryReadFormat(PngClipboardFormat(), outImg) ||
              TryReadFormat(CF_DIB, outImg) ||
              TryReadFormat(CF_DIBV5, outImg);
    CloseClipboard();
    return ok;
}

bool SelectionPasteController::WriteClipboardImage(HWND owner, const ImageBuffer& img) {
    if (!img.IsValid()) return false;

    // CF_DIB: classic 40-byte header, bottom-up BI_RGB 32bpp (what every app reads correctly)
    const size_t rowBytes = static_cast<size_t>(img.width) * 4;
    std::vector<uint8_t> dibPixels(rowBytes * img.height);
    for (uint32_t y = 0; y < img.height; ++y) {
        uint8_t* d = dibPixels.data() + static_cast<size_t>(img.height - 1 - y) * rowBytes;
        std::memcpy(d, img.Row(y), rowBytes);
        if (!img.hasAlpha) for (uint32_t x = 0; x < img.width; ++x) d[x * 4 + 3] = 255;
    }
    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(bih);
    bih.biWidth = static_cast<LONG>(img.width);
    bih.biHeight = static_cast<LONG>(img.height);
    bih.biPlanes = 1;
    bih.biBitCount = 32;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = static_cast<DWORD>(dibPixels.size());

    std::vector<uint8_t> png;
    EncodePng(img, png); // alpha-preserving format for browsers / editors

    if (!OpenClipboard(owner)) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL hDib = MakeGlobal(&bih, sizeof(bih), dibPixels.data(), dibPixels.size())) {
        if (SetClipboardData(CF_DIB, hDib)) ok = true;
        else GlobalFree(hDib);
    }
    if (!png.empty()) {
        if (HGLOBAL hPng = MakeGlobal(png.data(), png.size(), nullptr, 0)) {
            if (SetClipboardData(PngClipboardFormat(), hPng)) ok = true;
            else GlobalFree(hPng);
        }
    }
    CloseClipboard();
    return ok;
}

bool SelectionPasteController::BeginPasteFromBuffer(ImageBuffer&& clip, bool forceNative1to1,
                                                    uint32_t imgW, uint32_t imgH,
                                                    int32_t centerImgX, int32_t centerImgY) {
    if (!clip.IsValid() || imgW == 0 || imgH == 0) return false;

    paste_.clipNative = std::move(clip);
    if (!forceNative1to1 && mode_ == OverlayMode::Selection && !selRect_.IsEmpty()) {
        // R2.1: Paste into active selection box (initially at selection rect, movable before commit)
        paste_.imageX = selRect_.x;
        paste_.imageY = selRect_.y;
        paste_.commitW = static_cast<uint32_t>(selRect_.w);
        paste_.commitH = static_cast<uint32_t>(selRect_.h);
        paste_.isNative1to1 = (paste_.commitW == paste_.clipNative.width &&
                               paste_.commitH == paste_.clipNative.height);
    } else {
        // R2.2 (and Ctrl+V without selection): exact 1:1 native clipboard dimensions!
        paste_.commitW = paste_.clipNative.width;
        paste_.commitH = paste_.clipNative.height;
        paste_.isNative1to1 = true;

        int32_t cx = centerImgX - static_cast<int32_t>(paste_.commitW) / 2;
        int32_t cy = centerImgY - static_cast<int32_t>(paste_.commitH) / 2;
        int32_t maxX = std::max<int32_t>(0, static_cast<int32_t>(imgW) - static_cast<int32_t>(paste_.commitW));
        int32_t maxY = std::max<int32_t>(0, static_cast<int32_t>(imgH) - static_cast<int32_t>(paste_.commitH));
        paste_.imageX = ClampRange(cx, 0, maxX);
        paste_.imageY = ClampRange(cy, 0, maxY);
    }

    selRect_ = {};
    mode_ = OverlayMode::FloatingPaste;
    return true;
}

bool SelectionPasteController::BeginPasteFromClipboard(HWND owner, uint32_t imgW, uint32_t imgH,
                                                       int32_t centerImgX, int32_t centerImgY) {
    ImageBuffer clip;
    if (!ReadClipboardImage(owner, clip)) return false;
    return BeginPasteFromBuffer(std::move(clip), false, imgW, imgH, centerImgX, centerImgY);
}

bool SelectionPasteController::BeginNative1to1PasteFromClipboard(HWND owner, uint32_t imgW, uint32_t imgH,
                                                                 int32_t centerImgX, int32_t centerImgY) {
    ImageBuffer clip;
    if (!ReadClipboardImage(owner, clip)) return false;
    return BeginPasteFromBuffer(std::move(clip), true, imgW, imgH, centerImgX, centerImgY);
}

bool SelectionPasteController::BeginFloatingAt(ImageBuffer&& content, int32_t imgX, int32_t imgY,
                                               int32_t imgW, int32_t imgH) {
    if (!content.IsValid() || imgW <= 0 || imgH <= 0) return false;
    paste_.clipNative = std::move(content);
    paste_.commitW = paste_.clipNative.width;
    paste_.commitH = paste_.clipNative.height;
    paste_.isNative1to1 = true;
    selRect_ = {};
    mode_ = OverlayMode::FloatingPaste;
    SetFloatingPastePos(imgX, imgY, imgW, imgH);
    return true;
}

bool SelectionPasteController::ReplaceFloatingContent(ImageBuffer&& content, int32_t imgX, int32_t imgY,
                                                      int32_t imgW, int32_t imgH) {
    if (mode_ != OverlayMode::FloatingPaste) return false;
    return BeginFloatingAt(std::move(content), imgX, imgY, imgW, imgH);
}

void SelectionPasteController::MoveFloatingPasteBy(int32_t dx, int32_t dy, int32_t imgW, int32_t imgH) noexcept {
    if (mode_ != OverlayMode::FloatingPaste) return;
    SetFloatingPastePos(paste_.imageX + dx, paste_.imageY + dy, imgW, imgH);
}

void SelectionPasteController::SetFloatingPastePos(int32_t imgX, int32_t imgY, int32_t imgW, int32_t imgH) noexcept {
    if (mode_ != OverlayMode::FloatingPaste) return;
    int32_t minX = -static_cast<int32_t>(paste_.commitW) + 1;
    int32_t minY = -static_cast<int32_t>(paste_.commitH) + 1;
    int32_t maxX = imgW - 1;
    int32_t maxY = imgH - 1;
    paste_.imageX = ClampRange(imgX, minX, maxX);
    paste_.imageY = ClampRange(imgY, minY, maxY);
}

void SelectionPasteController::SetFloatingPasteRect(const PixelRect& rect, int32_t imgW, int32_t imgH) noexcept {
    if (mode_ != OverlayMode::FloatingPaste || imgW <= 0 || imgH <= 0) return;
    int32_t nw = std::max<int32_t>(1, rect.w);
    int32_t nh = std::max<int32_t>(1, rect.h);
    paste_.commitW = static_cast<uint32_t>(nw);
    paste_.commitH = static_cast<uint32_t>(nh);
    paste_.isNative1to1 = (paste_.commitW == paste_.clipNative.width &&
                           paste_.commitH == paste_.clipNative.height);
    SetFloatingPastePos(rect.x, rect.y, imgW, imgH);
}

bool SelectionPasteController::CommitFloatingPaste(ImageBuffer& targetImg, UndoStack& undoStack) {
    if (mode_ != OverlayMode::FloatingPaste || !paste_.clipNative.IsValid() || !targetImg.IsValid()) {
        return false;
    }

    PixelRect dirty = paste_.Rect().ClampedTo(
        static_cast<int32_t>(targetImg.width),
        static_cast<int32_t>(targetImg.height));
    if (!dirty.IsEmpty()) {
        undoStack.PushRegion(targetImg, dirty);
        ImageOps::CompositeBgra(targetImg, paste_.clipNative,
                                paste_.imageX, paste_.imageY,
                                paste_.commitW, paste_.commitH,
                                paste_.clipNative.hasAlpha);
    }

    ClearAll();
    return true;
}

bool SelectionPasteController::HandleEscape() noexcept {
    if (mode_ == OverlayMode::FloatingPaste || mode_ == OverlayMode::Selection) {
        ClearAll();
        return true;
    }
    return false;
}

bool SelectionPasteController::HandleNavigationKey(UINT vk, bool shiftDown, bool ctrlDown, bool altDown,
                                                     uint32_t imgW, uint32_t imgH) {
    if (mode_ == OverlayMode::None) return false;
    if (vk != VK_LEFT && vk != VK_RIGHT && vk != VK_UP && vk != VK_DOWN) return false;

    int32_t step = shiftDown ? 10 : 1;
    int32_t dx = 0, dy = 0;
    if (vk == VK_LEFT) dx = -step;
    else if (vk == VK_RIGHT) dx = step;
    else if (vk == VK_UP) dy = -step;
    else if (vk == VK_DOWN) dy = step;

    if (mode_ == OverlayMode::FloatingPaste) {
        // R2.1: Arrow moves floating paste 1px (Shift+Arrow 10px), NEVER scrolls viewport!
        MoveFloatingPasteBy(dx, dy, static_cast<int32_t>(imgW), static_cast<int32_t>(imgH));
        return true;
    }

    if (mode_ == OverlayMode::Selection) {
        if (ctrlDown || altDown) {
            ResizeSelectionBy(dx, dy, imgW, imgH);
        } else {
            MoveSelectionBy(dx, dy, imgW, imgH);
        }
        return true;
    }

    return false;
}

} // namespace pixpeek
