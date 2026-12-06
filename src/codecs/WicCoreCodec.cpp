#include "WicCoreCodec.h"
#include "../core/UtfUtils.h"
#include <algorithm>
#include <cstring>
#include <objbase.h>
#include <propidl.h>
#include <shlwapi.h>
#include <windows.h>
#include <wincodec.h>

namespace pixpeek {

namespace {

template <typename T>
struct ComPtr {
    T* ptr = nullptr;
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& o) noexcept : ptr(o.ptr) { o.ptr = nullptr; }
    ComPtr& operator=(ComPtr&& o) noexcept {
        if (this != &o) { Reset(); ptr = o.ptr; o.ptr = nullptr; }
        return *this;
    }
    void Reset() noexcept { if (ptr) { ptr->Release(); ptr = nullptr; } }
    T** Put() noexcept { Reset(); return &ptr; }
    T* operator->() const noexcept { return ptr; }
    explicit operator bool() const noexcept { return ptr != nullptr; }
};

HRESULT CreateWicFactory(ComPtr<IWICImagingFactory>& outFactory) {
    return CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                            IID_PPV_ARGS(outFactory.Put()));
}

bool CreateDecoderFromUnicodePath(IWICImagingFactory* factory, const std::wstring& path,
                                  ComPtr<IWICBitmapDecoder>& outDecoder) {
    HRESULT hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                    WICDecodeMetadataCacheOnDemand, outDecoder.Put());
    return SUCCEEDED(hr);
}

bool QueryMetaU16(IWICMetadataQueryReader* reader, const wchar_t* query, uint16_t& outVal) {
    if (!reader) return false;
    PROPVARIANT v;
    PropVariantInit(&v);
    bool ok = false;
    if (SUCCEEDED(reader->GetMetadataByName(query, &v))) {
        if (v.vt == VT_UI2) { outVal = v.uiVal; ok = true; }
        else if (v.vt == VT_UI1) { outVal = v.bVal; ok = true; }
        else if (v.vt == VT_UI4) { outVal = static_cast<uint16_t>(v.ulVal); ok = true; }
        else if (v.vt == VT_I2) { outVal = static_cast<uint16_t>(v.iVal); ok = true; }
        else if (v.vt == VT_I4) { outVal = static_cast<uint16_t>(v.lVal); ok = true; }
    }
    PropVariantClear(&v);
    return ok;
}

bool QueryMetaWStr(IWICMetadataQueryReader* reader, const wchar_t* query, std::wstring& outVal) {
    if (!reader) return false;
    PROPVARIANT v;
    PropVariantInit(&v);
    bool ok = false;
    if (SUCCEEDED(reader->GetMetadataByName(query, &v))) {
        if (v.vt == VT_LPWSTR && v.pwszVal) {
            outVal = v.pwszVal;
            ok = true;
        } else if (v.vt == VT_LPSTR && v.pszVal) {
            outVal = Utf8ToWide(v.pszVal);
            ok = true;
        }
    }
    PropVariantClear(&v);
    return ok;
}

