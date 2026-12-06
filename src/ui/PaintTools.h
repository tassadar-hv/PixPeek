#pragma once

#include "EditorApi.h"
#include "PixPeekTypes.h"
#include <cstdint>
#include <string>
#include <vector>
#include <windows.h>

namespace pixpeek {

enum class PaintTool {
    Pointer = 0,
    Heal = 1,
    Clone = 2,
    Brush = 3,
    Eraser = 4,
    Text = 5,
    Shape = 6
};

enum class ShapeKind {
    Arrow = 0,       // Стрелка
    DoubleArrow = 1, // Двойная стрелка
    Line = 2,        // Линия
    Rect = 3,        // Прямоугольник / Квадрат
    RoundedRect = 4, // Скруглённый
    Ellipse = 5,     // Круг / Овал
    Triangle = 6,    // Треугольник
    Diamond = 7,     // Ромб
    Hexagon = 8,     // Шестиугольник
    Star5 = 9,       // Звезда
    Heart = 10,      // Сердце
    Callout = 11     // Облачко / Выноска
};

enum class HealMethod {
    Spot = 0,   // Пятно
    Soft = 1,   // Мягкий
    Object = 2  // Объект
};

enum class CloneMode {
    Paint = 0,  // Краска
    Source = 1  // Источник
};

enum class BrushShape {
    Round = 0,       // Основной круглый
    Square = 1,      // Квадрат
    Star4 = 2,       // Звезда 4-луч.
    Star6 = 3,       // Звезда 6-луч.
    Calligraphy = 4, // Каллиграфия (наклонный овал)
    Cross = 5,       // Крест
    Hexagon = 6      // Шестиугольник
};

enum class MirrorMode {
    None = 0,       // Нет
    Horizontal = 1, // По горизонтали
    Vertical = 2,   // По вертикали
    Both = 3        // Обе оси
};

enum class TextAlign {
    Left = 0,
    Center = 1,
    Right = 2,
    Justify = 3
};

enum class CurveMode {
    Arc = 0,    // Дуга
    Circle = 1, // Круг
    Half = 2    // Половина
};

enum class DeformShape {
    BottomDip = 0, // Выемка/флаг снизу
    Bulge = 1,     // Выпуклость/ромб
    TopArch = 2    // Арка сверху
};

enum class DeformCorner {
    Round = 0,   // Круговая
    Angular = 1  // Угловая
};

enum class TextBgScope {
    Full = 0, // Полный
    Line = 1, // Строка
    Word = 2  // Слово
};

struct PaintState {
    bool panelOpen = false;
    PaintTool activeTool = PaintTool::Pointer;

    // RGB 0x00RRGGBB (matching screenshots: vivid red foreground, black background)
    uint32_t primaryColor = 0x00FF0000u;
    uint32_t secondaryColor = 0x00000000u;
    std::vector<uint32_t> recentColors = {
        0x00000000u, 0x00FF0000u, 0x00FFFFFFu, 0x00808080u,
        0x0000ACE6u, 0x0022C55Eu, 0x00FACC15u, 0x00A855F7u
    };

    // Heal settings (1..5000 px)
    HealMethod healMethod = HealMethod::Spot;
    int healSize = 50; // 1..5000

    // Shared Brush / Clone / Eraser settings (1..5000 px)
    int brushSize = 10;       // 1..5000 px
    int softness = 20;        // Мягкость 0..100 %
    int spacing = 20;         // Шаг 1..200 %
    int angleDeg = 0;         // Угол 0..359
    int roundness = 100;      // Сплющивание 15..100 %
    BrushShape brushShape = BrushShape::Round;
    int opacity = 100;        // Непрозрачность 1..100 %
    int flow = 100;           // Поток 1..100 %
    MirrorMode mirror = MirrorMode::None;
    bool scatter = false;     // Разбросать
    bool hardTip = false;     // Жесткий кончик

    // Clone settings
    CloneMode cloneMode = CloneMode::Source;
    bool cloneAligned = false;     // Выровнено
    bool cloneSampleAll = false;   // Выборка всех слоев
    bool hasCloneSource = false;
    int32_t cloneSrcX = 0, cloneSrcY = 0;
    int32_t cloneOffsetX = 0, cloneOffsetY = 0;
    bool cloneOffsetLocked = false;

