#include "terminal.h"
#include "ghostty_vt.h"
#include "highlight_syntax.h"
#include "resource.h"
#include <windowsx.h>
#include <imm.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwrite_1.h>
#include <cstring>
#include <cstdlib>
#include <chrono>
#include <regex>

static const wchar_t* kTermClass = L"KubaTermTerminal";
static const uint32_t kDefFg = 0xE5E5E5;
static const uint32_t kDefBg = 0x101010;
static const uint32_t kSelBg = 0x264F78;

static UINT GetWindowDpiSafe(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static GetDpiForWindowFn fn = []() -> GetDpiForWindowFn {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        return u32 ? reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(u32, "GetDpiForWindow")) : nullptr;
    }();
    if (fn && hwnd) {
        UINT dpi = fn(hwnd);
        if (dpi >= 96) return dpi;
    }
    HDC dc = GetDC(hwnd);
    UINT dpi = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(hwnd, dc);
    return dpi >= 96 ? dpi : 96;
}

static gvt::Key MapVkToGhosttyKey(WPARAM vk) {
    if (vk >= 'A' && vk <= 'Z') return (gvt::Key)(gvt::KeyA + (int)(vk - 'A'));
    if (vk >= '0' && vk <= '9') return (gvt::Key)(gvt::KeyDigit0 + (int)(vk - '0'));
    switch (vk) {
        case VK_BACK: return gvt::KeyBackspace;
        case VK_TAB: return gvt::KeyTab;
        case VK_RETURN: return gvt::KeyEnter;
        case VK_ESCAPE: return gvt::KeyEscape;
        case VK_SPACE: return gvt::KeySpace;
        case VK_PRIOR: return gvt::KeyPageUp;
        case VK_NEXT: return gvt::KeyPageDown;
        case VK_END: return gvt::KeyEnd;
        case VK_HOME: return gvt::KeyHome;
        case VK_LEFT: return gvt::KeyArrowLeft;
        case VK_UP: return gvt::KeyArrowUp;
        case VK_RIGHT: return gvt::KeyArrowRight;
        case VK_DOWN: return gvt::KeyArrowDown;
        case VK_INSERT: return gvt::KeyInsert;
        case VK_DELETE: return gvt::KeyDelete;
        case VK_F1: return gvt::KeyF1;
        case VK_F2: return gvt::KeyF2;
        case VK_F3: return gvt::KeyF3;
        case VK_F4: return gvt::KeyF4;
        case VK_F5: return gvt::KeyF5;
        case VK_F6: return gvt::KeyF6;
        case VK_F7: return gvt::KeyF7;
        case VK_F8: return gvt::KeyF8;
        case VK_F9: return gvt::KeyF9;
        case VK_F10: return gvt::KeyF10;
        case VK_F11: return gvt::KeyF11;
        case VK_F12: return gvt::KeyF12;
        case VK_OEM_MINUS: return gvt::KeyMinus;
        case VK_OEM_PLUS: return gvt::KeyEqual;
        case VK_OEM_4: return gvt::KeyBracketLeft;
        case VK_OEM_6: return gvt::KeyBracketRight;
        case VK_OEM_5: return gvt::KeyBackslash;
        case VK_OEM_1: return gvt::KeySemicolon;
        case VK_OEM_7: return gvt::KeyQuote;
        case VK_OEM_3: return gvt::KeyBackquote;
        case VK_OEM_COMMA: return gvt::KeyComma;
        case VK_OEM_PERIOD: return gvt::KeyPeriod;
        case VK_OEM_2: return gvt::KeySlash;
        default: return gvt::KeyUnidentified;
    }
}

static uint32_t UnshiftedCodepointForVk(WPARAM vk) {
    if (vk >= 'A' && vk <= 'Z') return (uint32_t)('a' + (vk - 'A'));
    if (vk >= '0' && vk <= '9') return (uint32_t)vk;
    switch (vk) {
        case VK_SPACE: return ' ';
        case VK_OEM_MINUS: return '-';
        case VK_OEM_PLUS: return '=';
        case VK_OEM_4: return '[';
        case VK_OEM_6: return ']';
        case VK_OEM_5: return '\\';
        case VK_OEM_1: return ';';
        case VK_OEM_7: return '\'';
        case VK_OEM_3: return '`';
        case VK_OEM_COMMA: return ',';
        case VK_OEM_PERIOD: return '.';
        case VK_OEM_2: return '/';
        default: return 0;
    }
}

static uint16_t CurrentMods() {
    uint16_t m = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) m |= gvt::ModShift;
    if (GetKeyState(VK_CONTROL) & 0x8000) m |= gvt::ModControl;
    if (GetKeyState(VK_MENU) & 0x8000) m |= gvt::ModAlt;
    return m;
}

struct HlColStyle {
    uint32_t fg = 0;
    uint32_t bg = 0;
    bool hasFg = false;
    bool hasBg = false;
    bool underline = false;
};

struct Terminal::Impl {
    HWND hwnd_ = nullptr;
    HWND parent_ = nullptr;
    HWND notify_ = nullptr;
    int sid_ = 0;

    std::function<void(const std::string&)> onSend_;
    std::function<void(int, int)> onResize_;
    std::function<void(const std::wstring&)> onTitle_;

    // --- libghostty-vt handles ---
    const gvt::Api* vt_ = nullptr;
    intptr_t term_ = 0;
    intptr_t renderState_ = 0;
    intptr_t rowIter_ = 0;
    intptr_t rowCells_ = 0;
    intptr_t keyEnc_ = 0;
    intptr_t keyEv_ = 0;
    intptr_t mouseEnc_ = 0;
    intptr_t mouseEv_ = 0;
    intptr_t selGesture_ = 0;
    intptr_t gestPress_ = 0;
    intptr_t gestDrag_ = 0;
    intptr_t gestRelease_ = 0;
    intptr_t search_ = 0;

    HWND findEdit_ = nullptr;
    HWND findPrev_ = nullptr;
    HWND findNext_ = nullptr;
    HWND findClose_ = nullptr;
    HWND findCount_ = nullptr;
    bool findVisible_ = false;
    std::wstring findStatus_;
    std::function<void(const std::string&)> onCwd_;

    FILE* logFile_ = nullptr;
    std::string logLine_;
    int logEscState_ = 0;
    int logMaxMB_ = 5;
    bool confirmMultiLinePaste_ = true;

    int cols_ = 80;
    int rows_ = 24;
    int scrollbackMax_ = 2000;

    // Last rendered cursor viewport coords (for IME positioning)
    int curX_ = 0;
    int curY_ = 0;
    bool curBlink_ = true;

    // Lightweight OSC 0/2 title sniffer
    int oscState_ = 0; // 0=idle, 1=saw ESC, 2=in OSC, 3=in OSC saw ESC
    std::string oscBuf_;

    // --- Direct2D / DirectWrite rendering state ---
    std::wstring fontName_ = L"Consolas";
    int fontHeight_ = 16;
    std::wstring themeName_ = L"Kuba Dark";
    uint32_t selBg_ = kSelBg;
    UINT dpi_ = 96;
    ID2D1HwndRenderTarget* rt_ = nullptr;
    ID2D1SolidColorBrush* brush_ = nullptr;
    IDWriteTextFormat* fmtNormal_ = nullptr;
    IDWriteTextFormat* fmtBold_ = nullptr;
    IDWriteTextFormat* fmtItalic_ = nullptr;
    IDWriteTextFormat* fmtCjkNormal_ = nullptr;
    IDWriteTextFormat* fmtCjkBold_ = nullptr;
    std::unordered_map<uint64_t, IDWriteTextLayout*> glyphLayouts_;
    LOGFONTW primaryLf_{};
    int cellW_ = 8;
    int cellH_ = 18;
    int padX_ = 6;
    int padY_ = 4;
    bool renderTimerActive_ = false;
    bool scrollbarDirty_ = false;

    struct DrawCell {
        wchar_t text[16];
        int textLen;
        uint32_t firstCp;
        uint32_t fg;
        uint32_t bg;
        uint16_t flags;
        int width;
    };
    std::vector<DrawCell> lineBuf_;

    bool focused_ = false;
    bool cursorOn_ = true;
    bool connected_ = false;
    bool selecting_ = false;
    bool mouseButtonDown_ = false;
    int mouseButton_ = gvt::MouseButtonNone;

    std::string searchNeedle_;
    int backspaceMode_ = 0; // 0 = DEL (0x7F), 1 = BS (0x08)
    bool copyOnSelect_ = false;
    bool rightClickPaste_ = false;
    bool imeComposing_ = false;
    std::wstring imeComp_;
    wchar_t highSurrogate_ = 0;

    // In-terminal password prompt (masked) and ended-session key prompt
    bool passwordMode_ = false;
    std::wstring passwordBuf_;
    std::function<void(const std::string&)> onPasswordSubmit_;
    std::function<void()> onPasswordCancel_;
    bool ended_ = false;
    bool endedCanRestart_ = false;
    std::function<void()> onEndedRestart_;
    std::function<void()> onEndedClose_;