void ExtractWicMetadata(IWICBitmapFrameDecode* frame, const std::wstring& path,
                        ImageFormat fmt, ImageMetadata& meta) {
    UINT w = 0, h = 0;
    frame->GetSize(&w, &h);
    meta.width = w;
    meta.height = h;
    double dx = 96.0, dy = 96.0;
    if (SUCCEEDED(frame->GetResolution(&dx, &dy))) {
        meta.dpiX = dx > 0.0 ? dx : 96.0;
        meta.dpiY = dy > 0.0 ? dy : 96.0;
    }

    WICPixelFormatGUID pf{};
    if (SUCCEEDED(frame->GetPixelFormat(&pf))) {
        if (pf == GUID_WICPixelFormat32bppBGRA || pf == GUID_WICPixelFormat32bppBGR ||
            pf == GUID_WICPixelFormat32bppPBGRA || pf == GUID_WICPixelFormat32bppRGBA) {
            meta.bpp = 32;
        } else if (pf == GUID_WICPixelFormat24bppBGR || pf == GUID_WICPixelFormat24bppRGB) {
            meta.bpp = 24;
        } else if (pf == GUID_WICPixelFormat8bppIndexed || pf == GUID_WICPixelFormat8bppGray) {
            meta.bpp = 8;
        } else if (pf == GUID_WICPixelFormat4bppIndexed) {
            meta.bpp = 4;
        } else if (pf == GUID_WICPixelFormat1bppIndexed || pf == GUID_WICPixelFormatBlackWhite) {
            meta.bpp = 1;
        } else {
            meta.bpp = 24;
        }
    }

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        meta.fileSize = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    }
    meta.formatDesc = CodecService::FormatDisplayName(fmt);

    ComPtr<IWICMetadataQueryReader> qr;
    if (SUCCEEDED(frame->GetMetadataQueryReader(qr.Put())) && qr) {
        uint16_t orient = 1;
        if (QueryMetaU16(qr.ptr, L"System.Photo.Orientation", orient) ||
            QueryMetaU16(qr.ptr, L"/app1/ifd/{ushort=274}", orient) ||
            QueryMetaU16(qr.ptr, L"/ifd/{ushort=274}", orient)) {
            if (orient >= 1 && orient <= 8) meta.orientation = orient;
            meta.hasExif = true;
        }
        if (QueryMetaWStr(qr.ptr, L"System.Photo.CameraManufacturer", meta.cameraMake) ||
            QueryMetaWStr(qr.ptr, L"/app1/ifd/{ushort=271}", meta.cameraMake)) {
            meta.hasExif = true;
        }
        if (QueryMetaWStr(qr.ptr, L"System.Photo.CameraModel", meta.cameraModel) ||
            QueryMetaWStr(qr.ptr, L"/app1/ifd/{ushort=272}", meta.cameraModel)) {
            meta.hasExif = true;
        }
        if (QueryMetaWStr(qr.ptr, L"System.Photo.DateTaken", meta.dateTaken) ||
            QueryMetaWStr(qr.ptr, L"/app1/ifd/exif/{ushort=36867}", meta.dateTaken)) {
            meta.hasExif = true;
        }
        QueryMetaWStr(qr.ptr, L"/app1/ifd/exif/{ushort=37510}", meta.comment);

        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(qr->GetMetadataByName(L"/app1/ifd/exif/{ushort=34855}", &pv))) {
            if (pv.vt == VT_UI2) meta.isoSpeed = std::to_wstring(pv.uiVal);
            else if (pv.vt == VT_UI4) meta.isoSpeed = std::to_wstring(pv.ulVal);
            meta.hasExif = true;
        }
        PropVariantClear(&pv);
    }
}