    // Text settings
    std::wstring fontFamily = L"Segoe UI";
    int fontSize = 60;        // 1..1000 px
    uint32_t textColor = 0x00FF0000u;
    int textAlpha = 100;      // 0..100% transparency for text fill
    int lineSpacing = 0;      // Пространство линий (-100..100)
    int letterSpacing = 0;    // Пространство букв (-20..100)
    TextAlign textAlign = TextAlign::Center;
    bool textAllCaps = false; // TT
    bool textItalic = false;  // I
    bool textBold = false;    // B
    bool textUnderline = false; // U
    bool styleCurve = false;  // Кривая
    bool styleDeform = false; // Деформация
    bool styleBg = false;     // Фон
    bool styleOutline = false;// Контур
    bool styleShadow = false; // Тень

    // "Стили" — Кривая
    CurveMode curveMode = CurveMode::Arc;
    int curveAmount = 0;          // Сумма (-100..100)

    // "Стили" — Деформация
    DeformShape deformShape = DeformShape::BottomDip;
    DeformCorner deformCorner = DeformCorner::Round;
    int deformEdge = 0;           // Размер кромки (-100..100)
    int deformCenter = 0;         // Размер центра (-100..100)
    int deformHoriz = 0;          // Горизонтальное смещение (-100..100)
    int deformVert = 0;           // Вертикальное смещение (-100..100)

    // "Стили" — Фон
    uint32_t bgColor = 0x00555555u;
    int bgAlpha = 100;            // 0..100% transparency for background
    bool bgPunch = false;         // Штамповка (knockout)
    int bgOffset = 0;             // Смещение (-100..100)
    TextBgScope bgScope = TextBgScope::Full; // Полный / Строка / Слово

    // "Стили" — Контур
    uint32_t outlineColor = 0x00555555u;
    int outlineAlpha = 100;       // 0..100% transparency for outline
    bool outlinePunch = false;    // Штамповка (hollow text)
    int outlineWidth = 30;        // Размер (1..100)
    int outlineDist = 0;          // Расстояние (0..100)
    int outlineAngle = 305;       // Направление (0..360)

    // "Стили" — Тень
    uint32_t shadowColor = 0x00000000u;
    int shadowBlur = 30;          // Размытие (0..100)
    int shadowOffset = 30;        // Расстояние (0..100)
    int shadowAngle = 160;        // Направление (0..360)
    int shadowOpacity = 60;       // Непрозрачность (0..100)

    // Shape tool settings (12 studio SDF shapes)
    ShapeKind shapeKind = ShapeKind::Arrow;
    int shapeStrokeWidth = 6;         // Толщина контура / стрелки (1..200 px)
    bool shapeStroke = true;          // Контур вкл/выкл
    bool shapeFill = false;           // Заливка вкл/выкл
    uint32_t shapeFillColor = 0x0028B2F5u; // Цвет заливки (sky-cyan by default)
    int shapeOpacity = 100;           // Непрозрачность фигуры (1..100 %)
    bool shapeShadow = true;          // Мягкая тень (по умолчанию вкл -> студийный вид)

    // Last-used reference values for blue delta highlight on every slider
    struct LastUsed {
        int healSize = 50;
        int brushSize = 10;
        int softness = 20;
        int spacing = 20;
        int opacity = 100;
        int flow = 100;
        int fontSize = 60;
        int lineSpacing = 0;
        int letterSpacing = 0;
        int curveAmount = 0;
        int deformEdge = 0;
        int deformCenter = 0;
        int deformHoriz = 0;
        int deformVert = 0;
        int bgOffset = 0;
        int outlineWidth = 30;
        int outlineDist = 0;
        int outlineAngle = 305;
        int shadowBlur = 30;
        int shadowOffset = 30;
        int shadowAngle = 160;
        int shadowOpacity = 60;
        int shapeStrokeWidth = 6;
        int shapeOpacity = 100;
    } lastUsed;

    void CommitLastUsedStroke() noexcept {
        lastUsed.healSize = healSize;
        lastUsed.brushSize = brushSize;
        lastUsed.softness = softness;
        lastUsed.spacing = spacing;
        lastUsed.opacity = opacity;
        lastUsed.flow = flow;
    }