    void finishPassword(bool submit);
    void showEndedPromptImpl(const std::wstring& reason, bool canRestart,
                             std::function<void()> onRestart, std::function<void()> onClose);

    struct CompiledHighlight {
        std::wregex re;
        uint32_t fg = 0xFFFFFF;
        uint32_t bg = 0;
        bool hasBg = false;
        bool underline = false;
    };
    std::vector<CompiledHighlight> highlights_;
    std::unordered_map<std::wstring, std::vector<HlColStyle>> hlCache_;

    Impl();
    ~Impl();

    bool initGhostty();
    void freeGhostty();
    void applyGhosttyTheme();
    void applyScrollbackLimit();

    bool createWindow(HWND parent, HWND notify, int sid);
    void destroyWindow();
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void feed(const std::string& data);
    void sniffOsc(const std::string& data);
    void recalcSize();
    void resetTerminal();
    void clearScrollback();
    void selectAll();

    // Rendering / fonts (terminal_render.inc)
    bool ensureRenderTarget();
    void discardRenderTarget();
    void loadFonts();
    void deleteFonts();
    void clearGlyphLayouts();
    IDWriteTextLayout* getGlyphLayout(wchar_t ch, IDWriteTextFormat* fmt);
    static int cpToWide(uint32_t cp, wchar_t* out);
    void drawComposition(const RECT& rc);
    void paint(const RECT& rc);

    // Helpers
    void invalidateAll();
    void updateScrollbar();
    void jumpToBottom();
    void scrollByDelta(int delta);
    void sendBytes(const std::string& bytes);
    bool isMouseTracking() const;
    bool isAlternateScreen() const;
    bool isFocusEventEnabled() const;
    bool hasSelection() const;
    uint8_t kittyKeyboardFlags() const;
    bool sendGhosttyKey(gvt::Key key, uint16_t mods, uint32_t unshiftedCp, const std::string& utf8, int action);
    bool sendGhosttyMouse(int action, int button, int x, int y, bool anyPressed);
    void updateSelectionGesture(int phase, int x, int y);
    void shiftSelectionRows(int delta);
    bool isImeComposing();
    void updateImePos();
    void copySelectionToClipboard();
    void pasteFromClipboard();
    void showContextMenu(int screenX, int screenY);
    bool findText(const std::wstring& text, bool findNext, bool backward = false);
    void showFindBar();
    void hideFindBar();
    void layoutFindBar();
    bool startLogging(const std::wstring& path);
    void stopLogging();
    void logFeed(const std::string& data);
    void flushLogLine();

    static LRESULT CALLBACK FindEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR ref);
    static void OnWritePty(intptr_t terminal, intptr_t userdata, const uint8_t* data, size_t len);
    static void OnBell(intptr_t terminal, intptr_t userdata);
    static uint8_t OnSizeQuery(intptr_t terminal, intptr_t userdata, gvt::SizeReport* out);
    static uint8_t OnDeviceAttributes(intptr_t terminal, intptr_t userdata, gvt::DeviceAttributes* out);
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

// ===========================================================================
// Terminal public wrapper
// ===========================================================================
Terminal::Terminal() : impl_(std::make_unique<Impl>()) {}
Terminal::~Terminal() { if (impl_) impl_->destroyWindow(); }

bool Terminal::create(HWND parent, HWND notify, int sessionId) {
    return impl_->createWindow(parent, notify, sessionId);
}
void Terminal::destroy() { impl_->destroyWindow(); }
HWND Terminal::hwnd() const { return impl_->hwnd_; }
void Terminal::setCallbacks(std::function<void(const std::string&)> onSend,
                            std::function<void(int, int)> onResize,
                            std::function<void(const std::wstring&)> onTitle) {
    impl_->onSend_ = std::move(onSend);
    impl_->onResize_ = std::move(onResize);
    impl_->onTitle_ = std::move(onTitle);
}
void Terminal::feed(const std::string& data) { impl_->feed(data); }
void Terminal::beginPasswordPrompt(const std::wstring& prompt,
                                   std::function<void(const std::string&)> onSubmit,
                                   std::function<void()> onCancel) {
    if (!impl_) return;
    impl_->passwordMode_ = true;
    impl_->passwordBuf_.clear();
    impl_->onPasswordSubmit_ = std::move(onSubmit);
    impl_->onPasswordCancel_ = std::move(onCancel);
    impl_->feed(WideToUtf8(prompt));
    if (impl_->hwnd_) SetFocus(impl_->hwnd_);
}

void Terminal::cancelPasswordPrompt() {
    if (impl_) impl_->finishPassword(false);
}

bool Terminal::isPasswordPromptActive() const {
    return impl_ && impl_->passwordMode_;
}

void Terminal::showEndedPrompt(const std::wstring& reason, bool canRestart,
                               std::function<void()> onRestart, std::function<void()> onClose) {
    if (impl_) impl_->showEndedPromptImpl(reason, canRestart, std::move(onRestart), std::move(onClose));
}

void Terminal::clearEndedState() {
    if (!impl_) return;
    impl_->ended_ = false;
    impl_->endedCanRestart_ = false;
    impl_->onEndedRestart_ = nullptr;
    impl_->onEndedClose_ = nullptr;
}

void Terminal::appendSystem(const std::wstring& text) {
    if (text.empty()) return;
    impl_->feed("\x1b[0m\x1b[38;2;255;184;108m" + WideToUtf8(text) + "\x1b[0m\r\n");
}
void Terminal::setConnected(bool connected) { impl_->connected_ = connected; }
void Terminal::applyConfig(const AppConfig& cfg) {
    impl_->fontName_ = cfg.fontName;
    impl_->fontHeight_ = cfg.fontHeight;
    impl_->scrollbackMax_ = std::max(100, cfg.scrollback);
    impl_->copyOnSelect_ = cfg.copyOnSelect;
    impl_->rightClickPaste_ = cfg.rightClickPaste;
    impl_->confirmMultiLinePaste_ = cfg.confirmMultiLinePaste;
    impl_->logMaxMB_ = std::max(1, cfg.logMaxMB);
    impl_->highlights_.clear();
    impl_->hlCache_.clear();
    if (cfg.highlightEnabled) {
        std::vector<HighlightRule> effective = HighlightSyntaxRules(cfg.highlightSyntax);
        effective.insert(effective.end(), cfg.highlightRules.begin(), cfg.highlightRules.end());
        for (const auto& r : effective) {
            if (r.pattern.empty()) continue;
            try {
                Terminal::Impl::CompiledHighlight h;
                auto flags = std::regex::ECMAScript;
                if (!r.caseSensitive) flags |= std::regex_constants::icase;
                h.re = std::wregex(r.pattern, flags);
                h.fg = r.fg;
                h.bg = r.bg;
                h.hasBg = r.hasBg;
                h.underline = r.underline;
                impl_->highlights_.push_back(std::move(h));
            } catch (const std::regex_error&) {
            }
        }
    }
    impl_->themeName_ = cfg.themeName;
    impl_->applyGhosttyTheme();
    impl_->applyScrollbackLimit();
    impl_->loadFonts();
    impl_->recalcSize();
    impl_->updateScrollbar();
    impl_->invalidateAll();
}
void Terminal::setBackspaceMode(int mode) { impl_->backspaceMode_ = (mode == 1) ? 1 : 0; }
void Terminal::setCwdCallback(std::function<void(const std::string&)> cb) { impl_->onCwd_ = std::move(cb); }
int Terminal::backspaceMode() const { return impl_->backspaceMode_; }
int Terminal::cols() const { return impl_->cols_; }
int Terminal::rows() const { return impl_->rows_; }
void Terminal::focusTerminal() { if (impl_->hwnd_) SetFocus(impl_->hwnd_); }
void Terminal::copySelection() { impl_->copySelectionToClipboard(); }
void Terminal::pasteClipboard() { impl_->pasteFromClipboard(); }
void Terminal::selectAll() { impl_->selectAll(); }
void Terminal::clearScrollback() { impl_->clearScrollback(); }
void Terminal::resetTerminal() { impl_->resetTerminal(); }
bool Terminal::findText(const std::wstring& text, bool findNext, bool backward) { return impl_->findText(text, findNext, backward); }
void Terminal::showFindBar() { impl_->showFindBar(); }
void Terminal::hideFindBar() { impl_->hideFindBar(); }
bool Terminal::startLogging(const std::wstring& path) { return impl_->startLogging(path); }
void Terminal::stopLogging() { impl_->stopLogging(); }
bool Terminal::isLogging() const { return impl_->logFile_ != nullptr; }

// ===========================================================================
// Ghostty VT lifecycle & callbacks
// ===========================================================================
void Terminal::Impl::OnWritePty(intptr_t, intptr_t userdata, const uint8_t* data, size_t len) {
    auto* self = reinterpret_cast<Impl*>(userdata);
    if (self && self->onSend_ && data && len > 0) {
        self->onSend_(std::string(reinterpret_cast<const char*>(data), len));
    }
}

void Terminal::Impl::OnBell(intptr_t, intptr_t) {
    // Visual/silent bell to avoid disruptive system beeps.
}