bool FrameToImageBuffer(IWICImagingFactory* factory, IWICBitmapSource* source,
                        uint16_t origBpp, const std::wstring& fmtName, ImageBuffer& outBuf) {
    UINT w = 0, h = 0;
    if (FAILED(source->GetSize(&w, &h)) || w == 0 || h == 0) return false;

    WICPixelFormatGUID pf{};
    bool hasAlpha = true;
    if (SUCCEEDED(source->GetPixelFormat(&pf))) {
        if (pf == GUID_WICPixelFormat24bppBGR || pf == GUID_WICPixelFormat24bppRGB ||
            pf == GUID_WICPixelFormat32bppBGR || pf == GUID_WICPixelFormat8bppGray ||
            pf == GUID_WICPixelFormatBlackWhite || pf == GUID_WICPixelFormat16bppBGR555 ||
            pf == GUID_WICPixelFormat16bppBGR565) {
            hasAlpha = false;
        }
    }

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(factory->CreateFormatConverter(conv.Put()))) return false;
    if (FAILED(conv->Initialize(source, GUID_WICPixelFormat32bppBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return false;
    }

    if (!outBuf.Allocate(w, h, origBpp, hasAlpha, fmtName)) return false;
    if (FAILED(conv->CopyPixels(nullptr, outBuf.strideBytes,
                                static_cast<UINT>(outBuf.buffer.Size()), outBuf.Pixels()))) {
        outBuf.Reset();
        return false;
    }
    return true;
}

bool DecodeGifAnimation(IWICImagingFactory* factory, IWICBitmapDecoder* decoder,
                        uint32_t frameCount, AnimatedSequence& outSeq, std::wstring& outError) {
    uint16_t screenW = 0, screenH = 0;
    uint32_t loopCount = 0;

    ComPtr<IWICMetadataQueryReader> globalMeta;
    if (SUCCEEDED(decoder->GetMetadataQueryReader(globalMeta.Put())) && globalMeta) {
        QueryMetaU16(globalMeta.ptr, L"/logscrdesc/Width", screenW);
        QueryMetaU16(globalMeta.ptr, L"/logscrdesc/Height", screenH);

        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(globalMeta->GetMetadataByName(L"/appext/data", &pv)) &&
            pv.vt == (VT_UI1 | VT_VECTOR) && pv.caub.cElems >= 4) {
            // Netscape loop block payload: [len=3, 1, lo, hi]
            if (pv.caub.pElems[0] >= 3 && pv.caub.pElems[1] == 1) {
                loopCount = pv.caub.pElems[2] | (static_cast<uint32_t>(pv.caub.pElems[3]) << 8);
            }
        }
        PropVariantClear(&pv);
    }

    ComPtr<IWICBitmapFrameDecode> firstFrame;
    if (FAILED(decoder->GetFrame(0, firstFrame.Put()))) {
        outError = L"Не удалось прочитать первый кадр GIF.";
        return false;
    }
    UINT fw0 = 0, fh0 = 0;
    firstFrame->GetSize(&fw0, &fh0);
    if (screenW == 0) screenW = static_cast<uint16_t>(fw0);
    if (screenH == 0) screenH = static_cast<uint16_t>(fh0);
    if (screenW == 0 || screenH == 0) {
        outError = L"Некорректный размер GIF.";
        return false;
    }

    ImageBuffer canvas;
    if (!canvas.Allocate(screenW, screenH, 8, true, L"GIF")) {
        outError = L"Недостаточно памяти для кадра GIF.";
        return false;
    }
    std::memset(canvas.Pixels(), 0, canvas.buffer.Size());

    ImageBuffer prevCanvas;
    outSeq.isAnimated = (frameCount > 1);
    outSeq.loopCount = loopCount;
    outSeq.totalPages = frameCount;

    for (uint32_t i = 0; i < frameCount; ++i) {
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(i, frame.Put()))) break;

        uint16_t left = 0, top = 0, fw = 0, fh = 0;
        uint16_t delayCs = 10; // 100ms default
        uint16_t disposal = 0;

        UINT rawW = 0, rawH = 0;
        frame->GetSize(&rawW, &rawH);
        fw = static_cast<uint16_t>(rawW);
        fh = static_cast<uint16_t>(rawH);

        ComPtr<IWICMetadataQueryReader> fqr;
        if (SUCCEEDED(frame->GetMetadataQueryReader(fqr.Put())) && fqr) {
            QueryMetaU16(fqr.ptr, L"/imgdesc/Left", left);
            QueryMetaU16(fqr.ptr, L"/imgdesc/Top", top);
            QueryMetaU16(fqr.ptr, L"/imgdesc/Width", fw);
            QueryMetaU16(fqr.ptr, L"/imgdesc/Height", fh);
            uint16_t d = 0;
            if (QueryMetaU16(fqr.ptr, L"/grctlext/Delay", d)) {
                delayCs = (d == 0) ? 10 : d; // 0 delay -> 100ms standard GIF behavior
            }
            QueryMetaU16(fqr.ptr, L"/grctlext/Disposal", disposal);
        }

        if (disposal == 3) {
            prevCanvas = canvas.Clone();
        }

        ImageBuffer patch;
        if (!FrameToImageBuffer(factory, frame.ptr, 8, L"GIF", patch)) break;

        // Composite patch onto canvas at (left, top)
        for (uint32_t py = 0; py < patch.height; ++py) {
            uint32_t cy = static_cast<uint32_t>(top) + py;
            if (cy >= canvas.height) break;
            const uint8_t* srcRow = patch.Row(py);
            uint8_t* dstRow = canvas.Row(cy);
            for (uint32_t px = 0; px < patch.width; ++px) {
                uint32_t cx = static_cast<uint32_t>(left) + px;
                if (cx >= canvas.width) break;
                const uint8_t* sp = srcRow + px * 4;
                uint8_t* dp = dstRow + cx * 4;
                uint8_t a = sp[3];
                if (a == 255) {
                    dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
                } else if (a > 0) {
                    uint32_t inv = 255 - a;
                    dp[0] = static_cast<uint8_t>((sp[0] * a + dp[0] * inv) / 255);
                    dp[1] = static_cast<uint8_t>((sp[1] * a + dp[1] * inv) / 255);
                    dp[2] = static_cast<uint8_t>((sp[2] * a + dp[2] * inv) / 255);
                    dp[3] = static_cast<uint8_t>(std::min<uint32_t>(255, a + (dp[3] * inv) / 255));
                }
            }
        }

        outSeq.frames.push_back(canvas.Clone());
        outSeq.delaysMs.push_back(static_cast<uint32_t>(delayCs) * 10u);

        // Apply disposal for next frame
        if (disposal == 2) {
            // Restore frame rect to transparent background
            for (uint32_t py = 0; py < patch.height; ++py) {
                uint32_t cy = static_cast<uint32_t>(top) + py;
                if (cy >= canvas.height) break;
                uint8_t* dstRow = canvas.Row(cy);
                for (uint32_t px = 0; px < patch.width; ++px) {
                    uint32_t cx = static_cast<uint32_t>(left) + px;
                    if (cx >= canvas.width) break;
                    std::memset(dstRow + cx * 4, 0, 4);
                }
            }
        } else if (disposal == 3 && prevCanvas.IsValid()) {
            canvas = std::move(prevCanvas);
        }
    }

    return !outSeq.frames.empty();
}

} // namespace