    void CommitLastUsedText() noexcept {
        lastUsed.fontSize = fontSize;
        lastUsed.lineSpacing = lineSpacing;
        lastUsed.letterSpacing = letterSpacing;
        lastUsed.curveAmount = curveAmount;
        lastUsed.deformEdge = deformEdge;
        lastUsed.deformCenter = deformCenter;
        lastUsed.deformHoriz = deformHoriz;
        lastUsed.deformVert = deformVert;
        lastUsed.bgOffset = bgOffset;
        lastUsed.outlineWidth = outlineWidth;
        lastUsed.outlineDist = outlineDist;
        lastUsed.outlineAngle = outlineAngle;
        lastUsed.shadowBlur = shadowBlur;
        lastUsed.shadowOffset = shadowOffset;
        lastUsed.shadowAngle = shadowAngle;
        lastUsed.shadowOpacity = shadowOpacity;
    }

    // Shift+click straight-line chaining
    bool hasLastStrokePt = false;
    int32_t lastStrokeX = 0, lastStrokeY = 0;

    int ActiveSize() const noexcept {
        return (activeTool == PaintTool::Heal) ? healSize : brushSize;
    }

    void SetActiveSize(int s) noexcept {
        s = (s < 1) ? 1 : (s > 5000 ? 5000 : s);
        if (activeTool == PaintTool::Heal) healSize = s;
        else brushSize = s;
    }

    bool IsBrushLike() const noexcept {
        return activeTool == PaintTool::Brush ||
               activeTool == PaintTool::Eraser ||
               activeTool == PaintTool::Clone ||
               activeTool == PaintTool::Heal;
    }

    void SwapColors() noexcept {
        std::swap(primaryColor, secondaryColor);
    }

    void PushRecentColor(uint32_t rgb) {
        rgb &= 0x00FFFFFFu;
        for (auto it = recentColors.begin(); it != recentColors.end(); ++it) {
            if (*it == rgb) { recentColors.erase(it); break; }
        }
        recentColors.insert(recentColors.begin(), rgb);
        if (recentColors.size() > 12) recentColors.resize(12);
    }
};

// Sparse 64x64 tile Undo snapshot for the non-destructive paint layer (captured incrementally during drag -> 0ms release, tiny RAM!)
struct PaintLayerTile {
    int32_t x = 0, y = 0, w = 0, h = 0;
    bool allZero = false; // True when tile was completely transparent before stroke -> 0 bytes allocated!
    std::vector<uint8_t> beforePixels;
};

struct PaintLayerSnapshot {
    std::vector<PaintLayerTile> tiles;
    size_t ByteSize() const noexcept {
        size_t total = 0;
        for (const auto& t : tiles) total += t.beforePixels.size();
        return total;
    }
};

class PaintEngine {
public:
    bool IsStroking() const noexcept { return active_; }

    // Evaluates exact brush tip alpha [0..1] at local offset (dx, dy) from dab center
    static float EvalBrushMask(float dx, float dy, float radius,
                               float softness01, BrushShape shape,
                               float angleDeg, float roundness01, bool hardTip) noexcept;

    // Outline of the brush tip (exact same geometry as the dab mask), n points around the
    // center, in the same units as radius. Used for the on-canvas cursor preview.
    static void BuildBrushOutline(BrushShape shape, float radius, float angleDeg, float roundness01,
                                  float* xs, float* ys, int n) noexcept;

    // Renders a single brush tip preview onto an ARGB DIB rectangle (for Brush Settings popup)
    static void RenderDabPreview(uint8_t* dib, int w, int h, int stride,
                                 const RECT& rc, const PaintState& st,
                                 uint32_t checkerA, uint32_t checkerB) noexcept;

    // Renders a realistic wavy stroke preview showing exact Spacing/Step (Шаг) & Softness
    static void RenderWavyStrokePreview(uint8_t* dib, int w, int h, int stride,
                                        const RECT& rc, const PaintState& st,
                                        uint32_t checkerA, uint32_t checkerB) noexcept;