uint8_t Terminal::Impl::OnSizeQuery(intptr_t, intptr_t userdata, gvt::SizeReport* out) {
    auto* self = reinterpret_cast<Impl*>(userdata);
    if (!self || !out) return 0;
    out->rows = (uint16_t)std::max(1, self->rows_);
    out->columns = (uint16_t)std::max(1, self->cols_);
    out->cell_width = (uint32_t)std::max(1, self->cellW_);
    out->cell_height = (uint32_t)std::max(1, self->cellH_);
    return 1;
}

uint8_t Terminal::Impl::OnDeviceAttributes(intptr_t, intptr_t, gvt::DeviceAttributes* out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    out->conformance_level = 62; // VT220
    out->features[0] = 22;       // ANSI color
    out->feature_count = 1;
    out->device_type = 1;
    out->firmware_version = 10;
    return 1;
}

bool Terminal::Impl::initGhostty() {
    vt_ = &gvt::GetApi();
    if (!vt_->loaded) return false;
    if (vt_->terminal_new(0, &term_, (uint16_t)cols_, (uint16_t)rows_) != gvt::Success) return false;
    vt_->render_state_new(0, &renderState_);
    vt_->row_iterator_new(0, &rowIter_);
    vt_->row_cells_new(0, &rowCells_);
    vt_->key_encoder_new(0, &keyEnc_);
    vt_->key_event_new(0, &keyEv_);
    vt_->mouse_encoder_new(0, &mouseEnc_);
    vt_->mouse_event_new(0, &mouseEv_);
    vt_->selection_gesture_new(0, &selGesture_);
    vt_->gesture_event_new(0, &gestPress_, gvt::GestureEventPress);
    vt_->gesture_event_new(0, &gestDrag_, gvt::GestureEventDrag);
    vt_->gesture_event_new(0, &gestRelease_, gvt::GestureEventRelease);

    applyGhosttyTheme();
    applyScrollbackLimit();

    vt_->terminal_set(term_, gvt::TerminalOptUserdata, reinterpret_cast<const void*>(this));
    vt_->terminal_set(term_, gvt::TerminalOptWritePty, reinterpret_cast<const void*>(&OnWritePty));
    vt_->terminal_set(term_, gvt::TerminalOptBell, reinterpret_cast<const void*>(&OnBell));
    vt_->terminal_set(term_, gvt::TerminalOptSize, reinterpret_cast<const void*>(&OnSizeQuery));
    vt_->terminal_set(term_, gvt::TerminalOptDeviceAttributes, reinterpret_cast<const void*>(&OnDeviceAttributes));
    return true;
}

void Terminal::Impl::freeGhostty() {
    if (!vt_ || !vt_->loaded) return;
    if (search_) { vt_->search_free(search_); search_ = 0; }
    if (gestRelease_) { vt_->gesture_event_free(gestRelease_); gestRelease_ = 0; }
    if (gestDrag_) { vt_->gesture_event_free(gestDrag_); gestDrag_ = 0; }
    if (gestPress_) { vt_->gesture_event_free(gestPress_); gestPress_ = 0; }
    if (selGesture_) { vt_->selection_gesture_free(selGesture_, term_); selGesture_ = 0; }
    if (mouseEv_) { vt_->mouse_event_free(mouseEv_); mouseEv_ = 0; }
    if (mouseEnc_) { vt_->mouse_encoder_free(mouseEnc_); mouseEnc_ = 0; }
    if (keyEv_) { vt_->key_event_free(keyEv_); keyEv_ = 0; }
    if (keyEnc_) { vt_->key_encoder_free(keyEnc_); keyEnc_ = 0; }
    if (rowCells_) { vt_->row_cells_free(rowCells_); rowCells_ = 0; }
    if (rowIter_) { vt_->row_iterator_free(rowIter_); rowIter_ = 0; }
    if (renderState_) { vt_->render_state_free(renderState_); renderState_ = 0; }
    if (term_) { vt_->terminal_free(term_); term_ = 0; }
}

void Terminal::Impl::applyGhosttyTheme() {
    if (!term_ || !vt_) return;
    const TerminalTheme* theme = FindTheme(themeName_);
    uint32_t fgU = theme ? theme->fg : kDefFg;
    uint32_t bgU = theme ? theme->bg : kDefBg;
    uint32_t curU = theme ? theme->cursor : kDefFg;
    selBg_ = theme ? theme->selection : kSelBg;
    gvt::Rgb fg = gvt::Rgb::fromU32(fgU);
    gvt::Rgb bg = gvt::Rgb::fromU32(bgU);
    gvt::Rgb cur = gvt::Rgb::fromU32(curU);
    vt_->terminal_set(term_, gvt::TerminalOptColorForeground, &fg);
    vt_->terminal_set(term_, gvt::TerminalOptColorBackground, &bg);
    vt_->terminal_set(term_, gvt::TerminalOptColorCursor, &cur);
    gvt::Rgb palette[256];
    vt_->color_palette_default(palette);
    if (theme) {
        for (int i = 0; i < 16; ++i) palette[i] = gvt::Rgb::fromU32(theme->palette[i]);
    }
    vt_->terminal_set(term_, gvt::TerminalOptColorPalette, palette);
    invalidateAll();
}

void Terminal::Impl::applyScrollbackLimit() {
    if (!term_ || !vt_) return;
    size_t unlimited = ~size_t(0);
    size_t lines = (size_t)std::max(100, scrollbackMax_);
    vt_->terminal_set(term_, gvt::TerminalOptScrollbackMaxBytes, &unlimited);
    vt_->terminal_set(term_, gvt::TerminalOptScrollbackMaxLines, &lines);
}

// ===========================================================================
// Impl construction / window
// ===========================================================================
Terminal::Impl::Impl() {}

Terminal::Impl::~Impl() {
    freeGhostty();
    discardRenderTarget();
    deleteFonts();
}

bool Terminal::Impl::createWindow(HWND parent, HWND notify, int sid) {
    parent_ = parent;
    notify_ = notify;
    sid_ = sid;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = StaticWndProc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kTermClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    hwnd_ = CreateWindowExW(0, kTermClass, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP,
                            0, 0, 640, 400, parent, nullptr, g_hInst, this);
    if (!hwnd_) return false;

    findEdit_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                0, 0, 160, 24, hwnd_, (HMENU)(INT_PTR)30001, g_hInst, nullptr);
    findPrev_ = CreateWindowExW(0, L"BUTTON", L"▲", WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP,
                                0, 0, 24, 24, hwnd_, (HMENU)(INT_PTR)30002, g_hInst, nullptr);
    findNext_ = CreateWindowExW(0, L"BUTTON", L"▼", WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP,
                                0, 0, 24, 24, hwnd_, (HMENU)(INT_PTR)30003, g_hInst, nullptr);
    findClose_ = CreateWindowExW(0, L"BUTTON", L"×", WS_CHILD | BS_PUSHBUTTON | WS_TABSTOP,
                                0, 0, 24, 24, hwnd_, (HMENU)(INT_PTR)30004, g_hInst, nullptr);
    findCount_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                0, 0, 56, 24, hwnd_, (HMENU)(INT_PTR)30005, g_hInst, nullptr);
    if (findEdit_) SetWindowSubclass(findEdit_, FindEditSubclass, 10, (DWORD_PTR)this);
    cols_ = 80;
    rows_ = 24;
    dpi_ = GetWindowDpiSafe(hwnd_);
    loadFonts();
    if (!initGhostty()) {
        MessageBoxW(hwnd_, L"Failed to initialize the terminal runtime. The KubaTerm executable may be damaged or blocked by security software.",
                    L"KubaTerm", MB_OK | MB_ICONERROR);
    }
    SetTimer(hwnd_, 1, 500, nullptr);
    ImmAssociateContextEx(hwnd_, nullptr, IACE_DEFAULT);
    return true;
}