bool WicCoreCodec::Decode(const std::wstring& path,
                          ImageFormat fmt,
                          uint32_t pageIndex,
                          AnimatedSequence& outSeq,
                          std::wstring& outError) {
    // Hard guard: WIC must NEVER decode HEIC, AVIF, WebP, APNG, SVG, or RAW!
    switch (fmt) {
    case ImageFormat::Jpeg:
    case ImageFormat::Png:
    case ImageFormat::Bmp:
    case ImageFormat::Gif:
    case ImageFormat::Ico:
    case ImageFormat::Tiff:
        break;
    default:
        outError = L"Формат запрещён для декодера WIC.";
        return false;
    }

    outSeq.Clear();
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CreateWicFactory(factory))) {
        outError = L"Не удалось инициализировать WIC.";
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    if (!CreateDecoderFromUnicodePath(factory.ptr, path, decoder)) {
        outError = L"Не удалось открыть файл изображения.";
        return false;
    }

    UINT frameCount = 0;
    if (FAILED(decoder->GetFrameCount(&frameCount)) || frameCount == 0) {
        outError = L"Файл не содержит кадров изображения.";
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> firstFrame;
    if (SUCCEEDED(decoder->GetFrame(0, firstFrame.Put()))) {
        ExtractWicMetadata(firstFrame.ptr, path, fmt, outSeq.metadata);
    }

    if (fmt == ImageFormat::Gif) {
        return DecodeGifAnimation(factory.ptr, decoder.ptr, frameCount, outSeq, outError);
    }

    uint32_t targetPage = pageIndex;
    if (targetPage >= frameCount) targetPage = 0;

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(targetPage, frame.Put()))) {
        outError = L"Не удалось декодировать страницу изображения.";
        return false;
    }

    ImageMetadata pageMeta = outSeq.metadata;
    ExtractWicMetadata(frame.ptr, path, fmt, pageMeta);
    outSeq.metadata = pageMeta;
    outSeq.isMultipage = (frameCount > 1);
    outSeq.totalPages = frameCount;
    outSeq.activePage = targetPage;

    ImageBuffer buf;
    if (!FrameToImageBuffer(factory.ptr, frame.ptr, pageMeta.bpp,
                            CodecService::FormatDisplayName(fmt), buf)) {
        outError = L"Ошибка преобразования пикселей WIC.";
        return false;
    }
    outSeq.frames.push_back(std::move(buf));
    outSeq.delaysMs.push_back(0);
    return true;
}

