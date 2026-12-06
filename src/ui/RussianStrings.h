#pragma once

#include "UiLang.h"

namespace pixpeek::ru {

using LocStr = pixpeek::i18n::LocStr;

inline constexpr LocStr kAppTitle{ L"PixPeek", L"PixPeek" };

// Top-level menus
inline constexpr LocStr kMenuFile   { L"&Файл",        L"&File" };
inline constexpr LocStr kMenuEdit   { L"&Правка",      L"&Edit" };
inline constexpr LocStr kMenuImage  { L"&Изображение", L"&Image" };
inline constexpr LocStr kMenuOptions{ L"&Параметры",   L"&Options" };
inline constexpr LocStr kMenuView   { L"&Вид",         L"&View" };
inline constexpr LocStr kMenuHelp   { L"&Справка",     L"&Help" };

// File menu
inline constexpr LocStr kFileOpen        { L"&Открыть...\tO",                 L"&Open...\tO" };
inline constexpr LocStr kFileReopen      { L"&Переоткрыть\tShift+R",          L"&Reopen\tShift+R" };
inline constexpr LocStr kFileRecent      { L"Недавние файлы",                 L"Recent Files" };
inline constexpr LocStr kFileRecentEmpty { L"(пусто)",                        L"(empty)" };
inline constexpr LocStr kFileRecentClear { L"Очистить список",                L"Clear List" };
inline constexpr LocStr kFileThumbs      { L"&Миниатюры\tT",                  L"&Thumbnails\tT" };
inline constexpr LocStr kFileSlideshow   { L"Слайд-&шоу...\tW",               L"&Slideshow...\tW" };
inline constexpr LocStr kFileSlideshowCur{ L"Слайд-шоу из текущей папки\tCtrl+W", L"Slideshow from Folder\tCtrl+W" };
inline constexpr LocStr kFileBatch       { L"&Пакетная обработка...\tB",      L"&Batch Convert / Rename...\tB" };
inline constexpr LocStr kFileRename      { L"Переименовать...\tF2",           L"Rename...\tF2" };
inline constexpr LocStr kFileMove        { L"Переместить...\tF7",             L"Move...\tF7" };
inline constexpr LocStr kFileCopy        { L"Копировать файл...\tF8",         L"Copy File...\tF8" };
inline constexpr LocStr kFileDelete      { L"Удалить\tDel",                   L"Delete\tDel" };
inline constexpr LocStr kFileSave        { L"&Сохранить\tCtrl+S",             L"&Save\tCtrl+S" };
inline constexpr LocStr kFileSaveAs      { L"Сохранить &как...\tS",           L"Save &As...\tS" };
inline constexpr LocStr kFileSaveSel     { L"Сохранить выделение...\tCtrl+Shift+B", L"Save Selection...\tCtrl+Shift+B" };
inline constexpr LocStr kFilePrint       { L"Печать...\tCtrl+P",              L"Print...\tCtrl+P" };
inline constexpr LocStr kFileExit        { L"В&ыход\tEsc",                    L"E&xit\tEsc" };

// Edit menu
inline constexpr LocStr kEditUndo        { L"&Отменить\tCtrl+Z",              L"&Undo\tCtrl+Z" };
inline constexpr LocStr kEditRedo        { L"По&вторить\tCtrl+J",             L"&Redo\tCtrl+J" };
inline constexpr LocStr kEditCustomSel   { L"Выделение по координатам...\tShift+C", L"Custom Selection...\tShift+C" };
inline constexpr LocStr kEditMaxSelRatio { L"Выделение по пропорциям",        L"Max Selection (Aspect)" };
inline constexpr LocStr kEditInsertText  { L"Вставить текст...\tCtrl+T",      L"Insert Text...\tCtrl+T" };
inline constexpr LocStr kEditCut         { L"&Вырезать\tCtrl+X",              L"Cu&t\tCtrl+X" };
inline constexpr LocStr kEditCutOutside  { L"Вырезать вне выделения\tCtrl+Shift+O", L"Cut Outside Selection\tCtrl+Shift+O" };
inline constexpr LocStr kEditCrop        { L"&Обрезать по выделению\tCtrl+Y", L"&Crop Selection\tCtrl+Y" };
inline constexpr LocStr kEditAutoCrop    { L"Автообрезка полей\tCtrl+Shift+Y",L"Auto-Crop Borders\tCtrl+Shift+Y" };
inline constexpr LocStr kEditCopy        { L"&Копировать\tCtrl+C",            L"&Copy\tCtrl+C" };
inline constexpr LocStr kEditPaste       { L"&Вставить\tCtrl+V",              L"&Paste\tCtrl+V" };
inline constexpr LocStr kEditPasteNative { L"Вставить 1:1\tCtrl+Shift+V",     L"Paste 1:1\tCtrl+Shift+V" };
inline constexpr LocStr kEditPasteSide   { L"Приклеить изображение",          L"Append Image" };
inline constexpr LocStr kEditPasteRight  { L"Справа",                         L"Right" };
inline constexpr LocStr kEditPasteLeft   { L"Слева",                          L"Left" };
inline constexpr LocStr kEditPasteBottom { L"Снизу",                          L"Bottom" };
inline constexpr LocStr kEditPasteTop    { L"Сверху",                         L"Top" };
inline constexpr LocStr kEditClearDisplay{ L"Очистить экран\tD",              L"Clear Display\tD" };
inline constexpr LocStr kEditClearClip   { L"Очистить буфер обмена",          L"Clear Clipboard" };
inline constexpr LocStr kEditSelectAll   { L"Выделить всё\tCtrl+A",           L"Select All\tCtrl+A" };

// Image menu
inline constexpr LocStr kImgInfo         { L"&Свойства и EXIF...\tI",         L"&Properties & EXIF...\tI" };
inline constexpr LocStr kImgExif         { L"Данные EXIF...\tE",              L"EXIF Info...\tE" };
inline constexpr LocStr kImgNew          { L"Новое изображение...\tShift+N",  L"New Image...\tShift+N" };
inline constexpr LocStr kImgRotateL      { L"Повернуть влево 90°\tL",         L"Rotate Left 90°\tL" };
inline constexpr LocStr kImgRotateR      { L"Повернуть вправо 90°\tR",        L"Rotate Right 90°\tR" };
inline constexpr LocStr kImgFineRotate   { L"Точный поворот...\tCtrl+U",      L"Fine Rotation...\tCtrl+U" };
inline constexpr LocStr kImgFlipV        { L"Отразить вертикально\tV",        L"Flip Vertical\tV" };
inline constexpr LocStr kImgFlipH        { L"Отразить горизонтально\tH",      L"Flip Horizontal\tH" };
inline constexpr LocStr kImgResize       { L"Изменить размер...\tCtrl+R",     L"Resize / Resample...\tCtrl+R" };
inline constexpr LocStr kImgCanvas       { L"Размер холста...\tShift+V",      L"Canvas Size...\tShift+V" };
inline constexpr LocStr kImgBorder       { L"Добавить рамку...\tCtrl+D",      L"Add Border...\tCtrl+D" };
inline constexpr LocStr kImgGray         { L"Оттенки серого\tCtrl+G",         L"Grayscale\tCtrl+G" };
inline constexpr LocStr kImgNegative     { L"Негатив\tCtrl+Shift+N",          L"Negative\tCtrl+Shift+N" };
inline constexpr LocStr kImgColor        { L"Цветокоррекция...\tShift+G",     L"Color Corrections...\tShift+G" };
inline constexpr LocStr kImgHistogram    { L"Гистограмма...\tShift+H",        L"Histogram...\tShift+H" };
inline constexpr LocStr kImgAutoAdjust   { L"Автокоррекция\tShift+U",         L"Auto-Adjust Colors\tShift+U" };
inline constexpr LocStr kImgSharpen      { L"Резкость\tShift+S",              L"Sharpen\tShift+S" };
inline constexpr LocStr kImgBlur         { L"Размытие",                       L"Blur" };
inline constexpr LocStr kImgRedEye       { L"Устранить красные глаза\tShift+Y", L"Red-Eye Reduction\tShift+Y" };

// Options menu
inline constexpr LocStr kOptSettings     { L"&Настройки...\tP",               L"&Settings...\tP" };
inline constexpr LocStr kOptAssoc        { L"&Ассоциации файлов...",          L"&File Associations..." };
inline constexpr LocStr kOptAnimToggle   { L"Пауза / старт анимации\tG",      L"Pause / Resume Animation\tG" };
inline constexpr LocStr kOptAnimFaster   { L"Ускорить анимацию\tCtrl+Shift++",L"Faster Animation\tCtrl+Shift++" };
inline constexpr LocStr kOptAnimSlower   { L"Замедлить анимацию\tCtrl+Shift+-",L"Slower Animation\tCtrl+Shift+-" };
inline constexpr LocStr kOptExtractFrames{ L"Извлечь кадры / страницы...",    L"Extract All Frames / Pages..." };
inline constexpr LocStr kOptSort         { L"Сортировка файлов",              L"Sort Files" };
inline constexpr LocStr kOptSortName     { L"По имени",                       L"By Name" };
inline constexpr LocStr kOptSortNatural  { L"Естественная",                   L"Natural" };
inline constexpr LocStr kOptSortDate     { L"По дате",                        L"By Date" };
inline constexpr LocStr kOptSortExif     { L"По дате EXIF",                   L"By EXIF Date" };
inline constexpr LocStr kOptSortSize     { L"По размеру",                     L"By Size" };
inline constexpr LocStr kOptSortExt      { L"По типу",                        L"By Type" };
inline constexpr LocStr kOptSortNone     { L"Без сортировки",                 L"Unsorted" };
inline constexpr LocStr kOptSortDesc     { L"По убыванию",                    L"Descending" };
inline constexpr LocStr kOptWallpaper    { L"Сделать обоями рабочего стола",  L"Set as Wallpaper" };
inline constexpr LocStr kOptWallCenter   { L"По центру",                      L"Centered" };
inline constexpr LocStr kOptWallFill     { L"Заполнение",                     L"Fill" };
inline constexpr LocStr kOptWallFit      { L"По размеру",                     L"Fit" };
inline constexpr LocStr kOptMinimize     { L"Свернуть\tM",                    L"Minimize\tM" };
inline constexpr LocStr kOptAlwaysOnTop  { L"Поверх всех окон",               L"Always on Top" };

// View menu
inline constexpr LocStr kViewStatusBar   { L"Строка состояния\tAlt+Shift+S",  L"Status Bar\tAlt+Shift+S" };
inline constexpr LocStr kViewToolbar     { L"Панель инструментов\tAlt+Shift+T",L"Toolbar\tAlt+Shift+T" };
inline constexpr LocStr kViewMenuBar     { L"Строка меню\tAlt+Shift+M",       L"Menu Bar\tAlt+Shift+M" };
inline constexpr LocStr kViewCaption     { L"Заголовок окна\tAlt+Shift+C",    L"Title Bar\tAlt+Shift+C" };
inline constexpr LocStr kViewDisplayOpts { L"Режим отображения",              L"Display Fit Mode" };
inline constexpr LocStr kFitWin1to1      { L"Подогнать окно под фото (1:1)\tShift+O", L"Fit Window to Image (1:1)\tShift+O" };
inline constexpr LocStr kFitAllWin       { L"Вписать в окно\tShift+W",        L"Fit Image to Window\tShift+W" };
inline constexpr LocStr kFitBigWin       { L"Вписывать в окно только большие",L"Fit Only Big Images to Window" };
inline constexpr LocStr kFitWidthWin     { L"По ширине окна",                 L"Fit to Window Width" };
inline constexpr LocStr kFitHeightWin    { L"По высоте окна",                 L"Fit to Window Height" };
inline constexpr LocStr kFitSmallWin     { L"По меньшей стороне окна",        L"Fit to Short Side of Window" };
inline constexpr LocStr kFitAllDesk      { L"Вписать в экран\tF",             L"Fit Image to Desktop\tF" };
inline constexpr LocStr kFitBigDesk      { L"Вписывать в экран только большие",L"Fit Only Big Images to Desktop" };
inline constexpr LocStr kFitWidthDesk    { L"По ширине экрана",               L"Fit to Desktop Width" };
inline constexpr LocStr kFitHeightDesk   { L"По высоте экрана",               L"Fit to Desktop Height" };
inline constexpr LocStr kFitSmallDesk    { L"По меньшей стороне экрана",      L"Fit to Short Side of Desktop" };
inline constexpr LocStr kFitNone         { L"Не масштабировать",              L"Do Not Fit" };
inline constexpr LocStr kFitResample     { L"Сглаживание при масштабе",       L"Smooth Resampling" };
inline constexpr LocStr kFitCenter       { L"Центрировать в окне",            L"Center Image in Window" };
inline constexpr LocStr kViewFullscreen  { L"На весь экран\tEnter",           L"Fullscreen\tEnter" };
inline constexpr LocStr kViewNext        { L"Следующий файл\t→",              L"Next File\t→" };
inline constexpr LocStr kViewPrev        { L"Предыдущий файл\t←",             L"Previous File\t←" };
inline constexpr LocStr kViewFirst       { L"Первый файл\tCtrl+Home",         L"First File\tCtrl+Home" };
inline constexpr LocStr kViewLast        { L"Последний файл\tCtrl+End",       L"Last File\tCtrl+End" };
inline constexpr LocStr kViewRandom      { L"Случайный файл\tCtrl+M",         L"Random File\tCtrl+M" };
inline constexpr LocStr kViewRefresh     { L"Обновить\tF5",                   L"Refresh\tF5" };
inline constexpr LocStr kViewAutoSlide   { L"Автопросмотр\tShift+A",          L"Auto-Advance\tShift+A" };
inline constexpr LocStr kViewZoomIn      { L"Увеличить\t+",                   L"Zoom In\t+" };
inline constexpr LocStr kViewZoomOut     { L"Уменьшить\t-",                   L"Zoom Out\t-" };
inline constexpr LocStr kViewLockZoom    { L"Зафиксировать масштаб\tShift+L", L"Lock Zoom\tShift+L" };
inline constexpr LocStr kViewLockScroll  { L"Зафиксировать прокрутку\tCtrl+Shift+K", L"Lock Scroll\tCtrl+Shift+K" };
inline constexpr LocStr kViewZoom100     { L"Исходный размер 100%\tCtrl+H",   L"Original Size 100%\tCtrl+H" };
inline constexpr LocStr kViewHex         { L"Просмотр в HEX\tF3",             L"HEX View\tF3" };
inline constexpr LocStr kViewMultipage   { L"Страницы",                       L"Multipage" };
inline constexpr LocStr kViewPageNext    { L"Следующая страница\tCtrl+PgDn",  L"Next Page\tCtrl+PgDn" };
inline constexpr LocStr kViewPagePrev    { L"Предыдущая страница\tCtrl+PgUp", L"Previous Page\tCtrl+PgUp" };
inline constexpr LocStr kViewPageFirst   { L"Первая страница\tShift+Home",    L"First Page\tShift+Home" };
inline constexpr LocStr kViewPageLast    { L"Последняя страница\tShift+End",  L"Last Page\tShift+End" };
inline constexpr LocStr kViewDarkMode    { L"Тёмная тема",                    L"Dark Theme" };
inline constexpr LocStr kViewFolderTree  { L"Проводник\tCtrl+E",              L"Explorer Panel\tCtrl+E" };

// Help menu
inline constexpr LocStr kHelpHotkeys     { L"Горячие клавиши\tF1",            L"Keyboard Shortcuts\tF1" };
inline constexpr LocStr kHelpAbout       { L"О программе...\tA",              L"About PixPeek...\tA" };

// Toolbar tooltips & labels
inline constexpr LocStr kTipOpen         { L"Открыть (O)",                    L"Open (O)" };
inline constexpr LocStr kTipSave         { L"Сохранить как (S)",              L"Save As (S)" };
inline constexpr LocStr kTipPrev         { L"Предыдущий (←)",                 L"Previous (←)" };
inline constexpr LocStr kTipNext         { L"Следующий (→)",                  L"Next (→)" };
inline constexpr LocStr kTipZoomIn       { L"Увеличить (+)",                  L"Zoom In (+)" };
inline constexpr LocStr kTipZoomOut      { L"Уменьшить (-)",                  L"Zoom Out (-)" };
inline constexpr LocStr kTipZoom100      { L"100% (Ctrl+H)",                  L"100% (Ctrl+H)" };
inline constexpr LocStr kTipFit          { L"Вписать в экран (F)",            L"Fit to Screen (F)" };
inline constexpr LocStr kTipFullscreen   { L"Полный экран (Enter)",           L"Fullscreen (Enter)" };
inline constexpr LocStr kTipRotateL      { L"Повернуть влево 90° (L)",        L"Rotate Left 90° (L)" };
inline constexpr LocStr kTipRotateR      { L"Повернуть вправо 90° (R)",       L"Rotate Right 90° (R)" };
inline constexpr LocStr kTipCopy         { L"Копировать (Ctrl+C)",            L"Copy (Ctrl+C)" };
inline constexpr LocStr kTipPaste        { L"Вставить (Ctrl+V)",              L"Paste (Ctrl+V)" };
inline constexpr LocStr kTipPaste1to1    { L"Вставить 1:1 (Ctrl+Shift+V)",    L"Paste 1:1 (Ctrl+Shift+V)" };
inline constexpr LocStr kBtnPaste1to1    { L"Вставить 1:1",                   L"Paste 1:1" };
inline constexpr LocStr kTipPaintPanel   { L"Панель ретуши (F12)",            L"Retouch Panel (F12)" };
inline constexpr LocStr kEditPaintPanel  { L"Панель ретуши\tF12",             L"Retouch Panel\tF12" };
inline constexpr LocStr kTipCrop         { L"Обрезать (Ctrl+Y)",              L"Crop (Ctrl+Y)" };
inline constexpr LocStr kTipUndo         { L"Отменить (Ctrl+Z)",              L"Undo (Ctrl+Z)" };
inline constexpr LocStr kTipDelete       { L"Удалить (Del)",                  L"Delete (Del)" };
inline constexpr LocStr kTipThumbs       { L"Миниатюры (T)",                  L"Thumbnails (T)" };
inline constexpr LocStr kTipBatch        { L"Пакетная обработка (B)",         L"Batch Process (B)" };
inline constexpr LocStr kTipInfo         { L"Свойства и EXIF (I)",            L"Properties & EXIF (I)" };
inline constexpr LocStr kTipSettings     { L"Настройки (P)",                  L"Settings (P)" };

// Status bar & prompts
inline constexpr LocStr kEmptyStateHint  { L"Откройте изображение (O) или перетащите файл", L"Open an image (O) or drop a file" };
inline constexpr LocStr kConfirmDelete   { L"Удалить файл в корзину?",        L"Move file to Recycle Bin?" };
inline constexpr LocStr kConfirmPermDel  { L"Удалить файл безвозвратно?",     L"Permanently delete this file?" };
inline constexpr LocStr kConfirmSave     { L"Изображение изменено. Сохранить?", L"Image has been modified. Save changes?" };

} // namespace pixpeek::ru
