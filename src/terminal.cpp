#include "terminal.h"
#include <windowsx.h>
#include <imm.h>
#include <cstring>
#include <cstdlib>

static const wchar_t* kTermClass = L"GobaXtermTerminal";
static const uint32_t kDefFg = 0xECECEC;
static const uint32_t kDefBg = 0x1E1E1E;
static const uint32_t kSelBg = 0x264F78;

enum CellFlags : uint8_t {
    CF_BOLD      = 1,
    CF_DIM       = 2,
    CF_ITALIC    = 4,
    CF_UNDERLINE = 8,
    CF_BLINK     = 16,
    CF_INVERSE   = 32,
    CF_HIDDEN    = 64,
};

struct Cell {
    uint32_t ch = ' ';
    uint32_t comb = 0;
    uint32_t fg = kDefFg;
    uint32_t bg = kDefBg;
    uint8_t flags = 0;
    uint8_t width = 1; // 0 = continuation cell, 1 = narrow, 2 = wide
};

struct Row {
    std::vector<Cell> cells;
    bool wrapped = false;
};

struct Terminal::Impl {
    HWND hwnd_ = nullptr;
    HWND parent_ = nullptr;
    HWND notify_ = nullptr;
    int sid_ = 0;

    std::function<void(const std::string&)> onSend_;
    std::function<void(int, int)> onResize_;
    std::function<void(const std::wstring&)> onTitle_;

    // --- Screen state ---
    int cols_ = 80;
    int rows_ = 24;
    std::vector<Row> mainGrid_;
    std::vector<Row> altGrid_;
    std::vector<Row> scrollback_;
    bool altActive_ = false;

    int cx_ = 0;
    int cy_ = 0;
    int scrollTop_ = 0;
    int scrollBottom_ = 23;

    uint32_t curFg_ = kDefFg;
    uint32_t curBg_ = kDefBg;
    uint8_t curFlags_ = 0;

    bool autoWrap_ = true;
    bool originMode_ = false;
    bool insertMode_ = false;
    bool cursorVisible_ = true;
    bool cursorKeyApp_ = false;
    bool keypadApp_ = false;
    bool bracketedPaste_ = false;
    bool newlineMode_ = false;
    bool cursorBlink_ = true;

    int savedCx_ = 0, savedCy_ = 0;
    uint32_t savedFg_ = kDefFg, savedBg_ = kDefBg;
    uint8_t savedFlags_ = 0;
    bool savedOrigin_ = false;

    std::vector<uint8_t> tabStops_;

    int scrollbackMax_ = 2000;
    int scrollOffset_ = 0; // lines above the live screen

    // Selection (absolute line index: scrollback then active screen)
    bool hasSelection_ = false;
    bool selecting_ = false;
    int selAnchorLine_ = 0, selAnchorCol_ = 0;
    int selEndLine_ = 0, selEndCol_ = 0;

    // --- Font / rendering state ---
    std::wstring fontName_ = L"Consolas";
    int fontHeight_ = 16;
    HFONT fonts_[3][2] = {}; // 0=primary, 1=CJK, 2=symbol ; [][0]=normal [][1]=bold
    LOGFONTW primaryLf_{};
    HDC measureDc_ = nullptr;
    int cellW_ = 8;
    int cellH_ = 18;
    int padX_ = 6;
    int padY_ = 4;
    std::unordered_map<uint32_t, int> glyphCache_;
    std::unordered_map<uint32_t, HBRUSH> brushes_;

    bool focused_ = false;
    bool cursorOn_ = true;
    bool connected_ = false;
    bool dirty_ = false;

    // --- Input / IME state ---
    int mouseMode_ = 0; // 0 none, 1 click, 2 drag, 3 any motion
    bool mouseSgr_ = false;
    bool mouseFocus_ = false;
    bool mouseButtonDown_ = false;
    int mouseButton_ = -1;
    int lastMouseCol_ = -1;
    int lastMouseRow_ = -1;
    std::string searchNeedle_;
    int searchNextLine_ = 0;
    int searchNextCol_ = 0;
    int backspaceMode_ = 0; // 0 = DEL (0x7F), 1 = BS (0x08)
    bool copyOnSelect_ = false;
    bool rightClickPaste_ = false;
    bool imeComposing_ = false;
    std::wstring imeComp_;
    wchar_t highSurrogate_ = 0;

