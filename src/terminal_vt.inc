// Screen operations and VT parser (included by terminal.cpp)

Row Terminal::Impl::makeRow(int cols, uint32_t bg) const {
    Row r;
    r.cells.assign((size_t)std::max(1, cols), blankCell(bg));
    return r;
}

Cell Terminal::Impl::blankCell(uint32_t bg) const {
    Cell c;
    c.ch = ' ';
    c.comb = 0;
    c.fg = kDefFg;
    c.bg = bg;
    c.flags = 0;
    c.width = 1;
    return c;
}

std::vector<Row>& Terminal::Impl::grid() {
    return altActive_ ? altGrid_ : mainGrid_;
}

Row* Terminal::Impl::combinedRow(int lineIdx) {
    if (lineIdx < 0) return nullptr;
    int sb = (int)scrollback_.size();
    if (lineIdx < sb) return &scrollback_[(size_t)lineIdx];
    int idx = lineIdx - sb;
    auto& g = grid();
    if (idx >= 0 && idx < (int)g.size()) return &g[(size_t)idx];
    return nullptr;
}

void Terminal::Impl::clampCursor() {
    if (cols_ < 1) cols_ = 1;
    if (rows_ < 1) rows_ = 1;
    if (cx_ < 0) cx_ = 0;
    if (cx_ >= cols_) cx_ = cols_ - 1;
    if (cy_ < 0) cy_ = 0;
    if (cy_ >= rows_) cy_ = rows_ - 1;
}

void Terminal::Impl::cursorHome() {
    if (originMode_) {
        cx_ = 0;
        cy_ = scrollTop_;
    } else {
        cx_ = 0;
        cy_ = 0;
    }
    clampCursor();
}

void Terminal::Impl::saveCursor() {
    savedCx_ = std::min(cx_, cols_ - 1);
    savedCy_ = cy_;
    savedFg_ = curFg_;
    savedBg_ = curBg_;
    savedFlags_ = curFlags_;
    savedOrigin_ = originMode_;
}

void Terminal::Impl::restoreCursor() {
    cx_ = savedCx_;
    cy_ = savedCy_;
    curFg_ = savedFg_;
    curBg_ = savedBg_;
    curFlags_ = savedFlags_;
    originMode_ = savedOrigin_;
    clampCursor();
}

void Terminal::Impl::resetTerminal() {
    cols_ = std::max(1, cols_);
    rows_ = std::max(1, rows_);
    curFg_ = kDefFg;
    curBg_ = kDefBg;
    curFlags_ = 0;
    autoWrap_ = true;
    originMode_ = false;
    insertMode_ = false;
    cursorVisible_ = true;
    cursorKeyApp_ = false;
    keypadApp_ = false;
    bracketedPaste_ = false;
    newlineMode_ = false;
    cursorBlink_ = true;
    altActive_ = false;
    scrollTop_ = 0;
    scrollBottom_ = rows_ - 1;
    scrollOffset_ = 0;
    scrollback_.clear();
    mainGrid_.assign((size_t)rows_, makeRow(cols_, kDefBg));
    altGrid_.assign((size_t)rows_, makeRow(cols_, kDefBg));
    cx_ = cy_ = 0;
    saveCursor();
    tabStops_.assign((size_t)cols_, 0);
    for (int i = 8; i < cols_; i += 8) tabStops_[(size_t)i] = 1;
    hasSelection_ = false;
    selecting_ = false;
    mouseMode_ = 0;
    mouseSgr_ = false;
    mouseFocus_ = false;
    mouseButtonDown_ = false;
    mouseButton_ = -1;
    lastMouseCol_ = -1;
    lastMouseRow_ = -1;
    searchNeedle_.clear();
    searchNextLine_ = 0;
    searchNextCol_ = 0;
    imeComposing_ = false;
    imeComp_.clear();
    highSurrogate_ = 0;
    lastValid_ = false;
    pstate_ = PS_Ground;
    params_.clear();
    curParam_ = 0;
    paramDigits_ = false;
    paramSawSep_ = false;
    csiPrefix_ = 0;
    osc_.clear();
    utf8Need_ = 0;
    utf8Cp_ = 0;
    dirty_ = true;
    updateScrollbar();
}