void Terminal::Impl::destroyWindow() {
    stopLogging();
    if (hwnd_) {
        KillTimer(hwnd_, 1);
        KillTimer(hwnd_, 2);
        renderTimerActive_ = false;
        discardRenderTarget();
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    freeGhostty();
    deleteFonts();
}

LRESULT CALLBACK Terminal::Impl::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Impl* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lParam;
        self = (Impl*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        if (self) self->hwnd_ = hwnd;
    } else {
        self = (Impl*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self) return self->handleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ===========================================================================
// Feed / Resize / Scroll / Title
// ===========================================================================
void Terminal::Impl::sniffOsc(const std::string& data) {
    auto finish = [&]() {
        if ((oscBuf_.rfind("0;", 0) == 0 || oscBuf_.rfind("2;", 0) == 0) && onTitle_) {
            onTitle_(Utf8ToWide(oscBuf_.substr(2)));
        } else if (oscBuf_.rfind("7;", 0) == 0 && onCwd_) {
            std::string rest = oscBuf_.substr(2);
            if (rest.rfind("file://", 0) == 0) {
                rest = rest.substr(7);
                size_t slash = rest.find('/');
                if (slash != std::string::npos) {
                    std::string path = rest.substr(slash);
                    std::string dec;
                    for (size_t i = 0; i < path.size(); ++i) {
                        if (path[i] == '%' && i + 2 < path.size()) {
                            auto hv = [](char c) -> int {
                                if (c >= '0' && c <= '9') return c - '0';
                                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                                return -1;
                            };
                            int a = hv(path[i + 1]), b = hv(path[i + 2]);
                            if (a >= 0 && b >= 0) {
                                dec.push_back((char)((a << 4) | b));
                                i += 2;
                                continue;
                            }
                        }
                        dec.push_back(path[i]);
                    }
                    if (!dec.empty()) onCwd_(dec);
                }
            }
        }
        oscBuf_.clear();
        oscState_ = 0;
    };
    for (unsigned char b : data) {
        if (oscState_ == 0) {
            if (b == 0x1B) oscState_ = 1;
        } else if (oscState_ == 1) {
            if (b == ']') { oscState_ = 2; oscBuf_.clear(); }
            else oscState_ = 0;
        } else if (oscState_ == 2) {
            if (b == 0x07) {
                finish();
            } else if (b == 0x1B) {
                oscState_ = 3;
            } else if (oscBuf_.size() < 2048) {
                oscBuf_.push_back((char)b);
            }
        } else if (oscState_ == 3) {
            if (b == '\\') finish();
            else { oscBuf_.clear(); oscState_ = 0; }
        }
    }
}

void Terminal::Impl::feed(const std::string& data) {
    if (data.empty() || !term_ || !vt_) return;
    if (logFile_) logFeed(data);
    sniffOsc(data);
    vt_->terminal_vt_write(term_, reinterpret_cast<const uint8_t*>(data.data()), data.size());
    scrollbarDirty_ = true;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Terminal::Impl::recalcSize() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rt_ && rc.right > 0 && rc.bottom > 0) {
        rt_->Resize(D2D1::SizeU((UINT)(rc.right - rc.left), (UINT)(rc.bottom - rc.top)));
    }
    int w = std::max(1, (int)(rc.right - rc.left) - padX_ * 2);
    int h = std::max(1, (int)(rc.bottom - rc.top) - padY_ * 2);
    int nc = std::max(10, w / std::max(1, cellW_));
    int nr = std::max(3, h / std::max(1, cellH_));
    bool gridChanged = (nc != cols_ || nr != rows_);
    cols_ = nc;
    rows_ = nr;
    if (term_ && vt_) {
        vt_->terminal_resize(term_, (uint16_t)cols_, (uint16_t)rows_,
                             (uint32_t)std::max(1, cellW_), (uint32_t)std::max(1, cellH_));
    }
    if (gridChanged && onResize_) onResize_(cols_, rows_);
    updateScrollbar();
    invalidateAll();
}

void Terminal::Impl::resetTerminal() {
    if (!term_ || !vt_) return;
    passwordMode_ = false;
    passwordBuf_.clear();
    onPasswordSubmit_ = nullptr;
    onPasswordCancel_ = nullptr;
    ended_ = false;
    endedCanRestart_ = false;
    onEndedRestart_ = nullptr;
    onEndedClose_ = nullptr;
    static const uint8_t ris[] = {0x1B, 'c'};
    vt_->terminal_vt_write(term_, ris, sizeof(ris));
    vt_->terminal_set(term_, gvt::TerminalOptSelection, nullptr);
    updateScrollbar();
    invalidateAll();
}

void Terminal::Impl::clearScrollback() {
    if (!term_ || !vt_) return;
    static const uint8_t seq[] = {0x1B, '[', '3', 'J'};
    vt_->terminal_vt_write(term_, seq, sizeof(seq));
    vt_->terminal_set(term_, gvt::TerminalOptSelection, nullptr);
    jumpToBottom();
    updateScrollbar();
    invalidateAll();
}

void Terminal::Impl::selectAll() {
    if (!term_ || !vt_) return;
    gvt::Scrollbar bar{};
    if (vt_->terminal_get(term_, gvt::TerminalDataScrollbar, &bar) != gvt::Success || bar.total == 0) return;
    gvt::Point pStart{};
    pStart.tag = gvt::PointTagScreen;
    pStart.x = 0;
    pStart.y = 0;
    gvt::Point pEnd{};
    pEnd.tag = gvt::PointTagScreen;
    pEnd.x = (uint16_t)std::max(0, cols_ - 1);
    pEnd.y = (uint32_t)(bar.total - 1);
    gvt::Selection sel{};
    if (vt_->terminal_grid_ref(term_, pStart, &sel.start) == gvt::Success &&
        vt_->terminal_grid_ref(term_, pEnd, &sel.end) == gvt::Success) {
        sel.rectangle = 0;
        vt_->terminal_set(term_, gvt::TerminalOptSelection, &sel);
        invalidateAll();
    }
}

void Terminal::Impl::invalidateAll() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Terminal::Impl::updateScrollbar() {
    if (!hwnd_ || !term_ || !vt_) return;
    gvt::Scrollbar bar{};
    if (vt_->terminal_get(term_, gvt::TerminalDataScrollbar, &bar) != gvt::Success) return;
    int total = (int)std::min<uint64_t>(bar.total, (uint64_t)INT_MAX - 1);
    int page = (int)std::max<uint64_t>(1, std::min<uint64_t>(bar.length, (uint64_t)INT_MAX));
    int pos = (int)std::min<uint64_t>(bar.offset, (uint64_t)std::max(0, total - page));
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = std::max(total - 1, page - 1);
    si.nPage = (UINT)page;
    si.nPos = pos;
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);
}

void Terminal::Impl::jumpToBottom() {
    if (!term_ || !vt_) return;
    gvt::ScrollViewport sv{};
    sv.tag = gvt::ScrollViewportBottom;
    vt_->terminal_scroll_viewport(term_, sv);
}

void Terminal::Impl::scrollByDelta(int delta) {
    if (!term_ || !vt_) return;
    gvt::ScrollViewport sv{};
    sv.tag = gvt::ScrollViewportDelta;
    sv.delta = (intptr_t)delta;
    vt_->terminal_scroll_viewport(term_, sv);
    updateScrollbar();
    invalidateAll();
}

void Terminal::Impl::sendBytes(const std::string& bytes) {
    if (bytes.empty()) return;
    jumpToBottom();
    updateScrollbar();
    cursorOn_ = true;
    if (onSend_) onSend_(bytes);
    invalidateAll();
}

bool Terminal::Impl::isMouseTracking() const {
    if (!term_ || !vt_) return false;
    uint8_t tracking = 0;
    return vt_->terminal_get(term_, gvt::TerminalDataMouseTracking, &tracking) == gvt::Success && tracking != 0;
}

bool Terminal::Impl::isAlternateScreen() const {
    if (!term_ || !vt_) return false;
    int screen = 0;
    return vt_->terminal_get(term_, gvt::TerminalDataActiveScreen, &screen) == gvt::Success &&
           screen == gvt::ScreenAlternate;
}

bool Terminal::Impl::isFocusEventEnabled() const {
    if (!term_ || !vt_) return false;
    gvt::ModeConfig mc{gvt::ModeFocusEvent, 0};
    return vt_->terminal_get(term_, gvt::TerminalDataMode, &mc) == gvt::Success && mc.value != 0;
}

bool Terminal::Impl::hasSelection() const {
    if (!term_ || !vt_) return false;
    gvt::Selection sel{};
    return vt_->terminal_get(term_, gvt::TerminalDataSelection, &sel) == gvt::Success;
}

uint8_t Terminal::Impl::kittyKeyboardFlags() const {
    if (!term_ || !vt_) return 0;
    uint8_t flags = 0;
    if (vt_->terminal_get(term_, gvt::TerminalDataKittyKeyboardFlags, &flags) != gvt::Success) return 0;
    return flags;
}

bool Terminal::Impl::sendGhosttyKey(gvt::Key key, uint16_t mods, uint32_t unshiftedCp,
                                    const std::string& utf8, int action) {
    if (!term_ || !vt_ || !keyEnc_ || !keyEv_) return false;
    uint8_t buf[128];
    size_t written = 0;
    vt_->key_encoder_set_from_terminal(keyEnc_, term_);
    vt_->key_event_set_action(keyEv_, action);
    vt_->key_event_set_key(keyEv_, (int)key);
    vt_->key_event_set_mods(keyEv_, mods);
    vt_->key_event_set_unshifted_codepoint(keyEv_, unshiftedCp);
    gvt::NativeString ns{
        utf8.empty() ? nullptr : reinterpret_cast<const uint8_t*>(utf8.data()),
        utf8.size()
    };
    vt_->key_event_set_utf8(keyEv_, ns);
    int rc = vt_->key_encoder_encode(keyEnc_, keyEv_, buf, sizeof(buf), &written);
    gvt::NativeString emptyNs{nullptr, 0};
    vt_->key_event_set_utf8(keyEv_, emptyNs);
    if (rc != gvt::Success || written == 0) return false;
    if (action != gvt::KeyActionRelease) jumpToBottom();
    if (onSend_) onSend_(std::string(reinterpret_cast<const char*>(buf), written));
    cursorOn_ = true;
    invalidateAll();
    return true;
}

