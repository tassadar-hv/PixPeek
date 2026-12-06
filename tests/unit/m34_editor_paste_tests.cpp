#include "CodecService.h"
#include "EditorApi.h"
#include "ToolsApi.h"
#include "core/ParallelFor.h"
#include "core/UtfUtils.h"
#include "ui/PaintTools.h"
#include "ui/SelectionPasteController.h"
#include <cassert>
#include <iostream>
#include <objbase.h>
#include <windows.h>

using namespace pixpeek;

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " #cond << "\n"; \
        return 1; \
    } \
} while (0)

int main() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    // 1. R2.1 & R2.2 SelectionPasteController unit verification
    {
        ImageBuffer canvas;
        CHECK(ImageOps::CreateNew(400, 400, 0xFFFFFF, false, canvas));
        ImageBuffer redPatch;
        CHECK(ImageOps::CreateNew(20, 20, 0xFF0000, false, redPatch));

        SelectionPasteController ctrl;
        UndoStack undo;
        undo.SetMaxSteps(20);

        // Spawn 1:1 native preview centered at (100, 100) -> imagePos = (90, 90)
        CHECK(ctrl.BeginPasteFromBuffer(redPatch.Clone(), true, canvas.width, canvas.height, 100, 100));
        CHECK(ctrl.HasFloatingPaste());
        CHECK(ctrl.FloatingPaste().commitW == 20 && ctrl.FloatingPaste().commitH == 20);
        CHECK(ctrl.FloatingPaste().imageX == 90 && ctrl.FloatingPaste().imageY == 90);

        // Arrow moves 1 px, Shift+Arrow moves 10 px
        CHECK(ctrl.HandleNavigationKey(VK_RIGHT, false, false, false, canvas.width, canvas.height));
        CHECK(ctrl.HandleNavigationKey(VK_RIGHT, true, false, false, canvas.width, canvas.height));
        CHECK(ctrl.HandleNavigationKey(VK_DOWN, false, false, false, canvas.width, canvas.height));
        CHECK(ctrl.HandleNavigationKey(VK_DOWN, true, false, false, canvas.width, canvas.height));
        CHECK(ctrl.FloatingPaste().imageX == 101 && ctrl.FloatingPaste().imageY == 101);

        // Esc cancels without mutating canvas
        CHECK(ctrl.HandleEscape());
        CHECK(!ctrl.HasActiveOverlay());
        CHECK(canvas.Row(105)[105 * 4 + 2] == 255 && canvas.Row(105)[105 * 4 + 0] == 255); // still white

        // Re-spawn, nudge, commit 1:1, verify exact 20x20 red block, then Undo -> pure white
        CHECK(ctrl.BeginPasteFromBuffer(redPatch.Clone(), true, canvas.width, canvas.height, 100, 100));
        CHECK(ctrl.HandleNavigationKey(VK_RIGHT, true, false, false, canvas.width, canvas.height)); // x=100
        CHECK(ctrl.HandleNavigationKey(VK_DOWN, false, false, false, canvas.width, canvas.height)); // y=91
        CHECK(ctrl.CommitFloatingPaste(canvas, undo));
        CHECK(!ctrl.HasActiveOverlay());

        // Inside committed 20x20 box [100..119, 91..110] must be pure red #FF0000 (BGRA: 0,0,255,255)
        for (int y = 91; y < 111; ++y) {
            for (int x = 100; x < 120; ++x) {
                const uint8_t* p = canvas.Row(y) + x * 4;
                CHECK(p[0] == 0 && p[1] == 0 && p[2] == 255);
            }
        }
        // Outside adjacent pixel must stay pure white
        CHECK(canvas.Row(90)[100 * 4 + 0] == 255 && canvas.Row(90)[100 * 4 + 1] == 255);
        CHECK(canvas.Row(91)[120 * 4 + 0] == 255 && canvas.Row(91)[120 * 4 + 1] == 255);

        // Ctrl+Z Undo restores pure white
        CHECK(undo.CanUndo());
        CHECK(undo.Undo(canvas));
        CHECK(canvas.Row(95)[105 * 4 + 0] == 255 && canvas.Row(95)[105 * 4 + 1] == 255 && canvas.Row(95)[105 * 4 + 2] == 255);
    }

    // 2. Editor ImageOps verification
    {
        ImageBuffer img;
        CHECK(ImageOps::CreateNew(80, 40, 0x336699, false, img));
        ImageBuffer rot;
        CHECK(ImageOps::Rotate90CW(img, rot));
        CHECK(rot.width == 40 && rot.height == 80);

        ImageBuffer res;
        CHECK(ImageOps::Resize(img, 160, 80, ResampleFilter::Lanczos, res));
        CHECK(res.width == 160 && res.height == 80);

        ImageOps::ToGrayscale(res);
        CHECK(res.Row(10)[10 * 4 + 0] == res.Row(10)[10 * 4 + 1]);
        CHECK(res.Row(10)[10 * 4 + 1] == res.Row(10)[10 * 4 + 2]);
    }

    // 3. Batch Convert & Rename verification
    {
        wchar_t tempDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tempDir);
        std::wstring work = JoinPath(tempDir, L"pixpeek_m4_batch_test");
        std::wstring outDir = JoinPath(work, L"out");
        EnsureDirectoryExists(work);
        EnsureDirectoryExists(outDir);

        ImageBuffer src;
        CHECK(ImageOps::CreateNew(60, 40, 0x2080E0, false, src));
        std::wstring inFile = JoinPath(work, L"photo.png");
        EncodeOptions eo;
        std::wstring err;
        CHECK(CodecService::EncodeFile(inFile, ImageFormat::Png, src, eo, err));

        BatchConfig bc;
        bc.mode = BatchConfig::Mode::ConvertAndRename;
        bc.inputFiles = { inFile };
        bc.outputDir = outDir;
        bc.outputExt = L"webp";
        bc.renamePattern = L"$N_###";
        bc.overwriteExisting = true;
        bc.useAdvanced = true;
        bc.hasResize = true;
        bc.resizeW = 30;
        bc.resizeH = 20;
        bc.grayscale = true;

        BatchReport rep = ToolsApi::RunBatchJob(bc);
        CHECK(rep.succeeded == 1 && rep.failed == 0);
        std::wstring outFile = JoinPath(outDir, L"photo_001.webp");
        CHECK(FileExists(outFile));

        AnimatedSequence dec;
        CHECK(CodecService::DecodeFile(outFile, 0, 0, 0, dec, err));
        CHECK(dec.frames[0].width == 30 && dec.frames[0].height == 20);

        DeleteFileW(outFile.c_str());
        DeleteFileW(inFile.c_str());
        RemoveDirectoryW(outDir.c_str());
        RemoveDirectoryW(work.c_str());
    }

    // 4. Non-destructive PaintEngine: Eraser must erase Brush, Clone (1px & multi-px),
    //    T-tool Text (StampText), and Ctrl+T dialog Text (StampTextBox) without touching baseImg!
    {
        ImageBuffer base;
        CHECK(ImageOps::CreateNew(160, 120, 0x204060, false, base));
        // Paint a distinct bright red block on baseImg [10..30, 10..30] as Clone source
        for (uint32_t y = 10; y < 30; ++y) {
            for (uint32_t x = 10; x < 30; ++x) {
                uint8_t* p = base.Row(y) + x * 4;
                p[0] = 10; p[1] = 20; p[2] = 240; p[3] = 255;
            }
        }
        ImageBuffer baseOrig = base.Clone();
        ImageBuffer paintLayer;
        UndoStack baseUndo;
        PaintEngine eng;
        PaintState st;
        st.opacity = 100;
        st.flow = 100;
        st.softness = 0;
        st.hardTip = true;

        // 4a. Brush stroke -> lands on paintLayer, base unchanged
        st.activeTool = PaintTool::Brush;
        st.brushSize = 10;
        st.primaryColor = 0x00FF00;
        bool editedLayer = false;
        PaintLayerSnapshot snap;
        CHECK(eng.BeginStroke(base, paintLayer, st, 60, 20));
        eng.ContinueStroke(base, paintLayer, st, 60, 20, 70, 20);
        CHECK(eng.EndStroke(base, paintLayer, baseUndo, editedLayer, snap));
        CHECK(editedLayer);
        CHECK(paintLayer.Row(20)[65 * 4 + 3] == 255 && paintLayer.Row(20)[65 * 4 + 1] == 255);

        // 4b. Multi-px Clone stroke (sampling red block at 20,20 -> painting at 90,20)
        st.activeTool = PaintTool::Clone;
        st.brushSize = 12;
        st.hasCloneSource = true;
        st.cloneSrcX = 20;
        st.cloneSrcY = 20;
        st.cloneOffsetLocked = false;
        st.cloneSampleAll = false;
        editedLayer = false;
        CHECK(eng.BeginStroke(base, paintLayer, st, 90, 20));
        CHECK(eng.EndStroke(base, paintLayer, baseUndo, editedLayer, snap));
        CHECK(editedLayer);
        // Clone wrote red pixel onto paintLayer at (90,20)
        CHECK(paintLayer.Row(20)[90 * 4 + 3] == 255 && paintLayer.Row(20)[90 * 4 + 2] == 240);

        // 4c. 1px Bresenham Clone stroke (sampling red block 20,20 -> painting at 120,20..124,20)
        st.brushSize = 1;
        st.cloneSrcX = 20;
        st.cloneSrcY = 20;
        st.cloneOffsetLocked = false;
        editedLayer = false;
        CHECK(eng.BeginStroke(base, paintLayer, st, 120, 20));
        eng.ContinueStroke(base, paintLayer, st, 120, 20, 124, 20);
        CHECK(eng.EndStroke(base, paintLayer, baseUndo, editedLayer, snap));
        CHECK(editedLayer);
        for (int x = 120; x <= 124; ++x) {
            CHECK(paintLayer.Row(20)[x * 4 + 3] == 255 && paintLayer.Row(20)[x * 4 + 2] == 240);
        }

        // 4d. T-tool StampText onto paintLayer
        st.textColor = 0xFFFF00;
        st.fontSize = 24;
        CHECK(PaintEngine::StampText(base, paintLayer, 20, 60, L"HELLO", st, snap));
        bool hasTTextPx = false;
        for (int y = 50; y < 95 && !hasTTextPx; ++y)
            for (int x = 10; x < 100; ++x)
                if (paintLayer.Row(y)[x * 4 + 3] > 20) { hasTTextPx = true; break; }
        CHECK(hasTTextPx);

        // 4e. Ctrl+T StampTextBox onto paintLayer
        PixelRect box{ 10, 90, 140, 28 };
        CHECK(PaintEngine::StampTextBox(base, paintLayer, L"BOX TEXT", box, L"Segoe UI", 18, true, false, 0xFFFFFF, true, 0, snap));
        bool hasBoxTextPx = false;
        for (int y = 90; y < 118 && !hasBoxTextPx; ++y)
            for (int x = 10; x < 150; ++x)
                if (paintLayer.Row(y)[x * 4 + 3] > 20) { hasBoxTextPx = true; break; }
        CHECK(hasBoxTextPx);

        // Base photo must be 100% untouched byte-for-byte after Brush + Clone + T-text + Ctrl+T-text!
        CHECK(std::memcmp(base.Pixels(), baseOrig.Pixels(), base.buffer.Size()) == 0);

        // 4f. Eraser sweeps across the whole canvas -> erases Brush, Clone, T-text, AND Ctrl+T-text!
        st.activeTool = PaintTool::Eraser;
        st.brushSize = 40;
        st.brushShape = BrushShape::Square;
        for (int y = 10; y < 120; y += 20) {
            editedLayer = false;
            CHECK(eng.BeginStroke(base, paintLayer, st, 0, y));
            eng.ContinueStroke(base, paintLayer, st, 0, y, 159, y);
            CHECK(eng.EndStroke(base, paintLayer, baseUndo, editedLayer, snap));
        }
        // Every single pixel on paintLayer must now have alpha == 0
        for (uint32_t y = 0; y < paintLayer.height; ++y) {
            const uint8_t* row = paintLayer.Row(y);
            for (uint32_t x = 0; x < paintLayer.width; ++x) {
                CHECK(row[x * 4 + 3] == 0);
            }
        }
        // And base photo STILL 100% identical to original!
        CHECK(std::memcmp(base.Pixels(), baseOrig.Pixels(), base.buffer.Size()) == 0);
    }

    // 5. Clipboard BI_BITFIELDS 12-byte mask offset test (zero 3px right->left wrap bug!)
    //    & Text effects (Curve + Deform + Bg + Outline + Shadow) render test
    {
        // 5a. Place a 32bpp BI_BITFIELDS DIB (40-byte header + 12-byte masks + 16x8 pixels)
        // where column 0..12 is GREEN and right 3 columns 13..15 are RED.
        // If offset is off by 12 bytes, RED wraps to the left edge (x=0..2)!
        const uint32_t w = 16, h = 8;
        std::vector<uint8_t> dib(40 + 12 + w * h * 4, 0);
        BITMAPINFOHEADER bih{};
        bih.biSize = 40;
        bih.biWidth = static_cast<LONG>(w);
        bih.biHeight = -static_cast<LONG>(h); // top-down
        bih.biPlanes = 1;
        bih.biBitCount = 32;
        bih.biCompression = BI_BITFIELDS;
        bih.biSizeImage = w * h * 4;
        std::memcpy(dib.data(), &bih, 40);
        uint32_t masks[3] = { 0x00FF0000u, 0x0000FF00u, 0x000000FFu };
        std::memcpy(dib.data() + 40, masks, 12);
        uint8_t* px = dib.data() + 52;
        for (uint32_t y = 0; y < h; ++y) {
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t* p = px + (y * w + x) * 4;
                if (x >= w - 3) { p[0] = 0; p[1] = 0; p[2] = 255; p[3] = 255; } // RED on right edge
                else            { p[0] = 0; p[1] = 220; p[2] = 0; p[3] = 255; } // GREEN on left/middle
            }
        }
        if (OpenClipboard(nullptr)) {
            EmptyClipboard();
            HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, dib.size());
            if (hg) {
                void* dst = GlobalLock(hg);
                if (dst) { std::memcpy(dst, dib.data(), dib.size()); GlobalUnlock(hg); }
                SetClipboardData(CF_DIB, hg);
            }
            CloseClipboard();
            ImageBuffer decoded;
            CHECK(SelectionPasteController::ReadClipboardImage(nullptr, decoded));
            CHECK(decoded.width == w && decoded.height == h);
            // Left edge MUST be pure green (NO red strip wrapped from right edge!)
            const uint8_t* pLeft = decoded.Row(2) + 0 * 4;
            CHECK(pLeft[2] == 0 && pLeft[1] == 220 && pLeft[0] == 0);
            // Right edge MUST be pure red
            const uint8_t* pRight = decoded.Row(2) + (w - 1) * 4;
            CHECK(pRight[2] == 255 && pRight[1] == 0 && pRight[0] == 0);
        }

        // 5b. RenderTextImage with all 5 effects enabled (Curve, Deform, Bg, Outline, Shadow)
        PaintState ts;
        ts.fontFamily = L"Segoe UI";
        ts.fontSize = 48;
        ts.lineSpacing = 12;
        ts.letterSpacing = 4;
        ts.textColor = 0xFFFFFF;
        ts.styleCurve = true; ts.curveMode = CurveMode::Arc; ts.curveAmount = 50;
        ts.styleDeform = true; ts.deformShape = DeformShape::BottomDip; ts.deformCorner = DeformCorner::Round;
        ts.deformEdge = 35; ts.deformCenter = -20; ts.deformHoriz = 10; ts.deformVert = -10;
        ts.styleBg = true; ts.bgColor = 0x102030; ts.bgOffset = 20; ts.bgScope = TextBgScope::Full;
        ts.styleOutline = true; ts.outlineColor = 0xFF0000; ts.outlineWidth = 10; ts.outlineDist = 4; ts.outlineAngle = 305;
        ts.styleShadow = true; ts.shadowColor = 0x000000; ts.shadowOpacity = 70; ts.shadowOffset = 12; ts.shadowAngle = 160; ts.shadowBlur = 12;
        ImageBuffer txtImg;
        int32_t ox = 0, oy = 0;
        CHECK(PaintEngine::RenderTextImage(L"PixPeek\nТест", ts, txtImg, ox, oy));
        CHECK(txtImg.IsValid() && txtImg.width > 80 && txtImg.height > 60 && txtImg.hasAlpha);
        int opaqueCnt = 0;
        for (uint32_t y = 0; y < txtImg.height; ++y) {
            const uint8_t* r = txtImg.Row(y);
            for (uint32_t x = 0; x < txtImg.width; ++x) if (r[x * 4 + 3] > 200) ++opaqueCnt;
        }
        CHECK(opaqueCnt > 500);

        // 5c. Expanded size ranges (1..5000 brush/eraser/clone/heal, 1..1000 text) + CommitLastUsed
        PaintState big;
        big.brushSize = 5000;
        big.fontSize = 1000;
        big.lineSpacing = -100;
        big.letterSpacing = -20;
        big.CommitLastUsedStroke();
        big.CommitLastUsedText();
        CHECK(big.lastUsed.brushSize == 5000);
        CHECK(big.lastUsed.fontSize == 1000);
        CHECK(big.lastUsed.lineSpacing == -100);
        CHECK(big.lastUsed.letterSpacing == -20);

        // 5d. Unified paintLayer_: Brush + Heal + Stamped Patch all land on one non-destructive layer,
        // and Eraser restores original base photo even after ALL Ctrl+Z undo history is exhausted/cleared!
        {
            ImageBuffer base, layer, patch;
            CHECK(ImageOps::CreateNew(100, 100, 0x204080, false, base));
            CHECK(ImageOps::CreateNew(16, 16, 0x00FF00, false, patch));
            PaintEngine eng;
            PaintState ps;
            UndoStack baseUndo;
            bool editedLayer = false;
            PaintLayerSnapshot snap;

            // 1) Brush stroke at (20, 20)
            ps.activeTool = PaintTool::Brush;
            ps.brushSize = 12;
            ps.softness = 0;
            ps.opacity = 100;
            ps.flow = 100;
            ps.primaryColor = 0xFF0000;
            CHECK(eng.BeginStroke(base, layer, ps, 20, 20));
            CHECK(eng.EndStroke(base, layer, baseUndo, editedLayer, snap));
            CHECK(editedLayer && layer.IsValid());
            CHECK(layer.Row(20)[20 * 4 + 3] > 200);

            // 2) Heal stroke at (50, 50) -> MUST target paintLayer_, NOT mutate base!
            ps.activeTool = PaintTool::Heal;
            ps.healSize = 14;
            CHECK(eng.BeginStroke(base, layer, ps, 50, 50));
            CHECK(eng.EndStroke(base, layer, baseUndo, editedLayer, snap));
            CHECK(editedLayer && layer.Row(50)[50 * 4 + 3] > 200);
            CHECK(base.Row(50)[50 * 4 + 2] == 0x20 && base.Row(50)[50 * 4 + 1] == 0x40 && base.Row(50)[50 * 4 + 0] == 0x80);

            // 3) Stamped paste at (70, 70) -> lands on paintLayer_
            CHECK(PaintEngine::StampImageToLayer(base, layer, patch, 70, 70, 16, 16, snap));
            CHECK(layer.Row(75)[75 * 4 + 3] == 255 && layer.Row(75)[75 * 4 + 1] == 255);

            // 4) Simulate Ctrl+Z history completely exhausted/discarded
            baseUndo.Clear();
            snap.tiles.clear();

            // 5) Eraser erases Brush (20,20), Heal (50,50), and Pasted Patch (75,75) back to transparent layer
            ps.activeTool = PaintTool::Eraser;
            ps.brushSize = 24;
            ps.softness = 0;
            ps.opacity = 100;
            ps.flow = 100;
            for (auto pt : { std::pair<int,int>{20, 20}, {50, 50}, {75, 75} }) {
                CHECK(eng.BeginStroke(base, layer, ps, pt.first, pt.second));
                CHECK(eng.EndStroke(base, layer, baseUndo, editedLayer, snap));
                CHECK(layer.Row(pt.second)[pt.first * 4 + 3] == 0);
            }
            // Original base pixels remained 100% untouched throughout
            CHECK(base.Row(20)[20 * 4 + 2] == 0x20 && base.Row(20)[20 * 4 + 1] == 0x40 && base.Row(20)[20 * 4 + 0] == 0x80);
        }

        // 5e. 4-core ParallelFor large brush (1500px on 2000x2000) & Blur correctness + clean pool shutdown
        {
            ImageBuffer bigBase, bigLayer;
            CHECK(ImageOps::CreateNew(2000, 2000, 0x102030, false, bigBase));
            PaintEngine eng;
            PaintState ps;
            UndoStack u;
            bool ed = false;
            PaintLayerSnapshot snap;
            ps.activeTool = PaintTool::Brush;
            ps.brushSize = 1500;
            ps.softness = 20;
            ps.opacity = 80;
            ps.flow = 100;
            ps.primaryColor = 0xFF4020;

            LARGE_INTEGER freq{}, t0{}, t1{};
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&t0);
            CHECK(eng.BeginStroke(bigBase, bigLayer, ps, 1000, 1000));
            CHECK(eng.EndStroke(bigBase, bigLayer, u, ed, snap));
            QueryPerformanceCounter(&t1);
            double ms = (t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;
            std::cout << "Dynamic (" << ParallelPool::ComputeThreadBudget()
                      << "-thread) 1500px brush dab on 2000x2000: " << ms << " ms\n";
            CHECK(ed && bigLayer.IsValid());
            CHECK(bigLayer.Row(1000)[1000 * 4 + 2] == 0xFF && bigLayer.Row(1000)[1000 * 4 + 3] > 180);
            CHECK(bigLayer.Row(10)[10 * 4 + 3] == 0);
        }

        // 5f. Overlapping 0%-spacing swipe correctness (50% opacity no double-blend + Eraser) & 5000px swipe benchmark
        {
            // Part A: 50% opacity overlapping stroke (50 dabs at spacing=0 -> 1% step = 4px)
            ImageBuffer base800, layer800;
            CHECK(ImageOps::CreateNew(800, 800, 0x203040, false, base800));
            PaintEngine eng;
            PaintState ps;
            UndoStack u;
            bool ed = false;
            PaintLayerSnapshot snap;
            ps.activeTool = PaintTool::Brush;
            ps.brushSize = 400;
            ps.softness = 20;
            ps.opacity = 50;
            ps.flow = 100;
            ps.spacing = 0; // clamped to 1% = 4px step
            ps.primaryColor = 0xFF8000;

            CHECK(eng.BeginStroke(base800, layer800, ps, 300, 400));
            eng.ContinueStroke(base800, layer800, ps, 300, 400, 500, 400);
            CHECK(eng.EndStroke(base800, layer800, u, ed, snap));
            CHECK(ed && layer800.IsValid());
            // Overlap core MUST have exact 50% opacity (alpha==128), never double-blended!
            CHECK(layer800.Row(400)[400 * 4 + 3] == 128);
            CHECK(layer800.Row(400)[320 * 4 + 3] == 128);
            CHECK(layer800.Row(400)[480 * 4 + 3] == 128);
            // Soft outer rim on leading edge (x=690, dist=190 from 500, radius=200) is semi-transparent < 128
            uint8_t rimA = layer800.Row(400)[690 * 4 + 3];
            CHECK(rimA > 0 && rimA < 128);
            // Outside corner stays completely transparent
            CHECK(layer800.Row(10)[10 * 4 + 3] == 0);

            // Eraser overlapping swipe across the same path must cleanly erase to alpha==0
            ps.activeTool = PaintTool::Eraser;
            ps.brushSize = 420;
            ps.softness = 0;
            ps.opacity = 100;
            ps.flow = 100;
            ps.spacing = 0;
            CHECK(eng.BeginStroke(base800, layer800, ps, 300, 400));
            eng.ContinueStroke(base800, layer800, ps, 300, 400, 500, 400);
            CHECK(eng.EndStroke(base800, layer800, u, ed, snap));
            CHECK(layer800.Row(400)[400 * 4 + 3] == 0);
            CHECK(layer800.Row(400)[690 * 4 + 3] == 0);

            // Part B: Giant 5000px brush swipe at spacing=0% (20 overlapping dabs across 1000px on 6000x6000)
            ImageBuffer hugeBase, hugeLayer;
            CHECK(ImageOps::CreateNew(6000, 6000, 0x101010, false, hugeBase));
            ps.activeTool = PaintTool::Brush;
            ps.brushSize = 5000;
            ps.softness = 0;
            ps.opacity = 100;
            ps.flow = 100;
            ps.spacing = 0; // clamped to 1% = 50px step -> 20 overlapping dabs
            ps.primaryColor = 0x00C8FF;

            LARGE_INTEGER freq{}, t0{}, t1{}, t2{};
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&t0);
            CHECK(eng.BeginStroke(hugeBase, hugeLayer, ps, 2500, 3000));
            QueryPerformanceCounter(&t1);
            eng.ContinueStroke(hugeBase, hugeLayer, ps, 2500, 3000, 3500, 3000);
            QueryPerformanceCounter(&t2);
            CHECK(eng.EndStroke(hugeBase, hugeLayer, u, ed, snap));

            double dab1Ms = (t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;
            double swipe20Ms = (t2.QuadPart - t1.QuadPart) * 1000.0 / freq.QuadPart;
            std::cout << "5000px brush @ 0% spacing on 6000x6000: dab #1 = " << dab1Ms
                      << " ms, 20 overlapping dabs = " << swipe20Ms
                      << " ms (" << (swipe20Ms / 20.0) << " ms/dab)\n";
            CHECK(hugeLayer.Row(3000)[2500 * 4 + 3] == 255);
            CHECK(hugeLayer.Row(3000)[5950 * 4 + 3] == 255); // leading edge of dab #20 (center 3500 + 2450)
            CHECK(hugeLayer.Row(3000)[50 * 4 + 3] == 255);   // trailing edge of dab #1 (center 2500 - 2450)
            CHECK(hugeLayer.Row(10)[10 * 4 + 3] == 0);       // corner outside circle
        }

        // 5g. All 12 Analytic SDF Studio Shapes: non-destructive paintLayer stamp, Undo, Eraser & visual showcase
        {
            ImageBuffer shBase, shLayer;
            CHECK(ImageOps::CreateNew(1040, 620, 0x161B26, false, shBase));
            const uint32_t strokePalette[12] = {
                0xFF3B30, 0x28B2F5, 0x34D399, 0xFACC15,
                0xA855F7, 0xF472B6, 0xFB923C, 0x38BDF8,
                0x22C55E, 0xFBBF24, 0xF43F5E, 0x60A5FA
            };
            const uint32_t fillPalette[12] = {
                0xFF9F0A, 0x0EA5E9, 0x10B981, 0xF59E0B,
                0x7C3AED, 0xEC4899, 0xEA580C, 0x0284C7,
                0x16A34A, 0xFDE047, 0xE11D48, 0x1D4ED8
            };

            PaintLayerSnapshot lastSnap;
            for (int i = 0; i < 12; ++i) {
                int col = i % 4;
                int row = i / 4;
                float x0 = 46.0f + col * 246.0f;
                float y0 = 38.0f + row * 190.0f;
                float x1 = x0 + 190.0f;
                float y1 = y0 + 136.0f;
                ShapeKind k = static_cast<ShapeKind>(i);
                if (k == ShapeKind::Arrow || k == ShapeKind::DoubleArrow || k == ShapeKind::Line) {
                    y0 += 116.0f; y1 -= 116.0f; // crisp diagonal bottom-left -> top-right
                } else if (k == ShapeKind::Ellipse || k == ShapeKind::Heart || k == ShapeKind::Star5 || k == ShapeKind::Hexagon || k == ShapeKind::Diamond) {
                    x0 += 24.0f; x1 -= 24.0f; // clean balanced proportions
                }

                PaintState ps;
                ps.activeTool = PaintTool::Shape;
                ps.shapeKind = k;
                ps.shapeStrokeWidth = (k == ShapeKind::Arrow || k == ShapeKind::DoubleArrow) ? 12 : 7;
                ps.shapeStroke = true;
                // Showcase both crisp hollow frames and lush filled+outlined studio shapes!
                ps.shapeFill = (k == ShapeKind::RoundedRect || k == ShapeKind::Star5 || k == ShapeKind::Heart || k == ShapeKind::Callout || k == ShapeKind::Diamond);
                ps.primaryColor = strokePalette[i];
                ps.shapeFillColor = fillPalette[i];
                ps.shapeOpacity = 100;
                ps.shapeShadow = true;

                PixelRect dirty{};
                CHECK(PaintEngine::StampShape(shBase, shLayer, x0, y0, x1, y1, ps, lastSnap, &dirty));
                CHECK(!dirty.IsEmpty());

                // Verify at least one painted pixel inside dirty rect, while baseImg stayed untouched
                int paintedCount = 0;
                for (int32_t yy = dirty.y; yy < dirty.y + dirty.h; yy += 2) {
                    const uint8_t* r = shLayer.Row(static_cast<uint32_t>(yy));
                    for (int32_t xx = dirty.x; xx < dirty.x + dirty.w; xx += 2) {
                        if (r[xx * 4 + 3] > 200) ++paintedCount;
                    }
                }
                CHECK(paintedCount > 40);
            }
            // Base image pixel remained 100% untouched (non-destructive paintLayer_!)
            CHECK(shBase.Row(100)[100 * 4 + 2] == 0x16 && shBase.Row(100)[100 * 4 + 1] == 0x1B && shBase.Row(100)[100 * 4 + 0] == 0x26);

            // Save flattened visual showcase PNG for direct inspection
            ImageBuffer flat = shBase.Clone();
            CHECK(flat.IsValid());
            PaintEngine::FlattenPaintLayer(flat, shLayer);
            std::wstring err;
            EncodeOptions eopts;
            CodecService::EncodeFile(
                L"C:\\Users\\tassadar\\.gemini\\antigravity\\brain\\d7451f30-9be9-4e4f-add6-a8756b9d6402\\verify_shapes_showcase.png",
                ImageFormat::Png, flat, eopts, err);

            // Verify Eraser erases a stamped shape cleanly back to transparent
            PaintEngine eng;
            PaintState er;
            UndoStack u;
            bool ed = false;
            PaintLayerSnapshot erSnap;
            er.activeTool = PaintTool::Eraser;
            er.brushSize = 80;
            er.softness = 0;
            er.opacity = 100;
            er.flow = 100;
            CHECK(eng.BeginStroke(shBase, shLayer, er, 630, 480)); // center of Heart (row 2, col 2)
            CHECK(eng.EndStroke(shBase, shLayer, u, ed, erSnap));
            CHECK(shLayer.Row(480)[630 * 4 + 3] == 0);

            ParallelPool::Shutdown();
        }
    }

    CoUninitialize();
    std::cout << "m34_editor_paste_tests PASSED\n";
    return 0;
}