void Terminal::Impl::resizeScreen(int newCols, int newRows) {
    newCols = std::min(500, std::max(1, newCols));
    newRows = std::min(300, std::max(1, newRows));
    if (newCols == cols_ && newRows == rows_) return;

    auto resizeGrid = [&](std::vector<Row>& g) {
        std::vector<Row> ng((size_t)newRows, makeRow(newCols, kDefBg));
        for (int r = 0; r < std::min((int)g.size(), newRows); ++r) {
            int n = std::min((int)g[(size_t)r].cells.size(), newCols);
            for (int c = 0; c < n; ++c) ng[(size_t)r].cells[(size_t)c] = g[(size_t)r].cells[(size_t)c];
        }
        g.swap(ng);
    };
    resizeGrid(mainGrid_);
    resizeGrid(altGrid_);

    for (auto& row : scrollback_) {
        if ((int)row.cells.size() < newCols)
            row.cells.resize((size_t)newCols, blankCell(kDefBg));
        else if ((int)row.cells.size() > newCols)
            row.cells.resize((size_t)newCols);
    }

    cols_ = newCols;
    rows_ = newRows;
    scrollTop_ = 0;
    scrollBottom_ = rows_ - 1;
    tabStops_.assign((size_t)cols_, 0);
    for (int i = 8; i < cols_; i += 8) tabStops_[(size_t)i] = 1;
    clampCursor();
    hasSelection_ = false;
    scrollOffset_ = std::min(scrollOffset_, (int)scrollback_.size());
    dirty_ = true;
    updateScrollbar();
}

void Terminal::Impl::recalcSize() {
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0 || cellW_ <= 0 || cellH_ <= 0) return;
    int nc = std::max(1, (w - padX_ * 2) / cellW_);
    int nr = std::max(1, (h - padY_ * 2) / cellH_);
    if (nc != cols_ || nr != rows_) {
        resizeScreen(nc, nr);
        if (onResize_) onResize_(cols_, rows_);
    }
    updateScrollbar();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Terminal::Impl::eraseRowRange(Row& row, int start, int endExcl, uint32_t bg) {
    int n = (int)row.cells.size();
    if (start < 0) start = 0;
    if (endExcl > n) endExcl = n;
    if (start >= endExcl) return;
    for (int c = start; c < endExcl; ++c) row.cells[(size_t)c] = blankCell(bg);
    if (start > 0 && start < n && row.cells[(size_t)(start - 1)].width == 2)
        row.cells[(size_t)(start - 1)] = blankCell(bg);
    if (endExcl > 0 && endExcl < n && row.cells[(size_t)endExcl].width == 0)
        row.cells[(size_t)endExcl] = blankCell(bg);
}

void Terminal::Impl::eraseLines(int startLine, int endLine, uint32_t bg) {
    auto& g = grid();
    if (startLine < 0) startLine = 0;
    if (endLine >= rows_) endLine = rows_ - 1;
    for (int y = startLine; y <= endLine; ++y) {
        if (y >= 0 && y < (int)g.size())
            g[(size_t)y] = makeRow(cols_, bg);
    }
    dirty_ = true;
}

void Terminal::Impl::scrollUp(int top, int bottom, int n) {
    if (n <= 0) return;
    top = std::max(0, top);
    bottom = std::min(rows_ - 1, bottom);
    if (top > bottom) return;
    for (int k = 0; k < n; ++k) {
        auto& g = grid();
        bool toScrollback = (!altActive_ && top == 0 && bottom == rows_ - 1);
        if (toScrollback) {
            scrollback_.push_back(std::move(g[(size_t)top]));
            if ((int)scrollback_.size() > scrollbackMax_) {
                scrollback_.erase(scrollback_.begin());
                hasSelection_ = false;
            }
            if (scrollOffset_ > 0)
                scrollOffset_ = std::min((int)scrollback_.size(), scrollOffset_ + 1);
        }
        for (int r = top; r < bottom; ++r) g[(size_t)r] = std::move(g[(size_t)(r + 1)]);
        g[(size_t)bottom] = makeRow(cols_, curBg_);
    }
    dirty_ = true;
}

void Terminal::Impl::scrollDown(int top, int bottom, int n) {
    if (n <= 0) return;
    top = std::max(0, top);
    bottom = std::min(rows_ - 1, bottom);
    if (top > bottom) return;
    auto& g = grid();
    for (int k = 0; k < n; ++k) {
        for (int r = bottom; r > top; --r) g[(size_t)r] = std::move(g[(size_t)(r - 1)]);
        g[(size_t)top] = makeRow(cols_, curBg_);
    }
    dirty_ = true;
}

void Terminal::Impl::linefeed() {
    if (cx_ >= cols_) cx_ = cols_ - 1;
    if (cy_ == scrollBottom_) scrollUp(scrollTop_, scrollBottom_, 1);
    else if (cy_ < rows_ - 1) ++cy_;
    dirty_ = true;
}