bool Terminal::Impl::sendGhosttyMouse(int action, int button, int x, int y, bool anyPressed) {
    if (!term_ || !vt_ || !mouseEnc_ || !mouseEv_) return false;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    gvt::MouseEncoderSize sz{};
    sz.size = sizeof(sz);
    sz.screen_width = (uint32_t)std::max(1L, rc.right - rc.left);
    sz.screen_height = (uint32_t)std::max(1L, rc.bottom - rc.top);
    sz.cell_width = (uint32_t)std::max(1, cellW_);
    sz.cell_height = (uint32_t)std::max(1, cellH_);
    sz.padding_left = (uint32_t)padX_;
    sz.padding_top = (uint32_t)padY_;
    sz.padding_right = (uint32_t)padX_;
    sz.padding_bottom = (uint32_t)padY_;
    uint8_t pressed = anyPressed ? 1 : 0;

    vt_->mouse_encoder_set_from_terminal(mouseEnc_, term_);
    vt_->mouse_encoder_set(mouseEnc_, gvt::MouseEncoderOptSize, &sz);
    vt_->mouse_encoder_set(mouseEnc_, gvt::MouseEncoderOptAnyButtonPressed, &pressed);
    vt_->mouse_event_set_action(mouseEv_, action);
    if (button == gvt::MouseButtonNone) vt_->mouse_event_clear_button(mouseEv_);
    else vt_->mouse_event_set_button(mouseEv_, button);
    vt_->mouse_event_set_mods(mouseEv_, CurrentMods());
    vt_->mouse_event_set_position(mouseEv_, gvt::MousePosition{(float)x, (float)y});

    uint8_t buf[128];
    size_t written = 0;
    if (vt_->mouse_encoder_encode(mouseEnc_, mouseEv_, buf, sizeof(buf), &written) == gvt::Success && written > 0) {
        if (onSend_) onSend_(std::string(reinterpret_cast<const char*>(buf), written));
        return true;
    }
    return false;
}

void Terminal::Impl::updateSelectionGesture(int phase, int x, int y) {
    if (!term_ || !vt_ || !selGesture_) return;
    intptr_t ev = (phase == gvt::GestureEventPress) ? gestPress_
                : (phase == gvt::GestureEventDrag)  ? gestDrag_
                                                    : gestRelease_;
    if (phase != gvt::GestureEventRelease) {
        int col = std::max(0, std::min(cols_ - 1, (x - padX_) / std::max(1, cellW_)));
        int row = std::max(0, std::min(rows_ - 1, (y - padY_) / std::max(1, cellH_)));
        gvt::Point pt{};
        pt.tag = gvt::PointTagViewport;
        pt.x = (uint16_t)col;
        pt.y = (uint32_t)row;
        gvt::GridRef ref{};
        if (vt_->terminal_grid_ref(term_, pt, &ref) != gvt::Success) return;
        gvt::SurfacePosition pos{(double)x, (double)y};
        vt_->gesture_event_set(ev, gvt::GestureOptRef, &ref);
        vt_->gesture_event_set(ev, gvt::GestureOptPosition, &pos);
    }
    if (phase == gvt::GestureEventPress) {
        double dist = 8.0;
        uint64_t interval = 500000000ULL;
        uint64_t nowNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                             std::chrono::steady_clock::now().time_since_epoch()).count();
        vt_->gesture_event_set(ev, gvt::GestureOptRepeatDistance, &dist);
        vt_->gesture_event_set(ev, gvt::GestureOptRepeatIntervalNs, &interval);
        vt_->gesture_event_set(ev, gvt::GestureOptTimeNs, &nowNs);
    }
    if (phase == gvt::GestureEventDrag) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        gvt::GestureGeometry geo{};
        geo.columns = (uint32_t)std::max(1, cols_);
        geo.cell_width = (uint32_t)std::max(1, cellW_);
        geo.padding_left = (uint32_t)padX_;
        geo.screen_height = (uint32_t)std::max(1L, rc.bottom - rc.top);
        vt_->gesture_event_set(ev, gvt::GestureOptGeometry, &geo);
    }

    gvt::Selection sel{};
    int rc = vt_->selection_gesture_event(selGesture_, term_, ev, &sel);
    if (rc == gvt::Success) {
        vt_->terminal_set(term_, gvt::TerminalOptSelection, &sel);
    } else if (phase == gvt::GestureEventPress) {
        vt_->terminal_set(term_, gvt::TerminalOptSelection, nullptr);
    }
    invalidateAll();
}

// ===========================================================================
// IME / Clipboard / Search / Context Menu
// ===========================================================================
void Terminal::Impl::shiftSelectionRows(int delta) {
    if (!term_ || !vt_ || delta == 0) return;
    gvt::Selection sel{};
    if (vt_->terminal_get(term_, gvt::TerminalDataSelection, &sel) != gvt::Success) return;
    int rows = std::max(1, rows_);
    int sy = (int)sel.start.y + delta;
    int ey = (int)sel.end.y + delta;
    if (sy >= rows && ey >= rows) {
        vt_->terminal_set(term_, gvt::TerminalOptSelection, nullptr);
        invalidateAll();
        return;
    }
    sel.start.y = (uint16_t)std::max(0, std::min(rows - 1, sy));
    sel.end.y = (uint16_t)std::max(0, std::min(rows - 1, ey));
    vt_->terminal_set(term_, gvt::TerminalOptSelection, &sel);
    invalidateAll();
}

bool Terminal::Impl::isImeComposing() {
    if (imeComposing_ || !imeComp_.empty()) return true;
    if (!hwnd_) return false;
    HIMC h = ImmGetContext(hwnd_);
    if (!h) return false;
    LONG len = ImmGetCompositionStringW(h, GCS_COMPSTR, nullptr, 0);
    ImmReleaseContext(hwnd_, h);
    return len > 0;
}

void Terminal::Impl::updateImePos() {
    if (!hwnd_) return;
    HIMC h = ImmGetContext(hwnd_);
    if (!h) return;
    int col = std::min(std::max(curX_, 0), std::max(0, cols_ - 1));
    int row = std::min(std::max(curY_, 0), std::max(0, rows_ - 1));
    COMPOSITIONFORM cf{};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos.x = padX_ + col * cellW_;
    cf.ptCurrentPos.y = padY_ + row * cellH_;
    ImmSetCompositionWindow(h, &cf);
    LOGFONTW lf = primaryLf_;
    ImmSetCompositionFontW(h, &lf);
    ImmReleaseContext(hwnd_, h);
}

void Terminal::Impl::copySelectionToClipboard() {
    if (!term_ || !vt_) return;
    gvt::Selection sel{};
    if (vt_->terminal_get(term_, gvt::TerminalDataSelection, &sel) != gvt::Success) return;
    intptr_t fmt = 0;
    if (vt_->formatter_terminal_new(0, &fmt, term_) != gvt::Success || !fmt) return;
    int emit = gvt::FormatterFormatPlain;
    uint8_t yes = 1;
    vt_->formatter_set(fmt, gvt::FormatterOptEmit, &emit);
    vt_->formatter_set(fmt, gvt::FormatterOptUnwrap, &yes);
    vt_->formatter_set(fmt, gvt::FormatterOptTrim, &yes);
    vt_->formatter_set(fmt, gvt::FormatterOptSelection, &sel);
    uint8_t* out = nullptr;
    size_t len = 0;
    std::string utf8;
    if (vt_->formatter_format_alloc(fmt, 0, &out, &len) == gvt::Success && out) {
        utf8.assign(reinterpret_cast<const char*>(out), len);
        vt_->free_mem(0, out, len);
    }
    vt_->formatter_free(fmt);
    if (utf8.empty()) return;

    // Normalize LF -> CRLF for Windows clipboard
    std::string crlf;
    crlf.reserve(utf8.size() + 32);
    for (size_t i = 0; i < utf8.size(); ++i) {
        if (utf8[i] == '\n' && (i == 0 || utf8[i - 1] != '\r')) crlf += "\r\n";
        else crlf.push_back(utf8[i]);
    }
    std::wstring wide = Utf8ToWide(crlf);
    if (wide.empty()) return;
    if (OpenClipboard(hwnd_)) {
        EmptyClipboard();
        size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hMem) {
            void* p = GlobalLock(hMem);
            if (p) {
                memcpy(p, wide.c_str(), bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            } else {
                GlobalFree(hMem);
            }
        }
        CloseClipboard();
    }
}