    // --- VT parser state ---
    enum ParserState {
        PS_Ground,
        PS_Escape,
        PS_EscSkip,
        PS_Csi,
        PS_Osc,
        PS_OscEsc,
        PS_Dcs,
        PS_DcsEsc,
    };
    ParserState pstate_ = PS_Ground;
    std::vector<int> params_;
    int curParam_ = 0;
    bool paramDigits_ = false;
    bool paramSawSep_ = false;
    char csiPrefix_ = 0;
    std::string osc_;
    uint32_t utf8Cp_ = 0;
    int utf8Need_ = 0;
    bool utf8Invalid_ = false;
    uint32_t lastCh_ = 0;
    uint8_t lastFlags_ = 0;
    uint32_t lastFg_ = kDefFg, lastBg_ = kDefBg;
    bool lastValid_ = false;

    Impl();
    ~Impl();

    bool createWindow(HWND parent, HWND notify, int sid);
    void destroyWindow();
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    // Core / VT (terminal_vt.inc)
    Row makeRow(int cols, uint32_t bg) const;
    Cell blankCell(uint32_t bg) const;
    std::vector<Row>& grid();
    Row* combinedRow(int lineIdx);
    void resetTerminal();
    void resizeScreen(int newCols, int newRows);
    void recalcSize();
    void feed(const std::string& data);
    void processByte(unsigned char b);
    void executeControl(uint32_t cp);
    uint32_t decodeUtf8Byte(unsigned char b, bool& complete);
    void groundCodepoint(uint32_t cp);
    void writeChar(uint32_t cp);
    void escapeFinal(unsigned char b);
    void csiDispatch(unsigned char finalByte);
    void oscFinish();
    void sgrDispatch();
    void setPrivateMode(int mode, bool on);
    void handleEd(int mode);
    void handleEl(int mode);
    void eraseRowRange(Row& row, int start, int endExcl, uint32_t bg);
    void eraseLines(int startLine, int endLine, uint32_t bg);
    void scrollUp(int top, int bottom, int n);
    void scrollDown(int top, int bottom, int n);
    void linefeed();
    void reverseIndex();
    void saveCursor();
    void restoreCursor();
    void cursorHome();
    void clampCursor();
    void setAlt(bool on, bool saveRestore);
    uint32_t xterm256Color(int n) const;
    std::string csiReplyCursor() const;

    // Rendering / fonts (terminal_vt.inc)
    void loadFonts();
    void deleteFonts();
    HBRUSH getBrush(uint32_t rgb);
    void clearBrushes();
    int familyFor(uint32_t cp);
    static int cpToWide(uint32_t cp, wchar_t* out);
    void paint(HDC target, const RECT& rc);
    void computeCellColors(int lineIdx, int col, const Cell& cell,
                           uint32_t& fg, uint32_t& bg, bool& cursorHere) const;
    bool cellSelected(int lineIdx, int col) const;
    void normalizeSelection(int& l1, int& c1, int& l2, int& c2) const;
    void drawComposition(HDC dc, const RECT& rc);