bool WicCoreCodec::ReadMetadata(const std::wstring& path, ImageFormat fmt, ImageMetadata& outMeta) {
    switch (fmt) {
    case ImageFormat::Jpeg:
    case ImageFormat::Png:
    case ImageFormat::Bmp:
    case ImageFormat::Gif:
    case ImageFormat::Ico:
    case ImageFormat::Tiff:
        break;
    default:
        return false;
    }

    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CreateWicFactory(factory))) return false;
    ComPtr<IWICBitmapDecoder> decoder;
    if (!CreateDecoderFromUnicodePath(factory.ptr, path, decoder)) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.Put()))) return false;
    ExtractWicMetadata(frame.ptr, path, fmt, outMeta);
    return true;
}

namespace {

bool WriteSingleWicFrame(IWICImagingFactory* factory, IWICBitmapFrameEncode* frameEnc,
                         const ImageBuffer& img, ImageFormat fmt, const EncodeOptions& opts) {
    ComPtr<IPropertyBag2> props;
    if (fmt == ImageFormat::Jpeg) {
        // Property bag created by CreateNewFrame usually; handled by caller
    }
    if (FAILED(frameEnc->SetSize(img.width, img.height))) return false;

    WICPixelFormatGUID pf = (fmt == ImageFormat::Jpeg || !img.hasAlpha)
        ? GUID_WICPixelFormat24bppBGR
        : GUID_WICPixelFormat32bppBGRA;
    WICPixelFormatGUID chosen = pf;
    frameEnc->SetPixelFormat(&chosen);

    if (chosen == GUID_WICPixelFormat32bppBGRA) {
        if (FAILED(frameEnc->WritePixels(img.height, img.strideBytes,
                                         static_cast<UINT>(img.buffer.Size()),
                                         const_cast<BYTE*>(img.Pixels())))) {
            return false;
        }
    } else if (chosen == GUID_WICPixelFormat24bppBGR) {
        std::vector<uint8_t> bgr(static_cast<size_t>(img.width) * 3 * img.height);
        for (uint32_t y = 0; y < img.height; ++y) {
            const uint8_t* src = img.Row(y);
            uint8_t* dst = bgr.data() + static_cast<size_t>(y) * img.width * 3;
            for (uint32_t x = 0; x < img.width; ++x) {
                dst[x * 3 + 0] = src[x * 4 + 0];
                dst[x * 3 + 1] = src[x * 4 + 1];
                dst[x * 3 + 2] = src[x * 4 + 2];
            }
        }
        if (FAILED(frameEnc->WritePixels(img.height, img.width * 3,
                                         static_cast<UINT>(bgr.size()), bgr.data()))) {
            return false;
        }
    } else {
        // Fallback through IWICBitmap + IWICFormatConverter
        ComPtr<IWICBitmap> bmp;
        if (FAILED(factory->CreateBitmapFromMemory(img.width, img.height,
                                                   GUID_WICPixelFormat32bppBGRA,
                                                   img.strideBytes,
                                                   static_cast<UINT>(img.buffer.Size()),
                                                   const_cast<BYTE*>(img.Pixels()),
                                                   bmp.Put()))) {
            return false;
        }
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(factory->CreateFormatConverter(conv.Put()))) return false;
        if (FAILED(conv->Initialize(bmp.ptr, chosen, WICBitmapDitherTypeErrorDiffusion,
                                    nullptr, 0.0, WICBitmapPaletteTypeMedianCut))) {
            return false;
        }
        if (FAILED(frameEnc->WriteSource(conv.ptr, nullptr))) return false;
    }
    return SUCCEEDED(frameEnc->Commit());
}

} // namespace