void Terminal::Impl::pasteFromClipboard() {
    if (!hwnd_ || !term_ || !vt_) return;
    std::wstring text;
    if (OpenClipboard(hwnd_)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h) {
            const wchar_t* p = (const wchar_t*)GlobalLock(h);
            if (p) {
                text = p;
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
    }
    if (text.empty()) return;
    if (confirmMultiLinePaste_ && (text.find(L'\n') != std::wstring::npos || text.find(L'\r') != std::wstring::npos)) {
        if (MessageBoxW(hwnd_, Tr(L"剪贴板内容包含多行，是否仍然粘贴？", L"The clipboard contains multiple lines. Paste anyway?"),
                        L"KubaTerm", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    std::string utf8 = WideToUtf8(text);
    gvt::ModeConfig mc{gvt::ModeBracketedPaste, 0};
    vt_->terminal_get(term_, gvt::TerminalDataMode, &mc);
    std::vector<uint8_t> encoded(utf8.size() * 2 + 64);
    size_t written = 0;
    if (vt_->paste_encode(reinterpret_cast<const uint8_t*>(utf8.data()), utf8.size(),
                          mc.value != 0 ? 1 : 0, encoded.data(), encoded.size(), &written) == gvt::Success &&
        written > 0) {
        sendBytes(std::string(reinterpret_cast<const char*>(encoded.data()), written));
    }
}

bool Terminal::Impl::findText(const std::wstring& text, bool findNext, bool backward) {
    if (!term_ || !vt_) return false;
    std::string needle = WideToUtf8(text);
    if (!search_) {
        if (vt_->search_new(0, &search_, term_) != gvt::Success) return false;
    }
    if (needle.empty()) {
        vt_->search_set(search_, gvt::SearchOptNeedle, nullptr);
        vt_->terminal_set(term_, gvt::TerminalOptSelection, nullptr);
        searchNeedle_.clear();
        invalidateAll();
        return false;
    }
    if (!findNext || searchNeedle_ != needle) {
        searchNeedle_ = needle;
        gvt::NativeString ns{reinterpret_cast<const uint8_t*>(needle.data()), needle.size()};
        vt_->search_set(search_, gvt::SearchOptNeedle, &ns);
    }
    vt_->search_run(search_);
    gvt::Selection match{};
    int selRc = backward ? vt_->search_select_prev(search_) : vt_->search_select_next(search_);
    bool ok = (selRc == gvt::Success &&
               vt_->search_get(search_, gvt::SearchDataSelectedMatch, &match) == gvt::Success);
    size_t totalMatches = 0, selIndex = 0;
    if (vt_->search_get(search_, gvt::SearchDataTotalMatches, &totalMatches) == gvt::Success && totalMatches > 0) {
        if (vt_->search_get(search_, gvt::SearchDataSelectedIndex, &selIndex) == gvt::Success)
            findStatus_ = std::to_wstring(selIndex + 1) + L"/" + std::to_wstring(totalMatches);
        else
            findStatus_ = L"/" + std::to_wstring(totalMatches);
    } else {
        findStatus_ = L"0/0";
    }
    if (findCount_) SetWindowTextW(findCount_, findStatus_.c_str());
    vt_->terminal_set(term_, gvt::TerminalOptSelection, ok ? &match : nullptr);
    updateScrollbar();
    invalidateAll();
    return ok;
}


LRESULT CALLBACK Terminal::Impl::FindEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<Impl*>(ref);
    if (self && msg == WM_KEYDOWN && wParam == VK_RETURN) {
        wchar_t buf[512];
        buf[0] = 0;
        GetWindowTextW(hwnd, buf, 512);
        std::wstring q = buf;
        if (!q.empty()) {
            bool backward = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (!self->findText(q, true, backward)) MessageBeep(MB_OK);
        }
        return 0;
    }
    if (self && msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        self->hideFindBar();
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, FindEditSubclass, 10);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void Terminal::Impl::layoutFindBar() {
    if (!hwnd_ || !findEdit_ || !findVisible_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = std::min(460, std::max(240, (int)rc.right - 24));
    int h = 26;
    int x = rc.right - w - 10;
    int y = 6;
    int bw = 26;
    int countW = 56;
    int editW = std::max(60, w - 3 * bw - 8 - countW);
    MoveWindow(findEdit_, x, y, editW, h, TRUE);
    int bx = x + editW + 4;
    if (findCount_) { MoveWindow(findCount_, bx, y, countW, h, TRUE); bx += countW; }
    MoveWindow(findPrev_, bx, y, bw, h, TRUE); bx += bw;
    MoveWindow(findNext_, bx, y, bw, h, TRUE); bx += bw;
    MoveWindow(findClose_, bx, y, bw, h, TRUE);
}

void Terminal::Impl::showFindBar() {
    if (!findEdit_) return;
    findVisible_ = true;
    layoutFindBar();
    std::wstring q = searchNeedle_.empty() ? L"" : Utf8ToWide(searchNeedle_);
    SetWindowTextW(findEdit_, q.c_str());
    SendMessageW(findEdit_, EM_SETSEL, 0, -1);
    ShowWindow(findEdit_, SW_SHOW);
    ShowWindow(findPrev_, SW_SHOW);
    ShowWindow(findNext_, SW_SHOW);
    ShowWindow(findClose_, SW_SHOW);
    if (findCount_) { SetWindowTextW(findCount_, findStatus_.c_str()); ShowWindow(findCount_, SW_SHOW); }
    SetFocus(findEdit_);
}

void Terminal::Impl::hideFindBar() {
    if (!findEdit_) return;
    findVisible_ = false;
    ShowWindow(findEdit_, SW_HIDE);
    ShowWindow(findPrev_, SW_HIDE);
    ShowWindow(findNext_, SW_HIDE);
    ShowWindow(findClose_, SW_HIDE);
    if (findCount_) ShowWindow(findCount_, SW_HIDE);
    if (hwnd_) SetFocus(hwnd_);
    invalidateAll();
}

bool Terminal::Impl::startLogging(const std::wstring& path) {
    stopLogging();
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        uint64_t sz = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        if (sz >= (uint64_t)std::max(1, logMaxMB_) * 1024ULL * 1024ULL) {
            std::wstring rotated = path + L".1";
            MoveFileExW(path.c_str(), rotated.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }
    if (_wfopen_s(&logFile_, path.c_str(), L"ab") != 0 || !logFile_) return false;
    logEscState_ = 0;
    logLine_.clear();
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char hdr[160];
    sprintf(hdr, "=== KubaTerm terminal log %04d-%02d-%02d %02d:%02d:%02d ===\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    fwrite(hdr, 1, strlen(hdr), logFile_);
    fflush(logFile_);
    return true;
}

void Terminal::Impl::stopLogging() {
    if (!logFile_) return;
    flushLogLine();
    fclose(logFile_);
    logFile_ = nullptr;
    logEscState_ = 0;
    logLine_.clear();
}

void Terminal::Impl::flushLogLine() {
    if (!logFile_) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char ts[64];
    sprintf(ts, "[%04d-%02d-%02d %02d:%02d:%02d] ",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    fwrite(ts, 1, strlen(ts), logFile_);
    if (!logLine_.empty()) fwrite(logLine_.data(), 1, logLine_.size(), logFile_);
    fputc('\n', logFile_);
    fflush(logFile_);
    logLine_.clear();
}

void Terminal::Impl::logFeed(const std::string& data) {
    if (!logFile_) return;
    for (unsigned char b : data) {
        if (logEscState_ == 0) {
            if (b == 0x1B) logEscState_ = 1;
            else if (b == 0x08) {
                while (!logLine_.empty() && ((unsigned char)logLine_.back() & 0xC0) == 0x80) logLine_.pop_back();
                if (!logLine_.empty()) logLine_.pop_back();
            } else if (b == 0x0A) {
                flushLogLine();
            } else if (b == 0x0D || b == 0x07) {
                // ignore CR and BEL
            } else if (b == '\t') {
                logLine_ += "    ";
            } else if (b >= 0x20 && b != 0x7F) {
                logLine_.push_back((char)b);
            }
        } else if (logEscState_ == 1) {
            if (b == '[') logEscState_ = 2;
            else if (b == ']') logEscState_ = 3;
            else if (b == 0x1B) logEscState_ = 1;
            else logEscState_ = 0;
        } else if (logEscState_ == 2) {
            if (b >= 0x40 && b <= 0x7E) logEscState_ = 0;
        } else if (logEscState_ == 3) {
            if (b == 0x07) logEscState_ = 0;
            else if (b == 0x1B) logEscState_ = 4;
        } else if (logEscState_ == 4) {
            logEscState_ = (b == '\\') ? 0 : 3;
        }
    }
}

void Terminal::Impl::showContextMenu(int screenX, int screenY) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING | (hasSelection() ? MF_ENABLED : MF_GRAYED), 1001, L"Copy\tCtrl+Shift+C");
    AppendMenuW(menu, MF_STRING, 1002, L"Paste\tCtrl+Shift+V");
    AppendMenuW(menu, MF_STRING, 1003, Tr(L"全选", L"Select All"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 1004, Tr(L"清除回滚缓冲", L"Clear Scrollback"));
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (cmd == 1001) copySelectionToClipboard();
    else if (cmd == 1002) pasteFromClipboard();
    else if (cmd == 1003) selectAll();
    else if (cmd == 1004) clearScrollback();
}
void Terminal::Impl::finishPassword(bool submit) {
    if (!passwordMode_) return;
    passwordMode_ = false;
    feed("\r\n");
    std::wstring value = passwordBuf_;
    passwordBuf_.clear();
    auto submitCb = onPasswordSubmit_;
    auto cancelCb = onPasswordCancel_;
    onPasswordSubmit_ = nullptr;
    onPasswordCancel_ = nullptr;
    if (submit) {
        if (submitCb) submitCb(WideToUtf8(value));
    } else {
        if (cancelCb) cancelCb();
    }
}

void Terminal::Impl::showEndedPromptImpl(const std::wstring& reason, bool canRestart,
                                         std::function<void()> onRestart, std::function<void()> onClose) {
    ended_ = true;
    endedCanRestart_ = canRestart;
    onEndedRestart_ = std::move(onRestart);
    onEndedClose_ = std::move(onClose);
    int width = std::max(32, std::min(100, cols_));
    std::wstring rule;
    for (int i = 0; i < width; ++i) rule += L'─';
    std::string b = "\x1b[?1049l\x1b[0m\x1b[?25h\r\n";
    if (!reason.empty())
        b += "\x1b[91m" + WideToUtf8(reason) + "\x1b[0m\r\n";
    b += "\r\n\x1b[90m" + WideToUtf8(rule) + "\x1b[0m\r\n\r\n";
    b += "\x1b[91m" + WideToUtf8(Tr(L"会话已停止", L"Session stopped")) + "\x1b[0m\r\n";
    b += "    - " + WideToUtf8(Tr(L"按 ", L"Press ")) + "\x1b[95m<Enter>\x1b[0m" +
         WideToUtf8(Tr(L" 关闭标签页", L" to close tab")) + "\r\n";
    if (canRestart)
        b += "    - " + WideToUtf8(Tr(L"按 ", L"Press ")) + "\x1b[95mR\x1b[0m" +
             WideToUtf8(Tr(L" 重新连接会话", L" to restart session")) + "\r\n";
    feed(b);
}


// ===========================================================================
// Message handling
// ===========================================================================
LRESULT Terminal::Impl::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE: {
            recalcSize();
            layoutFindBar();
            return 0;
        }
        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wParam);
            if (newDpi >= 96 && newDpi != dpi_) {
                dpi_ = newDpi;
                loadFonts();
                recalcSize();
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (rc.right > 0 && rc.bottom > 0) paint(rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == 30002 || id == 30003) {
                wchar_t buf[512];
                buf[0] = 0;
                if (findEdit_) GetWindowTextW(findEdit_, buf, 512);
                std::wstring q = buf;
                if (!q.empty() && !findText(q, true, id == 30002)) MessageBeep(MB_OK);
                return 0;
            }
            if (id == 30004) {
                hideFindBar();
                return 0;
            }
            break;
        }
        case WM_SETFOCUS: {
            focused_ = true;
            cursorOn_ = true;
            if (isFocusEventEnabled()) sendBytes("\x1b[I");
            InvalidateRect(hwnd, nullptr, FALSE);
            updateImePos();
            return 0;
        }
        case WM_KILLFOCUS: {
            focused_ = false;
            imeComposing_ = false;
            imeComp_.clear();
            mouseButtonDown_ = false;
            mouseButton_ = gvt::MouseButtonNone;
            selecting_ = false;
            if (GetCapture() == hwnd) ReleaseCapture();
            if (isFocusEventEnabled()) sendBytes("\x1b[O");
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
        case WM_TIMER: {
            if (wParam == 1) {
                if (curBlink_) cursorOn_ = !cursorOn_;
                if (focused_ && hwnd_) InvalidateRect(hwnd, nullptr, FALSE);
            } else if (wParam == 2) {
                KillTimer(hwnd, 2);
                renderTimerActive_ = false;
                if (scrollbarDirty_) {
                    scrollbarDirty_ = false;
                    updateScrollbar();
                }
                updateImePos();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_VSCROLL: {
            if (!term_ || !vt_) return 0;
            SCROLLINFO si{};
            si.cbSize = sizeof(si);
            si.fMask = SIF_ALL;
            GetScrollInfo(hwnd, SB_VERT, &si);
            gvt::ScrollViewport sv{};
            switch (LOWORD(wParam)) {
                case SB_LINEUP: scrollByDelta(-1); return 0;
                case SB_LINEDOWN: scrollByDelta(1); return 0;
                case SB_PAGEUP: scrollByDelta(-std::max(1, rows_)); return 0;
                case SB_PAGEDOWN: scrollByDelta(std::max(1, rows_)); return 0;
                case SB_TOP: sv.tag = gvt::ScrollViewportRow; sv.delta = 0; break;
                case SB_BOTTOM: sv.tag = gvt::ScrollViewportBottom; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    sv.tag = gvt::ScrollViewportRow;
                    sv.delta = (intptr_t)std::max(0, si.nTrackPos);
                    break;
                default: return 0;
            }
            vt_->terminal_scroll_viewport(term_, sv);
            updateScrollbar();
            invalidateAll();
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                if (notify_ && delta != 0) {
                    PostMessageW(notify_, WM_COMMAND,
                                 MAKEWPARAM(delta > 0 ? IDM_VIEW_FONT_INC : IDM_VIEW_FONT_DEC, 0), 0);
                }
                return 0;
            }
            int steps = delta / WHEEL_DELTA;
            if (steps == 0) steps = delta > 0 ? 1 : -1;
            int count = std::max(1, std::abs(steps));
            bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (isMouseTracking() && !shiftHeld) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                int btn = (delta > 0) ? gvt::MouseButtonWheelUp : gvt::MouseButtonWheelDown;
                for (int i = 0; i < count; ++i) {
                    sendGhosttyMouse(gvt::MouseActionPress, btn, pt.x, pt.y, mouseButtonDown_);
                }
                return 0;
            }
            if (isAlternateScreen() && !shiftHeld) {
                // Alternate-screen scroll emulation (vim/less/man without mouse=a): send Up/Down arrows
                gvt::Key arrow = (delta > 0) ? gvt::KeyArrowUp : gvt::KeyArrowDown;
                int lines = count * 3;
                // Scrolling backward (wheel up) moves content down; libghostty-vt only advances
                // selection refs on forward line scrolling, so shift them here to keep the
                // selected region attached to its lines while paging in less/vim.
                if (delta > 0 && hasSelection()) shiftSelectionRows(lines);
                for (int i = 0; i < lines; ++i) {
                    sendGhosttyKey(arrow, 0, 0, "", gvt::KeyActionPress);
                }
                return 0;
            }
            scrollByDelta(-steps * 3);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (isMouseTracking() && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                mouseButtonDown_ = true;
                mouseButton_ = gvt::MouseButtonLeft;
                sendGhosttyMouse(gvt::MouseActionPress, gvt::MouseButtonLeft, x, y, true);
                SetCapture(hwnd);
                return 0;
            }
            selecting_ = true;
            SetCapture(hwnd);
            updateSelectionGesture(gvt::GestureEventPress, x, y);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            SetFocus(hwnd);
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (isMouseTracking() && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                mouseButtonDown_ = true;
                mouseButton_ = gvt::MouseButtonLeft;
                sendGhosttyMouse(gvt::MouseActionPress, gvt::MouseButtonLeft, x, y, true);
                SetCapture(hwnd);
                return 0;
            }
            selecting_ = true;
            SetCapture(hwnd);
            updateSelectionGesture(gvt::GestureEventPress, x, y);
            return 0;
        }
        case WM_RBUTTONDOWN: {
            SetFocus(hwnd);
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (isMouseTracking() && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                mouseButtonDown_ = true;
                mouseButton_ = gvt::MouseButtonRight;
                sendGhosttyMouse(gvt::MouseActionPress, gvt::MouseButtonRight, x, y, true);
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            SetFocus(hwnd);
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (isMouseTracking() && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                mouseButtonDown_ = true;
                mouseButton_ = gvt::MouseButtonMiddle;
                sendGhosttyMouse(gvt::MouseActionPress, gvt::MouseButtonMiddle, x, y, true);
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (isMouseTracking() && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                sendGhosttyMouse(gvt::MouseActionMotion, mouseButton_, x, y, mouseButtonDown_);
                return 0;
            }
            if (selecting_) {
                updateSelectionGesture(gvt::GestureEventDrag, x, y);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (mouseButtonDown_ && mouseButton_ == gvt::MouseButtonLeft) {
                sendGhosttyMouse(gvt::MouseActionRelease, gvt::MouseButtonLeft, x, y, false);
                mouseButtonDown_ = false;
                mouseButton_ = gvt::MouseButtonNone;
                if (GetCapture() == hwnd) ReleaseCapture();
                return 0;
            }
            if (selecting_) {
                selecting_ = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                updateSelectionGesture(gvt::GestureEventRelease, x, y);
                if (copyOnSelect_ && hasSelection()) copySelectionToClipboard();
            }
            return 0;
        }
        case WM_MBUTTONUP: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (mouseButtonDown_ && mouseButton_ == gvt::MouseButtonMiddle) {
                sendGhosttyMouse(gvt::MouseActionRelease, gvt::MouseButtonMiddle, x, y, false);
                mouseButtonDown_ = false;
                mouseButton_ = gvt::MouseButtonNone;
                if (GetCapture() == hwnd) ReleaseCapture();
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (mouseButtonDown_ && mouseButton_ == gvt::MouseButtonRight) {
                sendGhosttyMouse(gvt::MouseActionRelease, gvt::MouseButtonRight, x, y, false);
                mouseButtonDown_ = false;
                mouseButton_ = gvt::MouseButtonNone;
                if (GetCapture() == hwnd) ReleaseCapture();
                return 0;
            }
            if (rightClickPaste_ && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                pasteFromClipboard();
            } else {
                POINT pt{x, y};
                ClientToScreen(hwnd, &pt);
                showContextMenu(pt.x, pt.y);
            }
            return 0;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                return TRUE;
            }
            break;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            if (passwordMode_) {
                if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
                    bool ctrlHeld = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    if (ctrlHeld && (wParam == 'V' || wParam == 'v')) {
                        if (OpenClipboard(hwnd)) {
                            HANDLE h = GetClipboardData(CF_UNICODETEXT);
                            if (h) {
                                const wchar_t* p = (const wchar_t*)GlobalLock(h);
                                if (p) {
                                    for (const wchar_t* q = p; *q; ++q) {
                                        if (*q == L'\r' || *q == L'\n') continue;
                                        passwordBuf_.push_back(*q);
                                        feed("*");
                                    }
                                    GlobalUnlock(h);
                                }
                            }
                            CloseClipboard();
                        }
                        return 0;
                    }
                    if (wParam == VK_RETURN) { finishPassword(true); return 0; }
                    if (wParam == VK_ESCAPE) { finishPassword(false); return 0; }
                    if (wParam == VK_BACK) {
                        if (!passwordBuf_.empty()) {
                            passwordBuf_.pop_back();
                            feed("\b \b");
                        }
                        return 0;
                    }
                    if (wParam == VK_PROCESSKEY) return 0;
                    return 0;
                }
                if ((msg == WM_KEYUP || msg == WM_SYSKEYUP)) return 0;
            }

            // Let Windows / IME process VK_PROCESSKEY and any key during active composition.
            if (wParam == VK_PROCESSKEY || isImeComposing()) {
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }

            uint16_t mods = CurrentMods();
            bool ctrl = (mods & gvt::ModControl) != 0;
            bool alt = (mods & gvt::ModAlt) != 0;
            bool shift = (mods & gvt::ModShift) != 0;

            if (ctrl && shift && (wParam == 'C' || wParam == 'c')) { copySelectionToClipboard(); return 0; }
            if (ctrl && shift && (wParam == 'V' || wParam == 'v')) { pasteFromClipboard(); return 0; }
            if (ctrl && wParam == VK_INSERT) { copySelectionToClipboard(); return 0; }
            if (shift && wParam == VK_INSERT) { pasteFromClipboard(); return 0; }
            if (msg == WM_SYSKEYDOWN && wParam == VK_F4) {
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }
            if (wParam == VK_APPS) {
                POINT pt;
                GetCursorPos(&pt);
                showContextMenu(pt.x, pt.y);
                return 0;
            }
            if (ended_) {
                if (wParam == VK_RETURN) {
                    auto cb = onEndedClose_;
                    ended_ = false;
                    onEndedRestart_ = nullptr;
                    onEndedClose_ = nullptr;
                    if (cb) cb();
                    return 0;
                }
                if ((wParam == 'R' || wParam == 'r') && endedCanRestart_ && onEndedRestart_) {
                    auto cb = onEndedRestart_;
                    ended_ = false;
                    onEndedRestart_ = nullptr;
                    onEndedClose_ = nullptr;
                    if (cb) cb();
                    return 0;
                }
                return 0;
            }

            uint8_t kittyFlags = kittyKeyboardFlags();
            // Respect user's Backspace mode (DEL vs BS) when Kitty keyboard protocol is off.
            if (wParam == VK_BACK && kittyFlags == 0 && !alt) {
                if (ctrl) sendBytes("\x08");
                else sendBytes(backspaceMode_ == 1 ? "\x08" : "\x7f");
                return 0;
            }

            gvt::Key gkey = MapVkToGhosttyKey(wParam);
            bool isSpecial = (wParam == VK_BACK || wParam == VK_RETURN || wParam == VK_TAB ||
                              wParam == VK_ESCAPE || wParam == VK_UP || wParam == VK_DOWN ||
                              wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_HOME ||
                              wParam == VK_END || wParam == VK_INSERT || wParam == VK_DELETE ||
                              wParam == VK_PRIOR || wParam == VK_NEXT ||
                              (wParam >= VK_F1 && wParam <= VK_F12));
            bool isCtrlCombo = (ctrl && !alt && gkey != gvt::KeyUnidentified);
            bool isAltCombo = (alt && !ctrl && gkey != gvt::KeyUnidentified);

            if (isSpecial || isCtrlCombo || isAltCombo) {
                int action = ((lParam & (1 << 30)) != 0) ? gvt::KeyActionRepeat : gvt::KeyActionPress;
                if (sendGhosttyKey(gkey, mods, UnshiftedCodepointForVk(wParam), "", action)) {
                    return 0;
                }
            }
            return 0;
        }
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            if (wParam == VK_PROCESSKEY || isImeComposing()) {
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }
            if ((kittyKeyboardFlags() & 2) != 0) {
                gvt::Key gkey = MapVkToGhosttyKey(wParam);
                if (gkey != gvt::KeyUnidentified) {
                    sendGhosttyKey(gkey, CurrentMods(), UnshiftedCodepointForVk(wParam), "", gvt::KeyActionRelease);
                }
            }
            return 0;
        }
        case WM_CHAR: {
            if (passwordMode_) {
                wchar_t c = (wchar_t)wParam;
                if (c >= 0x20 && c != 0x7F) {
                    passwordBuf_.push_back(c);
                    feed("*");
                }
                return 0;
            }
            if (ended_) return 0;
            if (imeComposing_) return 0;
            wchar_t c = (wchar_t)wParam;
            if (c < 0x20 || c == 0x7F) return 0;
            if (c >= 0xD800 && c <= 0xDBFF) {
                highSurrogate_ = c;
                return 0;
            }
            std::string utf8;
            if (c >= 0xDC00 && c <= 0xDFFF) {
                if (!highSurrogate_) return 0;
                uint32_t cp = 0x10000u + (((uint32_t)(highSurrogate_ - 0xD800)) << 10) +
                              (uint32_t)(c - 0xDC00);
                highSurrogate_ = 0;
                AppendUtf8(utf8, cp);
            } else {
                highSurrogate_ = 0;
                AppendUtf8(utf8, (uint32_t)c);
            }
            sendBytes(utf8);
            return 0;
        }
        case WM_UNICHAR: {
            if (wParam == UNICODE_NOCHAR) return TRUE;
            if (passwordMode_ || ended_) return 0;
            if (imeComposing_) return 0;
            std::string b;
            AppendUtf8(b, (uint32_t)wParam);
            sendBytes(b);
            return 0;
        }
        case WM_IME_STARTCOMPOSITION: {
            if (passwordMode_ || ended_) return 0;
            imeComposing_ = true;
            updateImePos();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_IME_ENDCOMPOSITION: {
            imeComposing_ = false;
            imeComp_.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_IME_COMPOSITION: {
            HIMC h = ImmGetContext(hwnd);
            if (!h) return DefWindowProcW(hwnd, msg, wParam, lParam);
            bool handled = false;
            if (lParam & GCS_RESULTSTR) {
                LONG bytes = ImmGetCompositionStringW(h, GCS_RESULTSTR, nullptr, 0);
                if (bytes > 0) {
                    std::wstring ws((size_t)bytes / sizeof(wchar_t), L'\0');
                    ImmGetCompositionStringW(h, GCS_RESULTSTR, ws.data(), bytes);
                    sendBytes(WideToUtf8(ws));
                }
                imeComp_.clear();
                if (!(lParam & GCS_COMPSTR)) imeComposing_ = false;
                handled = true;
            }
            if (lParam & GCS_COMPSTR) {
                LONG bytes = ImmGetCompositionStringW(h, GCS_COMPSTR, nullptr, 0);
                if (bytes > 0) {
                    std::wstring ws((size_t)bytes / sizeof(wchar_t), L'\0');
                    ImmGetCompositionStringW(h, GCS_COMPSTR, ws.data(), bytes);
                    imeComp_ = ws;
                    imeComposing_ = true;
                } else {
                    imeComp_.clear();
                }
                handled = true;
            }
            ImmReleaseContext(hwnd, h);
            if (handled) {
                updateImePos();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_IME_CHAR:
            return 0;
        case WM_IME_SETCONTEXT: {
            lParam &= ~ISC_SHOWUICOMPOSITIONWINDOW;
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_IME_NOTIFY:
        case WM_IME_REQUEST:
        case WM_IME_SELECT:
        case WM_IME_CONTROL:
        case WM_IME_COMPOSITIONFULL:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

#include "terminal_render.inc"