    // Window/UI helpers (this file)
    void invalidateAll();
    void updateScrollbar();
    void scrollByOffset(int delta);
    void sendBytes(const std::string& bytes);
    bool isImeComposing();
    void updateImePos();
    void copySelectionToClipboard();
    void pasteFromClipboard();
    void showContextMenu(int screenX, int screenY);
    void mouseToCell(int x, int y, int& lineIdx, int& col);
    void mouseCellForReport(int x, int y, int& col, int& row);
    std::string mouseReport(int code, int col, int row, bool release);
    bool handleTerminalMouse(int button, bool down, HWND hwnd, LPARAM lParam);
    bool findText(const std::wstring& text, bool findNext);
    bool cursorHereAt(int lineIdx, int col) const;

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
    if ((int)impl_->scrollback_.size() > impl_->scrollbackMax_) {
        impl_->scrollback_.erase(impl_->scrollback_.begin(),
                                 impl_->scrollback_.begin() + (impl_->scrollback_.size() - impl_->scrollbackMax_));
        impl_->hasSelection_ = false;
    }
    impl_->scrollOffset_ = std::min(impl_->scrollOffset_, (int)impl_->scrollback_.size());
    impl_->loadFonts();
    impl_->recalcSize();
    impl_->updateScrollbar();
    impl_->invalidateAll();
}
void Terminal::setBackspaceMode(int mode) { impl_->backspaceMode_ = (mode == 1) ? 1 : 0; }
int Terminal::backspaceMode() const { return impl_->backspaceMode_; }
int Terminal::cols() const { return impl_->cols_; }
int Terminal::rows() const { return impl_->rows_; }
void Terminal::focusTerminal() { if (impl_->hwnd_) SetFocus(impl_->hwnd_); }
void Terminal::copySelection() { impl_->copySelectionToClipboard(); }
void Terminal::pasteClipboard() { impl_->pasteFromClipboard(); }
void Terminal::selectAll() {
    int total = (int)impl_->scrollback_.size() + impl_->rows_;
    if (total <= 0) return;
    impl_->hasSelection_ = true;
    impl_->selAnchorLine_ = 0;
    impl_->selAnchorCol_ = 0;
    impl_->selEndLine_ = total - 1;
    impl_->selEndCol_ = impl_->cols_ - 1;
    impl_->invalidateAll();
}
void Terminal::clearScrollback() { impl_->scrollback_.clear(); impl_->scrollOffset_ = 0; impl_->hasSelection_ = false; impl_->updateScrollbar(); impl_->invalidateAll(); }
void Terminal::resetTerminal() { impl_->resetTerminal(); }
bool Terminal::findText(const std::wstring& text, bool findNext) { return impl_->findText(text, findNext); }

// ===========================================================================
// Impl construction / window
// ===========================================================================
Terminal::Impl::Impl() {}

Terminal::Impl::~Impl() {
    deleteFonts();
    clearBrushes();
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

    // Defaults before applyConfig
    cols_ = 80;
    rows_ = 24;
    loadFonts();
    resetTerminal();
    SetTimer(hwnd_, 1, 500, nullptr);
    ImmAssociateContextEx(hwnd_, nullptr, IACE_DEFAULT);
    return true;
}