void Terminal::Impl::reverseIndex() {
    if (cx_ >= cols_) cx_ = cols_ - 1;
    if (cy_ == scrollTop_) scrollDown(scrollTop_, scrollBottom_, 1);
    else if (cy_ > 0) --cy_;
    dirty_ = true;
}

void Terminal::Impl::setAlt(bool on, bool saveRestore) {
    if (on) {
        if (altActive_) return;
        if (saveRestore) saveCursor();
        altActive_ = true;
        altGrid_.assign((size_t)rows_, makeRow(cols_, kDefBg));
        cx_ = 0;
        cy_ = 0;
        scrollTop_ = 0;
        scrollBottom_ = rows_ - 1;
        scrollOffset_ = 0;
        hasSelection_ = false;
        dirty_ = true;
    } else {
        if (!altActive_) return;
        if (saveRestore) restoreCursor();
        altActive_ = false;
        scrollOffset_ = 0;
        hasSelection_ = false;
        dirty_ = true;
    }
    updateScrollbar();
}

uint32_t Terminal::Impl::xterm256Color(int n) const {
    if (n < 0) n = 0;
    if (n > 255) n = 255;
    static const uint32_t base[16] = {
        0x000000, 0xCD0000, 0x00CD00, 0xCDCD00,
        0x0000EE, 0xCD00CD, 0x00CDCD, 0xE5E5E5,
        0x7F7F7F, 0xFF0000, 0x00FF00, 0xFFFF00,
        0x5C5CFF, 0xFF00FF, 0x00FFFF, 0xFFFFFF,
    };
    if (n < 16) return base[n];
    if (n < 232) {
        static const int levels[6] = {0, 95, 135, 175, 215, 255};
        int idx = n - 16;
        int r = idx / 36;
        int g = (idx / 6) % 6;
        int b = idx % 6;
        return ((uint32_t)levels[r] << 16) | ((uint32_t)levels[g] << 8) | (uint32_t)levels[b];
    }
    int v = 8 + (n - 232) * 10;
    if (v > 255) v = 255;
    return ((uint32_t)v << 16) | ((uint32_t)v << 8) | (uint32_t)v;
}

void Terminal::Impl::handleEd(int mode) {
    if (mode == 0) {
        auto& g = grid();
        eraseRowRange(g[(size_t)cy_], std::min(cx_, cols_ - 1), cols_, curBg_);
        eraseLines(cy_ + 1, rows_ - 1, curBg_);
    } else if (mode == 1) {
        eraseLines(0, cy_ - 1, curBg_);
        auto& g = grid();
        eraseRowRange(g[(size_t)cy_], 0, std::min(cx_ + 1, cols_), curBg_);
    } else if (mode == 2) {
        eraseLines(0, rows_ - 1, curBg_);
    } else if (mode == 3) {
        scrollback_.clear();
        scrollOffset_ = 0;
        hasSelection_ = false;
        updateScrollbar();
    }
    dirty_ = true;
}

void Terminal::Impl::handleEl(int mode) {
    auto& g = grid();
    Row& row = g[(size_t)cy_];
    if (mode == 0) eraseRowRange(row, std::min(cx_, cols_ - 1), cols_, curBg_);
    else if (mode == 1) eraseRowRange(row, 0, std::min(cx_ + 1, cols_), curBg_);
    else if (mode == 2) eraseRowRange(row, 0, cols_, curBg_);
    dirty_ = true;
}