bool WicCoreCodec::Encode(const std::wstring& path,
                          ImageFormat fmt,
                          const ImageBuffer& img,
                          const EncodeOptions& opts,
                          std::wstring& outError) {
    if (!img.IsValid()) {
        outError = L"Некорректный буфер изображения.";
        return false;
    }

    GUID container = GUID_ContainerFormatPng;
    if (fmt == ImageFormat::Jpeg) container = GUID_ContainerFormatJpeg;
    else if (fmt == ImageFormat::Png) container = GUID_ContainerFormatPng;
    else if (fmt == ImageFormat::Bmp) container = GUID_ContainerFormatBmp;
    else if (fmt == ImageFormat::Gif) container = GUID_ContainerFormatGif;
    else if (fmt == ImageFormat::Tiff) container = GUID_ContainerFormatTiff;
    else if (fmt == ImageFormat::Ico) container = GUID_ContainerFormatPng; // fallback if saved as ico via PNG/BMP
    else {
        outError = L"Неподдерживаемый формат для сохранения через WIC.";
        return false;
    }

    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CreateWicFactory(factory))) {
        outError = L"Не удалось создать WIC-фабрику.";
        return false;
    }

    EnsureDirectoryExists(GetDirectoryName(path));
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.Put())) ||
        FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
        outError = L"Не удалось открыть файл для записи.";
        return false;
    }

    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(container, nullptr, encoder.Put())) ||
        FAILED(encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache))) {
        outError = L"Не удалось инициализировать кодировщик.";
        return false;
    }

    ComPtr<IWICBitmapFrameEncode> frameEnc;
    ComPtr<IPropertyBag2> propBag;
    if (FAILED(encoder->CreateNewFrame(frameEnc.Put(), propBag.Put()))) {
        outError = L"Не удалось создать кадр сохранения.";
        return false;
    }

    if (fmt == ImageFormat::Jpeg && propBag) {
        PROPBAG2 opt{};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT var;
        VariantInit(&var);
        var.vt = VT_R4;
        var.fltVal = std::clamp(opts.jpegQuality, 1, 100) / 100.0f;
        propBag->Write(1, &opt, &var);
    } else if (fmt == ImageFormat::Tiff && opts.tiffLzw && propBag) {
        PROPBAG2 opt{};
        opt.pstrName = const_cast<LPOLESTR>(L"TiffCompressionMethod");
        VARIANT var;
        VariantInit(&var);
        var.vt = VT_UI1;
        var.bVal = WICTiffCompressionLZW;
        propBag->Write(1, &opt, &var);
    }

    if (FAILED(frameEnc->Initialize(propBag.ptr))) {
        outError = L"Ошибка параметров сохранения.";
        return false;
    }

    if (!WriteSingleWicFrame(factory.ptr, frameEnc.ptr, img, fmt, opts)) {
        outError = L"Ошибка записи пикселей изображения.";
        return false;
    }

    if (FAILED(encoder->Commit())) {
        outError = L"Ошибка финализации файла изображения.";
        return false;
    }
    return true;
}

bool WicCoreCodec::EncodeMultipageTiff(const std::wstring& path,
                                       const std::vector<const ImageBuffer*>& pages,
                                       std::wstring& outError) {
    if (pages.empty()) {
        outError = L"Нет страниц для сохранения.";
        return false;
    }
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CreateWicFactory(factory))) return false;
    ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.Put())) ||
        FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) {
        outError = L"Не удалось создать файл TIFF.";
        return false;
    }
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatTiff, nullptr, encoder.Put())) ||
        FAILED(encoder->Initialize(stream.ptr, WICBitmapEncoderNoCache))) {
        outError = L"Не удалось инициализировать кодировщик TIFF.";
        return false;
    }

    EncodeOptions opts;
    for (const ImageBuffer* p : pages) {
        if (!p || !p->IsValid()) continue;
        ComPtr<IWICBitmapFrameEncode> frameEnc;
        ComPtr<IPropertyBag2> propBag;
        if (FAILED(encoder->CreateNewFrame(frameEnc.Put(), propBag.Put())) ||
            FAILED(frameEnc->Initialize(propBag.ptr))) {
            outError = L"Ошибка добавления страницы TIFF.";
            return false;
        }
        if (!WriteSingleWicFrame(factory.ptr, frameEnc.ptr, *p, ImageFormat::Tiff, opts)) {
            outError = L"Ошибка записи страницы TIFF.";
            return false;
        }
    }

    if (FAILED(encoder->Commit())) {
        outError = L"Ошибка сохранения многостраничного TIFF.";
        return false;
    }
    return true;
}

} // namespace pixpeek