    // Starts stroke: Brush, Clone & Eraser operate on paintLayer (non-destructive!);
    // Heal operates directly on baseImg.
    bool BeginStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                     PaintState& state, int32_t imgX, int32_t imgY);

    void ContinueStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                        const PaintState& state,
                        int32_t x0, int32_t y0, int32_t x1, int32_t y1);

    // Ends stroke; returns true if pixels changed, and populates outOnPaintLayer + outLayerSnap (if paintLayer edited)
    // or pushes onto baseUndoStack (if baseImg edited).
    bool EndStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                   UndoStack& baseUndoStack,
                   bool& outEditedPaintLayer, PaintLayerSnapshot& outLayerSnap);

    void CancelStroke(ImageBuffer& baseImg, ImageBuffer& paintLayer);
    void ClearTipCache() noexcept {
        std::vector<uint8_t>().swap(tipAlpha_);
        std::vector<int16_t>().swap(tipSolidL_);
        std::vector<int16_t>().swap(tipSolidR_);
        std::vector<int16_t>().swap(tipNonZeroL_);
        std::vector<int16_t>().swap(tipNonZeroR_);
        tipKey_ = {}; tipDim_ = 0;
    }

    // Stamps styled Unicode/Russian text onto paintLayer (so Eraser can erase text too!)
    static bool StampText(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                          int32_t imgX, int32_t imgY,
                          const std::wstring& text, const PaintState& state,
                          PaintLayerSnapshot& outLayerSnap);

    // Caret metrics inside the rendered text bitmap (for direct on-canvas inline text editing)
    struct TextCaretMetrics {
        int32_t x = 0;
        int32_t y = 0;
        int32_t h = 24;
        bool valid = false;
    };

    // Renders styled text (font, format, all "Стили" effects) into a straight-alpha BGRA buffer.
    // originX/originY = where the top-left of the first text line sits inside outImg.
    static bool RenderTextImage(const std::wstring& text, const PaintState& state,
                                ImageBuffer& outImg, int32_t& originX, int32_t& originY,
                                size_t caretPos = static_cast<size_t>(-1),
                                TextCaretMetrics* outCaret = nullptr,
                                bool isPlaceholder = false,
                                int32_t minBoxWidth = 0);

    // Straight-alpha "over" of src (resampled to dstW x dstH if needed) onto the paint layer
    static bool StampImageToLayer(ImageBuffer& baseImg, ImageBuffer& paintLayer, const ImageBuffer& src,
                                  int32_t dstX, int32_t dstY, uint32_t dstW, uint32_t dstH,
                                  PaintLayerSnapshot& outLayerSnap);

    // Stamps dialog-inserted wrapped text box (Ctrl+T) onto paintLayer so Eraser erases it too
    static bool StampTextBox(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                             const std::wstring& text, const PixelRect& rect,
                             const std::wstring& fontName, int fontSize,
                             bool bold, bool italic, uint32_t textRgb,
                             bool transparentBg, uint32_t bgRgb,
                             PaintLayerSnapshot& outLayerSnap);

    // Returns localized Russian name for each ShapeKind
    static const wchar_t* ShapeKindName(ShapeKind kind) noexcept;

    // Applies Shift aspect-ratio / 15-degree angle snap to drag endpoint (x1, y1)
    static void ConstrainShapeDrag(ShapeKind kind, float x0, float y0, float& x1, float& y1) noexcept;

    // Renders an analytic SDF anti-aliased shape directly into any 32-bit BGRA DIB (used for 60 FPS canvas live preview & popup icons!)
    // scalePx converts state.shapeStrokeWidth from image pixels into target DIB pixels (1.0f for native image space, zoom for viewport preview).
    static void RenderShapeOnDib(uint8_t* dib, int w, int h, int stride,
                                 float x0, float y0, float x1, float y1,
                                 const PaintState& state, float scalePx = 1.0f,
                                 const RECT* clipRect = nullptr) noexcept;

    // Stamps a shape non-destructively onto paintLayer at full image resolution with sparse 64x64 Undo tiles
    static bool StampShape(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                           float x0, float y0, float x1, float y1,
                           const PaintState& state,
                           PaintLayerSnapshot& outLayerSnap,
                           PixelRect* outDirtyRect = nullptr);

    // Composites non-destructive paintLayer onto baseImg (used before Save / Copy / Crop / Rotate)
    static void FlattenPaintLayer(ImageBuffer& baseImg, const ImageBuffer& paintLayer) noexcept;