void Terminal::Impl::destroyWindow() {
    if (hwnd_) {
        KillTimer(hwnd_, 1);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    deleteFonts();
    clearBrushes();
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
// Helpers
// ===========================================================================
void Terminal::Impl::invalidateAll() {
    dirty_ = false;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Terminal::Impl::sendBytes(const std::string& bytes) {
    if (bytes.empty()) return;
    if (scrollOffset_ != 0) {
        scrollOffset_ = 0;
        updateScrollbar();
    }
    cursorOn_ = true;
    if (onSend_) onSend_(bytes);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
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
    int col = std::min(std::max(cx_, 0), std::max(0, cols_ - 1));
    int row = std::min(std::max(cy_, 0), std::max(0, rows_ - 1));
    // Keep composition near visible bottom if cursor is scrolled
    int visRow = row;
    if (scrollOffset_ == 0 && altActive_) visRow = row;
    COMPOSITIONFORM cf{};
    cf.dwStyle = CFS_POINT;
    cf.ptCurrentPos.x = padX_ + col * cellW_;
    cf.ptCurrentPos.y = padY_ + visRow * cellH_;
    ImmSetCompositionWindow(h, &cf);
    LOGFONTW lf = primaryLf_;
    ImmSetCompositionFontW(h, &lf);
    ImmReleaseContext(hwnd_, h);
}

void Terminal::Impl::updateScrollbar() {
    if (!hwnd_) return;
    int total = (int)scrollback_.size() + rows_;
    int visibleTop = (int)scrollback_.size() - scrollOffset_;
    if (visibleTop < 0) visibleTop = 0;
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = std::max(total - 1, rows_ - 1);
    si.nPage = (UINT)std::max(1, rows_);
    si.nPos = visibleTop;
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);
}

void Terminal::Impl::scrollByOffset(int delta) {
    int maxOff = (int)scrollback_.size();
    int no = std::min(maxOff, std::max(0, scrollOffset_ + delta));
    if (no != scrollOffset_) {
        scrollOffset_ = no;
        updateScrollbar();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// ===========================================================================
// Mouse selection / clipboard / context menu
// ===========================================================================
void Terminal::Impl::mouseToCell(int x, int y, int& lineIdx, int& col) {
    int visibleTop = (int)scrollback_.size() - scrollOffset_;
    int row = (y - padY_) / std::max(1, cellH_);
    if (row < 0) row = 0;
    if (row >= rows_) row = rows_ - 1;
    col = (x - padX_) / std::max(1, cellW_);
    if (col < 0) col = 0;
    if (col >= cols_) col = cols_ - 1;
    lineIdx = visibleTop + row;
    int total = (int)scrollback_.size() + rows_;
    if (lineIdx < 0) lineIdx = 0;
    if (lineIdx >= total) lineIdx = total - 1;
}

void Terminal::Impl::mouseCellForReport(int x, int y, int& col, int& row) {
    col = (x - padX_) / std::max(1, cellW_);
    row = (y - padY_) / std::max(1, cellH_);
    col = std::min(cols_ - 1, std::max(0, col));
    row = std::min(rows_ - 1, std::max(0, row));
    ++col;
    ++row;
}

std::string Terminal::Impl::mouseReport(int code, int col, int row, bool release) {
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    int mods = (shift ? 4 : 0) | (alt ? 8 : 0) | (ctrl ? 16 : 0);
    if (mouseSgr_) {
        int c = code + mods;
        return std::string("\x1b[<") + std::to_string(c) + ";" + std::to_string(col) + ";" +
               std::to_string(row) + (release ? "m" : "M");
    }
    int cb = release ? (3 + mods) : (code + mods);
    int x = std::min(col, 223);
    int y = std::min(row, 223);
    if (cb > 223) cb = 223;
    std::string out = "\x1b[M";
    out.push_back((char)(32 + cb));
    out.push_back((char)(32 + x));
    out.push_back((char)(32 + y));
    return out;
}

bool Terminal::Impl::handleTerminalMouse(int button, bool down, HWND hwnd, LPARAM lParam) {
    if (mouseMode_ <= 0) return false;
    if (GetKeyState(VK_SHIFT) & 0x8000) return false;
    int col, row;
    mouseCellForReport(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), col, row);
    if (down) {
        mouseButtonDown_ = true;
        mouseButton_ = button;
        sendBytes(mouseReport(button, col, row, false));
        SetCapture(hwnd);
    } else {
        if (!mouseButtonDown_ || mouseButton_ != button) return false;
        sendBytes(mouseReport(button, col, row, true));
        mouseButtonDown_ = false;
        mouseButton_ = -1;
        if (GetCapture() == hwnd) ReleaseCapture();
    }
    lastMouseCol_ = col;
    lastMouseRow_ = row;
    return true;
}

bool Terminal::Impl::findText(const std::wstring& text, bool findNext) {
    std::string needle = ToLowerA(WideToUtf8(text));
    if (needle.empty()) return false;
    int sb = (int)scrollback_.size();
    int total = sb + rows_;
    if (!findNext || searchNeedle_ != needle) {
        searchNeedle_ = needle;
        int visibleTop = sb - scrollOffset_;
        if (visibleTop < 0) visibleTop = 0;
        if (visibleTop >= total) visibleTop = 0;
        searchNextLine_ = visibleTop;
        searchNextCol_ = 0;
    }
    auto tryLine = [&](int line, int minCol, int& outCol, int& outEndCol) -> bool {
        Row* row = combinedRow(line);
        if (!row) return false;
        std::string hay;
        std::vector<int> colMap;
        Cell blank = blankCell(kDefBg);
        for (int c = 0; c < cols_; ++c) {
            const Cell& cell = (c < (int)row->cells.size()) ? row->cells[(size_t)c] : blank;
            if (cell.width == 0 || cell.ch == 0) continue;
            std::string bytes;
            if (cell.ch == ' ' && cell.comb == 0) bytes = " ";
            else {
                AppendUtf8(bytes, cell.ch);
                if (cell.comb) AppendUtf8(bytes, cell.comb);
            }
            hay += bytes;
            for (size_t k = 0; k < bytes.size(); ++k) colMap.push_back(c);
        }
        std::string lower = ToLowerA(hay);
        size_t pos = 0;
        while (true) {
            size_t found = lower.find(needle, pos);
            if (found == std::string::npos) break;
            if ((int)found < (int)colMap.size()) {
                int sc = colMap[found];
                if (sc >= minCol) {
                    size_t lastByte = found + needle.size() - 1;
                    if (lastByte >= colMap.size()) lastByte = colMap.size() - 1;
                    outCol = sc;
                    outEndCol = colMap[lastByte];
                    return true;
                }
            }
            pos = found + 1;
        }
        return false;
    };
    auto scan = [&](int firstLine, int lastLine, int firstMinCol) -> bool {
        for (int line = firstLine; line <= lastLine; ++line) {
            int sc = 0, ec = 0;
            int minCol = (line == firstLine) ? firstMinCol : 0;
            if (tryLine(line, minCol, sc, ec)) {
                hasSelection_ = true;
                selAnchorLine_ = line;
                selAnchorCol_ = sc;
                selEndLine_ = line;
                selEndCol_ = ec;
                searchNextLine_ = line;
                searchNextCol_ = ec + 1;
                if (searchNextCol_ >= cols_) {
                    searchNextLine_ = line + 1;
                    searchNextCol_ = 0;
                }
                if (line < sb) {
                    int targetTop = std::max(0, line - rows_ / 2);
                    scrollOffset_ = std::min(sb, sb - targetTop);
                } else {
                    scrollOffset_ = 0;
                }
                updateScrollbar();
                invalidateAll();
                return true;
            }
        }
        return false;
    };
    int startLine = std::max(0, std::min(searchNextLine_, total - 1));
    int startCol = std::max(0, searchNextCol_);
    if (scan(startLine, total - 1, startCol)) return true;
    if (startLine > 0 && scan(0, startLine - 1, 0)) return true;
    return false;
}

void Terminal::Impl::copySelectionToClipboard() {
    if (!hasSelection_) return;
    int l1, c1, l2, c2;
    normalizeSelection(l1, c1, l2, c2);
    std::string utf8;
    for (int line = l1; line <= l2; ++line) {
        Row* row = combinedRow(line);
        if (!row) continue;
        int a = (line == l1) ? c1 : 0;
        int b = (line == l2) ? c2 : cols_ - 1;
        if (a < 0) a = 0;
        if (b >= cols_) b = cols_ - 1;
        std::string lineText;
        for (int c = a; c <= b && c < (int)row->cells.size(); ++c) {
            const Cell& cell = row->cells[c];
            if (cell.width == 0) continue;
            if (cell.ch == 0) continue;
            if (cell.ch == ' ' && cell.comb == 0) {
                lineText.push_back(' ');
            } else {
                AppendUtf8(lineText, cell.ch);
                if (cell.comb) AppendUtf8(lineText, cell.comb);
            }
        }
        while (!lineText.empty() && lineText.back() == ' ') lineText.pop_back();
        utf8 += lineText;
        if (line != l2) utf8 += "\r\n";
    }
    while (utf8.size() >= 2 && utf8[utf8.size() - 1] == '\n' && utf8[utf8.size() - 2] == '\r')
        utf8.resize(utf8.size() - 2);
    std::wstring wide = Utf8ToWide(utf8);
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
    if (!hwnd_) return;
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
    // Normalize newlines to CR for terminal paste
    std::wstring norm;
    norm.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            norm.push_back(L'\r');
        } else if (c == L'\n') {
            norm.push_back(L'\r');
        } else {
            norm.push_back(c);
        }
    }
    std::string bytes = WideToUtf8(norm);
    if (bracketedPaste_) {
        bytes = "\x1b[200~" + bytes + "\x1b[201~";
    }
    sendBytes(bytes);
}

void Terminal::Impl::showContextMenu(int screenX, int screenY) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING | (hasSelection_ ? MF_ENABLED : MF_GRAYED), 1001, L"Copy\tCtrl+Shift+C");
    AppendMenuW(menu, MF_STRING, 1002, L"Paste\tCtrl+Shift+V");
    AppendMenuW(menu, MF_STRING, 1003, L"Select All");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 1004, L"Clear Scrollback");
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (cmd == 1001) copySelectionToClipboard();
    else if (cmd == 1002) pasteFromClipboard();
    else if (cmd == 1003) {
        int total = (int)scrollback_.size() + rows_;
        if (total > 0) {
            hasSelection_ = true;
            selAnchorLine_ = 0; selAnchorCol_ = 0;
            selEndLine_ = total - 1; selEndCol_ = cols_ - 1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    } else if (cmd == 1004) {
        scrollback_.clear();
        scrollOffset_ = 0;
        hasSelection_ = false;
        updateScrollbar();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// ===========================================================================
// Message handling
// ===========================================================================
LRESULT Terminal::Impl::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE: {
            recalcSize();
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (dc && rc.right > 0 && rc.bottom > 0) paint(dc, rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SETFOCUS: {
            focused_ = true;
            cursorOn_ = true;
            if (mouseFocus_) sendBytes("\x1b[I");
            InvalidateRect(hwnd, nullptr, FALSE);
            updateImePos();
            return 0;
        }
        case WM_KILLFOCUS: {
            focused_ = false;
            imeComposing_ = false;
            imeComp_.clear();
            mouseButtonDown_ = false;
            mouseButton_ = -1;
            selecting_ = false;
            if (GetCapture() == hwnd) ReleaseCapture();
            if (mouseFocus_) sendBytes("\x1b[O");
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
        case WM_TIMER: {
            if (wParam == 1) {
                if (cursorBlink_) cursorOn_ = !cursorOn_;
                if (focused_ && hwnd_) InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_VSCROLL: {
            SCROLLINFO si{};
            si.cbSize = sizeof(si);
            si.fMask = SIF_ALL;
            GetScrollInfo(hwnd, SB_VERT, &si);
            int oldOff = scrollOffset_;
            switch (LOWORD(wParam)) {
                case SB_LINEUP: scrollOffset_ += 1; break;
                case SB_LINEDOWN: scrollOffset_ -= 1; break;
                case SB_PAGEUP: scrollOffset_ += rows_; break;
                case SB_PAGEDOWN: scrollOffset_ -= rows_; break;
                case SB_TOP: scrollOffset_ = (int)scrollback_.size(); break;
                case SB_BOTTOM: scrollOffset_ = 0; break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION: {
                    int topLine = si.nTrackPos;
                    scrollOffset_ = (int)scrollback_.size() - topLine;
                    break;
                }
            }
            scrollOffset_ = std::min((int)scrollback_.size(), std::max(0, scrollOffset_));
            if (scrollOffset_ != oldOff) {
                updateScrollbar();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (mouseMode_ > 0 && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                int col, row;
                mouseCellForReport(pt.x, pt.y, col, row);
                sendBytes(mouseReport(delta > 0 ? 64 : 65, col, row, false));
                return 0;
            }
            int steps = delta / WHEEL_DELTA;
            if (steps == 0) steps = delta > 0 ? 1 : -1;
            scrollByOffset(steps * 3);
            return 0;
        }
        case WM_MOUSEHWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (mouseMode_ > 0 && !(GetKeyState(VK_SHIFT) & 0x8000) && delta != 0) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &pt);
                int col, row;
                mouseCellForReport(pt.x, pt.y, col, row);
                sendBytes(mouseReport(delta > 0 ? 67 : 66, col, row, false));
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            if (handleTerminalMouse(0, true, hwnd, lParam)) return 0;
            int lineIdx, col;
            mouseToCell(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), lineIdx, col);
            if (GetKeyState(VK_SHIFT) & 0x8000) {
                if (!hasSelection_) {
                    selAnchorLine_ = lineIdx;
                    selAnchorCol_ = col;
                }
                selEndLine_ = lineIdx;
                selEndCol_ = col;
                hasSelection_ = true;
            } else {
                selAnchorLine_ = selEndLine_ = lineIdx;
                selAnchorCol_ = selEndCol_ = col;
                hasSelection_ = false;
            }
            selecting_ = true;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_RBUTTONDOWN: {
            SetFocus(hwnd);
            if (handleTerminalMouse(2, true, hwnd, lParam)) return 0;
            return 0;
        }
        case WM_MBUTTONDOWN: {
            SetFocus(hwnd);
            if (handleTerminalMouse(1, true, hwnd, lParam)) return 0;
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (mouseMode_ > 0 && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                int col, row;
                mouseCellForReport(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), col, row);
                bool report = false;
                int code = 0;
                if (mouseButtonDown_ && mouseMode_ >= 2) {
                    report = true;
                    code = 32 + mouseButton_;
                } else if (mouseMode_ == 3) {
                    report = true;
                    code = mouseButtonDown_ ? (32 + mouseButton_) : 35;
                }
                if (report && (col != lastMouseCol_ || row != lastMouseRow_)) {
                    lastMouseCol_ = col;
                    lastMouseRow_ = row;
                    sendBytes(mouseReport(code, col, row, false));
                }
                return 0;
            }
            if (selecting_) {
                int lineIdx, col;
                mouseToCell(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), lineIdx, col);
                selEndLine_ = lineIdx;
                selEndCol_ = col;
                if (selEndLine_ != selAnchorLine_ || selEndCol_ != selAnchorCol_)
                    hasSelection_ = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (handleTerminalMouse(0, false, hwnd, lParam)) return 0;
            if (selecting_) {
                selecting_ = false;
                if (GetCapture() == hwnd) ReleaseCapture();
                if (copyOnSelect_ && hasSelection_) copySelectionToClipboard();
            }
            return 0;
        }
        case WM_MBUTTONUP: {
            if (handleTerminalMouse(1, false, hwnd, lParam)) return 0;
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (mouseMode_ > 0 && !(GetKeyState(VK_SHIFT) & 0x8000)) {
                handleTerminalMouse(0, true, hwnd, lParam);
                return 0;
            }
            int lineIdx, col;
            mouseToCell(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), lineIdx, col);
            Row* row = combinedRow(lineIdx);
            if (row) {
                int total = (int)scrollback_.size() + rows_;
                int l = lineIdx, c = col;
                // expand to word boundaries
                auto isWordCell = [&](int idx) {
                    if (idx < 0 || idx >= (int)row->cells.size()) return false;
                    uint32_t ch = row->cells[idx].ch;
                    if (ch == 0 || ch == ' ') return false;
                    return true;
                };
                while (c > 0 && isWordCell(c - 1)) --c;
                int e = col;
                while (e + 1 < cols_ && isWordCell(e + 1)) ++e;
                hasSelection_ = true;
                selAnchorLine_ = selEndLine_ = l;
                selAnchorCol_ = c;
                selEndCol_ = e;
                (void)total;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            if (handleTerminalMouse(2, false, hwnd, lParam)) return 0;
            if (rightClickPaste_) {
                pasteFromClipboard();
            } else {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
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
            if (wParam == VK_PROCESSKEY) return 0;
            // During IME composition all keys (including Backspace/Enter/Esc)
            // belong to the IME. This is the core fix for Chinese input backspace.
            if (isImeComposing()) return 0;

            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            // Ctrl+Shift / Ctrl+Insert copy & paste combos
            if (ctrl && shift && (wParam == 'C' || wParam == 'c')) { copySelectionToClipboard(); return 0; }
            if (ctrl && shift && (wParam == 'V' || wParam == 'v')) { pasteFromClipboard(); return 0; }
            if (ctrl && wParam == VK_INSERT) { copySelectionToClipboard(); return 0; }
            if (shift && wParam == VK_INSERT) { pasteFromClipboard(); return 0; }
            if (msg == WM_SYSKEYDOWN && wParam == VK_F4) {
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }

            int mod = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
            auto arrowSeq = [&](char finalCh) -> std::string {
                if (mod == 1) {
                    std::string s = cursorKeyApp_ ? "\x1bO" : "\x1b[";
                    s.push_back(finalCh);
                    return s;
                }
                return std::string("\x1b[1;") + std::to_string(mod) + finalCh;
            };
            auto tildeSeq = [&](int code) -> std::string {
                if (mod == 1) return "\x1b[" + std::to_string(code) + "~";
                return "\x1b[" + std::to_string(code) + ";" + std::to_string(mod) + "~";
            };

            switch (wParam) {
                case VK_BACK:
                    if (ctrl) sendBytes("\x08");
                    else sendBytes(backspaceMode_ == 1 ? "\x08" : "\x7f");
                    return 0;
                case VK_RETURN:
                    sendBytes("\r");
                    return 0;
                case VK_TAB:
                    sendBytes(shift ? "\x1b[Z" : "\t");
                    return 0;
                case VK_ESCAPE:
                    sendBytes("\x1b");
                    return 0;
                case VK_UP: sendBytes(arrowSeq('A')); return 0;
                case VK_DOWN: sendBytes(arrowSeq('B')); return 0;
                case VK_RIGHT: sendBytes(arrowSeq('C')); return 0;
                case VK_LEFT: sendBytes(arrowSeq('D')); return 0;
                case VK_HOME:
                    if (mod == 1) sendBytes(cursorKeyApp_ ? "\x1bOH" : "\x1b[H");
                    else sendBytes("\x1b[1;" + std::to_string(mod) + "H");
                    return 0;
                case VK_END:
                    if (mod == 1) sendBytes(cursorKeyApp_ ? "\x1bOF" : "\x1b[F");
                    else sendBytes("\x1b[1;" + std::to_string(mod) + "F");
                    return 0;
                case VK_INSERT:
                    sendBytes(tildeSeq(2));
                    return 0;
                case VK_DELETE:
                    sendBytes(tildeSeq(3));
                    return 0;
                case VK_PRIOR:
                    sendBytes(tildeSeq(5));
                    return 0;
                case VK_NEXT:
                    sendBytes(tildeSeq(6));
                    return 0;
                case VK_F1: sendBytes(mod == 1 ? "\x1bOP" : "\x1b[1;" + std::to_string(mod) + "P"); return 0;
                case VK_F2: sendBytes(mod == 1 ? "\x1bOQ" : "\x1b[1;" + std::to_string(mod) + "Q"); return 0;
                case VK_F3: sendBytes(mod == 1 ? "\x1bOR" : "\x1b[1;" + std::to_string(mod) + "R"); return 0;
                case VK_F4: sendBytes(mod == 1 ? "\x1bOS" : "\x1b[1;" + std::to_string(mod) + "S"); return 0;
                case VK_F5: sendBytes(tildeSeq(15)); return 0;
                case VK_F6: sendBytes(tildeSeq(17)); return 0;
                case VK_F7: sendBytes(tildeSeq(18)); return 0;
                case VK_F8: sendBytes(tildeSeq(19)); return 0;
                case VK_F9: sendBytes(tildeSeq(20)); return 0;
                case VK_F10: sendBytes(tildeSeq(21)); return 0;
                case VK_F11: sendBytes(tildeSeq(23)); return 0;
                case VK_F12: sendBytes(tildeSeq(24)); return 0;
                case VK_APPS: {
                    POINT pt;
                    GetCursorPos(&pt);
                    showContextMenu(pt.x, pt.y);
                    return 0;
                }
                default:
                    break;
            }

            // Ctrl+letter / punctuation control codes (do not steal AltGr characters)
            if (ctrl && !alt) {
                if (wParam >= 'A' && wParam <= 'Z') {
                    char c = (char)(wParam - 'A' + 1);
                    sendBytes(std::string(1, c));
                    return 0;
                }
                if (wParam == VK_SPACE) { sendBytes(std::string(1, '\0')); return 0; }
                if (wParam == '[') { sendBytes("\x1b"); return 0; }
                if (wParam == '\\') { sendBytes(std::string(1, '\x1c')); return 0; }
                if (wParam == ']') { sendBytes(std::string(1, '\x1d')); return 0; }
                if (wParam == '^') { sendBytes(std::string(1, '\x1e')); return 0; }
                if (wParam == '_') { sendBytes(std::string(1, '\x1f')); return 0; }
            }

            // Printable characters are delivered via WM_CHAR / WM_IME_COMPOSITION.
            return 0;
        }
        case WM_CHAR: {
            if (imeComposing_) return 0;
            wchar_t c = (wchar_t)wParam;
            if (c < 0x20 || c == 0x7F) return 0; // handled on WM_KEYDOWN
            if (c >= 0xD800 && c <= 0xDBFF) {
                highSurrogate_ = c;
                return 0;
            }
            if (c >= 0xDC00 && c <= 0xDFFF) {
                if (highSurrogate_) {
                    uint32_t cp = 0x10000u + (((uint32_t)(highSurrogate_ - 0xD800)) << 10) +
                                  (uint32_t)(c - 0xDC00);
                    highSurrogate_ = 0;
                    std::string b;
                    AppendUtf8(b, cp);
                    sendBytes(b);
                }
                return 0;
            }
            highSurrogate_ = 0;
            std::string b;
            AppendUtf8(b, (uint32_t)c);
            sendBytes(b);
            return 0;
        }
        case WM_UNICHAR: {
            if (wParam == UNICODE_NOCHAR) return TRUE;
            if (imeComposing_) return 0;
            std::string b;
            AppendUtf8(b, (uint32_t)wParam);
            sendBytes(b);
            return 0;
        }
        case WM_IME_STARTCOMPOSITION: {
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
            // Result string is handled through WM_IME_COMPOSITION/GCS_RESULTSTR.
            return 0;
        case WM_IME_SETCONTEXT: {
            // We draw the composition string ourselves; hide the default
            // composition window while keeping candidate windows enabled.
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

#include "terminal_vt.inc"