void Terminal::Impl::feed(const std::string& data) {
    if (data.empty()) return;
    for (unsigned char b : data) processByte(b);
    if (dirty_) {
        dirty_ = false;
        updateScrollbar();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void Terminal::Impl::processByte(unsigned char b) {
    if (pstate_ == PS_Ground) {
        if (utf8Need_ > 0) {
            if ((b & 0xC0) == 0x80) {
                utf8Cp_ = (utf8Cp_ << 6) | (uint32_t)(b & 0x3F);
                if (--utf8Need_ == 0) {
                    groundCodepoint(utf8Cp_);
                    utf8Cp_ = 0;
                }
                return;
            }
            utf8Need_ = 0;
            utf8Cp_ = 0;
            processByte(b);
            return;
        }
        if (b < 0x80) {
            if (b == 0x1B) {
                pstate_ = PS_Escape;
            } else if (b < 0x20 || b == 0x7F) {
                executeControl(b);
            } else {
                groundCodepoint(b);
            }
        } else if ((b & 0xE0) == 0xC0) {
            utf8Cp_ = (uint32_t)(b & 0x1F);
            utf8Need_ = 1;
        } else if ((b & 0xF0) == 0xE0) {
            utf8Cp_ = (uint32_t)(b & 0x0F);
            utf8Need_ = 2;
        } else if ((b & 0xF8) == 0xF0) {
            utf8Cp_ = (uint32_t)(b & 0x07);
            utf8Need_ = 3;
        } else {
            groundCodepoint(0xFFFD);
        }
        return;
    }

    switch (pstate_) {
        case PS_Escape:
            if (b == '[') {
                pstate_ = PS_Csi;
                params_.clear();
                curParam_ = 0;
                paramDigits_ = false;
                paramSawSep_ = false;
                csiPrefix_ = 0;
            } else if (b == ']') {
                pstate_ = PS_Osc;
                osc_.clear();
            } else if (b == 'P' || b == 'X' || b == '^' || b == '_') {
                pstate_ = PS_Dcs;
            } else if (b == '(' || b == ')' || b == '*' || b == '+' || b == '#' || b == '%') {
                pstate_ = PS_EscSkip;
            } else {
                escapeFinal(b);
                pstate_ = PS_Ground;
            }
            break;

        case PS_EscSkip:
            pstate_ = PS_Ground;
            break;

        case PS_Csi:
            if (b >= 0x40 && b <= 0x7E) {
                csiDispatch(b);
                pstate_ = PS_Ground;
            } else if (b >= '0' && b <= '9') {
                curParam_ = curParam_ * 10 + (b - '0');
                if (curParam_ > 999999) curParam_ = 999999;
                paramDigits_ = true;
            } else if (b == ';' || b == ':') {
                params_.push_back(curParam_);
                if (params_.size() > 32) params_.resize(32);
                curParam_ = 0;
                paramDigits_ = false;
                paramSawSep_ = true;
            } else if (b == '?' || b == '>' || b == '<' || b == '=' || b == '!') {
                if (params_.empty() && !paramDigits_ && csiPrefix_ == 0) csiPrefix_ = (char)b;
            } else if (b >= 0x20 && b <= 0x2F) {
                // intermediate bytes ignored
            } else if (b == 0x1B) {
                pstate_ = PS_Escape;
            }
            break;

        case PS_Osc:
            if (b == 0x07) {
                oscFinish();
                pstate_ = PS_Ground;
            } else if (b == 0x1B) {
                pstate_ = PS_OscEsc;
            } else if (osc_.size() < 4096) {
                osc_.push_back((char)b);
            }
            break;

        case PS_OscEsc:
            if (b == '\\') {
                oscFinish();
                pstate_ = PS_Ground;
            } else {
                oscFinish();
                pstate_ = PS_Ground;
                processByte(b);
            }
            break;

        case PS_Dcs:
            if (b == 0x1B) pstate_ = PS_DcsEsc;
            break;

        case PS_DcsEsc:
            pstate_ = (b == '\\') ? PS_Ground : PS_Dcs;
            break;

        default:
            pstate_ = PS_Ground;
            break;
    }
}

void Terminal::Impl::groundCodepoint(uint32_t cp) {
    if (cp == 0) return;
    writeChar(cp);
}

void Terminal::Impl::writeChar(uint32_t cp) {
    int width = CodepointWidth(cp);
    if (width == 0) {
        // Combining mark / zero width: attach to previous cell
        if (!lastValid_ || lastCh_ == 0) return;
        auto& g = grid();
        Row& row = g[(size_t)cy_];
        int col = (cx_ >= cols_) ? cols_ - 1 : cx_ - 1;
        if (col > 0 && col < (int)row.cells.size() && row.cells[(size_t)col].width == 0) --col;
        if (col >= 0 && col < (int)row.cells.size() && row.cells[(size_t)col].width != 0) {
            row.cells[(size_t)col].comb = cp;
            dirty_ = true;
        }
        return;
    }
    if (width < 0) width = 1;
    if (cx_ < 0) cx_ = 0;
    if (cx_ >= cols_) {
        if (autoWrap_) {
            cx_ = 0;
            linefeed();
        } else {
            cx_ = cols_ - 1;
        }
    }
    if (width == 2 && cx_ == cols_ - 1) {
        if (autoWrap_) {
            cx_ = 0;
            linefeed();
        } else {
            cx_ = std::max(0, cols_ - 2);
        }
    }
    if (cx_ + width > cols_) {
        if (autoWrap_) {
            cx_ = 0;
            linefeed();
        } else {
            cx_ = std::max(0, cols_ - width);
        }
    }

    auto& g = grid();
    Row& row = g[(size_t)cy_];
    if (insertMode_) {
        for (int c = cols_ - 1; c >= cx_ + width; --c)
            row.cells[(size_t)c] = row.cells[(size_t)(c - width)];
        for (int c = cx_; c < cx_ + width && c < cols_; ++c)
            row.cells[(size_t)c] = blankCell(curBg_);
    }

    auto clearWideConflict = [&](int c) {
        if (c < 0 || c >= cols_) return;
        Cell& cell = row.cells[(size_t)c];
        if (cell.width == 0 && c > 0) row.cells[(size_t)(c - 1)] = blankCell(curBg_);
        else if (cell.width == 2 && c + 1 < cols_) row.cells[(size_t)(c + 1)] = blankCell(curBg_);
    };
    clearWideConflict(cx_);
    if (width == 2 && cx_ + 1 < cols_) clearWideConflict(cx_ + 1);

    Cell cell;
    cell.ch = cp;
    cell.comb = 0;
    cell.fg = curFg_;
    cell.bg = curBg_;
    cell.flags = curFlags_;
    cell.width = (uint8_t)width;
    row.cells[(size_t)cx_] = cell;
    if (width == 2) {
        Cell cont;
        cont.ch = 0;
        cont.comb = 0;
        cont.fg = curFg_;
        cont.bg = curBg_;
        cont.flags = curFlags_;
        cont.width = 0;
        row.cells[(size_t)(cx_ + 1)] = cont;
    }
    lastCh_ = cp;
    lastFlags_ = curFlags_;
    lastFg_ = curFg_;
    lastBg_ = curBg_;
    lastValid_ = true;
    cx_ += width;
    if (cx_ > cols_) cx_ = cols_;
    dirty_ = true;
}

void Terminal::Impl::executeControl(uint32_t cp) {
    switch (cp) {
        case 0x07: // BEL
            break;
        case 0x08: // BS
            if (cx_ >= cols_) cx_ = cols_ - 1;
            if (cx_ > 0) --cx_;
            break;
        case 0x09: { // HT
            if (cx_ >= cols_) cx_ = cols_ - 1;
            int c = cx_ + 1;
            while (c < cols_ && !tabStops_[(size_t)c]) ++c;
            cx_ = std::min(c, cols_ - 1);
            break;
        }
        case 0x0A: // LF
        case 0x0B: // VT
        case 0x0C: // FF
            linefeed();
            if (newlineMode_) cx_ = 0;
            break;
        case 0x0D: // CR
            cx_ = 0;
            break;
        default:
            break;
    }
    dirty_ = true;
}

void Terminal::Impl::escapeFinal(unsigned char b) {
    switch (b) {
        case '7': saveCursor(); break;
        case '8': restoreCursor(); break;
        case 'D': linefeed(); break;
        case 'E': cx_ = 0; linefeed(); break;
        case 'M': reverseIndex(); break;
        case 'c': resetTerminal(); break;
        case '=': keypadApp_ = true; break;
        case '>': keypadApp_ = false; break;
        case 'H':
            if (cx_ < (int)tabStops_.size()) tabStops_[(size_t)cx_] = 1;
            break;
        case 'Z': sendBytes("\x1b[?62;22c"); break;
        default: break;
    }
    dirty_ = true;
}

std::string Terminal::Impl::csiReplyCursor() const {
    int row = cy_;
    int col = std::min(cx_, cols_ - 1);
    if (originMode_) row -= scrollTop_;
    if (row < 0) row = 0;
    if (col < 0) col = 0;
    return "\x1b[" + std::to_string(row + 1) + ";" + std::to_string(col + 1) + "R";
}

void Terminal::Impl::oscFinish() {
    if (osc_.rfind("0;", 0) == 0 || osc_.rfind("2;", 0) == 0) {
        std::wstring title = Utf8ToWide(osc_.substr(2));
        if (onTitle_) onTitle_(title);
    } else if (osc_.rfind("52;", 0) == 0) {
        size_t semi = osc_.find(';', 3);
        if (semi != std::string::npos) {
            std::string data = osc_.substr(semi + 1);
            if (data == "?") {
                std::string text;
                if (hwnd_ && OpenClipboard(hwnd_)) {
                    HANDLE h = GetClipboardData(CF_UNICODETEXT);
                    if (h) {
                        const wchar_t* p = (const wchar_t*)GlobalLock(h);
                        if (p) {
                            text = WideToUtf8(p);
                            GlobalUnlock(h);
                        }
                    }
                    CloseClipboard();
                }
                sendBytes(std::string("\x1b]52;c;") + Base64Encode(text) + "\x07");
            } else {
                std::string dec;
                if (Base64Decode(data, dec)) {
                    if (dec.size() > 2 * 1024 * 1024) dec.resize(2 * 1024 * 1024);
                    std::wstring w = Utf8ToWide(dec);
                    if (hwnd_ && OpenClipboard(hwnd_)) {
                        EmptyClipboard();
                        size_t bytes = (w.size() + 1) * sizeof(wchar_t);
                        HGLOBAL hm = GlobalAlloc(GMEM_MOVEABLE, bytes);
                        if (hm) {
                            void* ptr = GlobalLock(hm);
                            if (ptr) {
                                memcpy(ptr, w.c_str(), bytes);
                                GlobalUnlock(hm);
                                SetClipboardData(CF_UNICODETEXT, hm);
                            } else {
                                GlobalFree(hm);
                            }
                        }
                        CloseClipboard();
                    }
                }
            }
        }
    }
    osc_.clear();
}

void Terminal::Impl::sgrDispatch() {
    if (params_.empty()) {
        curFg_ = kDefFg;
        curBg_ = kDefBg;
        curFlags_ = 0;
        return;
    }
    size_t i = 0;
    while (i < params_.size()) {
        int v = params_[i];
        if (v == 0) {
            curFg_ = kDefFg;
            curBg_ = kDefBg;
            curFlags_ = 0;
        } else if (v == 1) curFlags_ |= CF_BOLD;
        else if (v == 2) curFlags_ |= CF_DIM;
        else if (v == 3) curFlags_ |= CF_ITALIC;
        else if (v == 4) curFlags_ |= CF_UNDERLINE;
        else if (v == 5 || v == 6) curFlags_ |= CF_BLINK;
        else if (v == 7) curFlags_ |= CF_INVERSE;
        else if (v == 8) curFlags_ |= CF_HIDDEN;
        else if (v == 21) curFlags_ &= (uint8_t)~CF_BOLD;
        else if (v == 22) curFlags_ &= (uint8_t)~(CF_BOLD | CF_DIM);
        else if (v == 23) curFlags_ &= (uint8_t)~CF_ITALIC;
        else if (v == 24) curFlags_ &= (uint8_t)~CF_UNDERLINE;
        else if (v == 25) curFlags_ &= (uint8_t)~CF_BLINK;
        else if (v == 27) curFlags_ &= (uint8_t)~CF_INVERSE;
        else if (v == 28) curFlags_ &= (uint8_t)~CF_HIDDEN;
        else if (v >= 30 && v <= 37) curFg_ = xterm256Color(v - 30);
        else if (v == 39) curFg_ = kDefFg;
        else if (v >= 40 && v <= 47) curBg_ = xterm256Color(v - 40);
        else if (v == 49) curBg_ = kDefBg;
        else if (v >= 90 && v <= 97) curFg_ = xterm256Color(8 + (v - 90));
        else if (v >= 100 && v <= 107) curBg_ = xterm256Color(8 + (v - 100));
        else if (v == 38 || v == 48) {
            bool have = false;
            uint32_t color = 0;
            if (i + 1 < params_.size()) {
                int mode = params_[i + 1];
                if (mode == 5 && i + 2 < params_.size()) {
                    color = xterm256Color(params_[i + 2]);
                    have = true;
                    i += 2;
                } else if (mode == 2 && i + 4 < params_.size()) {
                    int r = std::max(0, std::min(255, params_[i + 2]));
                    int g = std::max(0, std::min(255, params_[i + 3]));
                    int b = std::max(0, std::min(255, params_[i + 4]));
                    color = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
                    have = true;
                    i += 4;
                }
            }
            if (have) {
                if (v == 38) curFg_ = color;
                else curBg_ = color;
            }
        }
        ++i;
    }
}

void Terminal::Impl::setPrivateMode(int mode, bool on) {
    switch (mode) {
        case 1: cursorKeyApp_ = on; break;
        case 6: originMode_ = on; cursorHome(); break;
        case 7: autoWrap_ = on; break;
        case 12: cursorBlink_ = on; break;
        case 25: cursorVisible_ = on; break;
        case 47:
        case 1047: setAlt(on, false); break;
        case 1048:
            if (on) saveCursor(); else restoreCursor();
            break;
        case 1049: setAlt(on, true); break;
        case 2004: bracketedPaste_ = on; break;
        case 1000: if (on) mouseMode_ = 1; else if (mouseMode_ == 1) mouseMode_ = 0; break;
        case 1002: if (on) mouseMode_ = 2; else if (mouseMode_ == 2) mouseMode_ = 0; break;
        case 1003: if (on) mouseMode_ = 3; else if (mouseMode_ == 3) mouseMode_ = 0; break;
        case 1004: mouseFocus_ = on; break;
        case 1006: mouseSgr_ = on; break;
        default: break;
    }
    dirty_ = true;
}

void Terminal::Impl::csiDispatch(unsigned char finalByte) {
    if (!params_.empty() || paramDigits_ || paramSawSep_) params_.push_back(curParam_);

    auto P = [&](size_t idx, int def) -> int {
        if (idx < params_.size() && params_[idx] != 0) return params_[idx];
        return def;
    };
    auto P0 = [&](size_t idx, int def) -> int {
        if (idx < params_.size()) return params_[idx];
        return def;
    };

    auto tabForward = [&]() {
        if (cx_ >= cols_) cx_ = cols_ - 1;
        int c = cx_ + 1;
        while (c < cols_ && !tabStops_[(size_t)c]) ++c;
        cx_ = std::min(c, cols_ - 1);
    };
    auto tabBackward = [&]() {
        if (cx_ > 0) {
            int c = cx_ - 1;
            while (c > 0 && !tabStops_[(size_t)c]) --c;
            cx_ = c;
        }
    };
    auto clampRow = [&]() {
        if (cy_ < 0) cy_ = originMode_ ? scrollTop_ : 0;
        if (cy_ >= rows_) cy_ = rows_ - 1;
        if (originMode_) {
            if (cy_ < scrollTop_) cy_ = scrollTop_;
            if (cy_ > scrollBottom_) cy_ = scrollBottom_;
        }
        if (cx_ < 0) cx_ = 0;
        if (cx_ >= cols_) cx_ = cols_ - 1;
    };

    switch (finalByte) {
        case '@': { // ICH
            int n = std::min(cols_, P(0, 1));
            auto& g = grid();
            Row& row = g[(size_t)cy_];
            cx_ = std::min(cx_, cols_ - 1);
            for (int c = cols_ - 1; c >= cx_ + n; --c)
                row.cells[(size_t)c] = row.cells[(size_t)(c - n)];
            for (int c = cx_; c < cx_ + n && c < cols_; ++c)
                row.cells[(size_t)c] = blankCell(curBg_);
            dirty_ = true;
            break;
        }
        case 'A': // CUU
            if (cx_ >= cols_) cx_ = cols_ - 1;
            cy_ -= P(0, 1);
            clampRow();
            break;
        case 'B': // CUD
            if (cx_ >= cols_) cx_ = cols_ - 1;
            cy_ += P(0, 1);
            clampRow();
            break;
        case 'C': // CUF
            cx_ = std::min(cx_, cols_ - 1);
            cx_ += P(0, 1);
            if (cx_ >= cols_) cx_ = cols_ - 1;
            break;
        case 'D': // CUB
            if (cx_ >= cols_) cx_ = cols_ - 1;
            cx_ -= P(0, 1);
            if (cx_ < 0) cx_ = 0;
            break;
        case 'E': // CNL
            cx_ = 0;
            cy_ += P(0, 1);
            clampRow();
            break;
        case 'F': // CPL
            cx_ = 0;
            cy_ -= P(0, 1);
            clampRow();
            break;
        case 'G': // CHA
        case '`': // HPA
            cx_ = P(0, 1) - 1;
            if (cx_ < 0) cx_ = 0;
            if (cx_ >= cols_) cx_ = cols_ - 1;
            break;
        case 'H': // CUP
        case 'f': {
            int row = P(0, 1) - 1;
            int col = P(1, 1) - 1;
            if (originMode_) {
                cy_ = scrollTop_ + row;
                if (cy_ > scrollBottom_) cy_ = scrollBottom_;
                if (cy_ < scrollTop_) cy_ = scrollTop_;
            } else {
                cy_ = row;
                if (cy_ < 0) cy_ = 0;
                if (cy_ >= rows_) cy_ = rows_ - 1;
            }
            cx_ = col;
            if (cx_ < 0) cx_ = 0;
            if (cx_ >= cols_) cx_ = cols_ - 1;
            break;
        }
        case 'I': { // CHT
            int n = P(0, 1);
            for (int k = 0; k < n; ++k) tabForward();
            break;
        }
        case 'J': handleEd(P0(0, 0)); break;
        case 'K': handleEl(P0(0, 0)); break;
        case 'L': { // IL
            int n = std::min(rows_, P(0, 1));
            if (cy_ >= scrollTop_ && cy_ <= scrollBottom_) {
                auto& g = grid();
                for (int k = 0; k < n; ++k) {
                    for (int r = scrollBottom_; r > cy_; --r) g[(size_t)r] = std::move(g[(size_t)(r - 1)]);
                    g[(size_t)cy_] = makeRow(cols_, curBg_);
                }
                dirty_ = true;
            }
            break;
        }
        case 'M': { // DL
            int n = std::min(rows_, P(0, 1));
            if (cy_ >= scrollTop_ && cy_ <= scrollBottom_) {
                auto& g = grid();
                for (int k = 0; k < n; ++k) {
                    for (int r = cy_; r < scrollBottom_; ++r) g[(size_t)r] = std::move(g[(size_t)(r + 1)]);
                    g[(size_t)scrollBottom_] = makeRow(cols_, curBg_);
                }
                dirty_ = true;
            }
            break;
        }
        case 'P': { // DCH
            int n = std::min(cols_, P(0, 1));
            auto& g = grid();
            Row& row = g[(size_t)cy_];
            cx_ = std::min(cx_, cols_ - 1);
            for (int c = cx_; c < cols_ - n; ++c)
                row.cells[(size_t)c] = row.cells[(size_t)(c + n)];
            for (int c = std::max(cx_, cols_ - n); c < cols_; ++c)
                row.cells[(size_t)c] = blankCell(curBg_);
            dirty_ = true;
            break;
        }
        case 'S': scrollUp(scrollTop_, scrollBottom_, P(0, 1)); break;
        case 'T': scrollDown(scrollTop_, scrollBottom_, P(0, 1)); break;
        case 'X': { // ECH
            int n = P(0, 1);
            auto& g = grid();
            eraseRowRange(g[(size_t)cy_], std::min(cx_, cols_ - 1),
                          std::min(cols_, std::min(cx_, cols_ - 1) + n), curBg_);
            dirty_ = true;
            break;
        }
        case 'Z': { // CBT
            int n = P(0, 1);
            for (int k = 0; k < n; ++k) tabBackward();
            break;
        }
        case 'a': // HPR
            cx_ = std::min(cx_, cols_ - 1);
            cx_ += P(0, 1);
            if (cx_ >= cols_) cx_ = cols_ - 1;
            break;
        case 'b': { // REP
            int n = std::min(1000, P(0, 1));
            if (lastValid_ && lastCh_) {
                uint32_t sf = curFg_, sb = curBg_;
                uint8_t sflags = curFlags_;
                curFg_ = lastFg_;
                curBg_ = lastBg_;
                curFlags_ = lastFlags_;
                for (int k = 0; k < n; ++k) writeChar(lastCh_);
                curFg_ = sf;
                curBg_ = sb;
                curFlags_ = sflags;
            }
            break;
        }
        case 'c': // DA
            if (csiPrefix_ == '>') sendBytes("\x1b[>0;276;0c");
            else if (csiPrefix_ == 0) sendBytes("\x1b[?62;22c");
            break;
        case 'd': { // VPA
            int row = P(0, 1) - 1;
            if (originMode_) cy_ = scrollTop_ + row;
            else cy_ = row;
            clampRow();
            break;
        }
        case 'e': // VPR
            if (cx_ >= cols_) cx_ = cols_ - 1;
            cy_ += P(0, 1);
            clampRow();
            break;
        case 'g': { // TBC
            int mode = P0(0, 0);
            if (mode == 3) tabStops_.assign((size_t)cols_, 0);
            else if (mode == 0) {
                int c = std::min(cx_, cols_ - 1);
                if (c >= 0 && c < (int)tabStops_.size()) tabStops_[(size_t)c] = 0;
            }
            break;
        }
        case 'h':
        case 'l': {
            bool on = (finalByte == 'h');
            if (csiPrefix_ == '?') {
                for (int v : params_) setPrivateMode(v, on);
            } else {
                for (int v : params_) {
                    if (v == 4) insertMode_ = on;
                    else if (v == 20) newlineMode_ = on;
                }
            }
            dirty_ = true;
            break;
        }
        case 'm':
            sgrDispatch();
            dirty_ = true;
            break;
        case 'n': { // DSR
            int mode = P0(0, 0);
            if (csiPrefix_ == '?') {
                if (mode == 6) sendBytes(csiReplyCursor());
            } else {
                if (mode == 5) sendBytes("\x1b[0n");
                else if (mode == 6) sendBytes(csiReplyCursor());
            }
            break;
        }
        case 'r': { // DECSTBM
            int top = P(0, 1) - 1;
            int bottom = P(1, rows_) - 1;
            if (top < 0) top = 0;
            if (bottom >= rows_) bottom = rows_ - 1;
            if (top < bottom) {
                scrollTop_ = top;
                scrollBottom_ = bottom;
                cursorHome();
            }
            break;
        }
        case 's': saveCursor(); break;
        case 'u': restoreCursor(); break;
        case 't': break;
        case 'q': break;
        case 'p': break;
        default:
            break;
    }
}

#include "terminal_render.inc"