private:
    void ApplyDabPoint(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                       const PaintState& state, float cx, float cy);
    void ApplyDabSingle(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                        const PaintState& state, float cx, float cy);
    void Apply1pxBresenham(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                           const PaintState& state, int32_t x0, int32_t y0, int32_t x1, int32_t y1);
    void Plot1px(ImageBuffer& baseImg, ImageBuffer& paintLayer,
                 const PaintState& state, int32_t x, int32_t y);
    void ApplySpotHealDab(const ImageBuffer& baseImg, ImageBuffer& paintLayer, const PaintState& state, float cx, float cy);
    void ApplySourceHealDab(const ImageBuffer& baseImg, ImageBuffer& paintLayer, const PaintState& state, float cx, float cy);
    void ExpandDirty(int32_t x0, int32_t y0, int32_t x1, int32_t y1);

    // Lazy copy-on-write snapshot: only 64x64 tiles that a stroke touches are copied
    // from the target buffer (no full-image memcpy on mouse-down).
    void BeginLazySnapshot(const ImageBuffer& target);
    void EnsureSnap(int32_t x0, int32_t y0, int32_t x1, int32_t y1) noexcept; // inclusive
    void RestoreSnapTiles(ImageBuffer& target) noexcept;
    void EndLazySnapshot() noexcept;
    void SampleAllSource(const ImageBuffer& baseImg, int32_t sx, int32_t sy, uint8_t out[4]) noexcept;
    void EnsureTipCache(const PaintState& state) noexcept;

    bool active_ = false;
    bool strokeTargetsPaintLayer_ = false;
    float residualDist_ = 0.0f;
    uint32_t rngState_ = 0x12345678u;
    ImageBuffer snapshot_;          // Pre-stroke snapshot of the active target buffer (tile-lazy)
    const ImageBuffer* snapTarget_ = nullptr;
    std::vector<uint8_t> tileCaptured_;
    std::vector<uint8_t> tileFullMask_; // 1 when every pixel in 64x64 tile already reached mask==255 in this stroke!
    std::vector<PaintLayerTile> strokeUndoTiles_; // incrementally populated during stroke -> O(1) move on EndStroke!
    uint32_t tilesX_ = 0, tilesY_ = 0;
    bool sampleAll_ = false;        // Clone with "Выборка всех слоёв": composite computed on the fly
    VirtualBuffer maskBuf_;         // Per-stroke max alpha [0..255], demand-zero pages
    uint8_t* mask_ = nullptr;
    bool hasDirty_ = false;
    int32_t dirtyMinX_ = 0, dirtyMinY_ = 0, dirtyMaxX_ = 0, dirtyMaxY_ = 0;

    // Precomputed 8-bit brush tip stamp cache (rebuilt only when tip settings change -> zero per-pixel trig/sqrt!)
    struct TipKey {
        int size = 0;
        int softness = -1;
        BrushShape shape = BrushShape::Round;
        int angleDeg = 0;
        int roundness = 100;
        bool hardTip = false;
        bool operator==(const TipKey& o) const noexcept {
            return size == o.size && softness == o.softness && shape == o.shape &&
                   angleDeg == o.angleDeg && roundness == o.roundness && hardTip == o.hardTip;
        }
    };
    TipKey tipKey_{};
    std::vector<uint8_t> tipAlpha_;
    std::vector<int16_t> tipSolidL_;   // Per-row widest contiguous span [L..R] where tipAlpha_ == 255 (L > R if none)
    std::vector<int16_t> tipSolidR_;
    std::vector<int16_t> tipNonZeroL_; // Per-row tight bounding span [L..R] where tipAlpha_ > 0 (L > R if empty)
    std::vector<int16_t> tipNonZeroR_;
    int tipDim_ = 0;      // side length in tipAlpha_ (capped at 512 for huge brushes up to 5000px)
    int tipHalfExt_ = 0;  // pixel half-extent in image space
    bool tipScaled_ = false;
};

} // namespace pixpeek
