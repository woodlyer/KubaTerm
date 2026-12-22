// Fonts, colors and GDI rendering (included by terminal_vt.inc)

void Terminal::Impl::deleteFonts() {
    for (int f = 0; f < 3; ++f) {
        for (int b = 0; b < 2; ++b) {
            if (fonts_[f][b]) {
                DeleteObject(fonts_[f][b]);
                fonts_[f][b] = nullptr;
            }
        }
    }
    if (measureDc_) {
        DeleteDC(measureDc_);
        measureDc_ = nullptr;
    }
    glyphCache_.clear();
}

void Terminal::Impl::loadFonts() {
    deleteFonts();
    measureDc_ = CreateCompatibleDC(nullptr);
    int height = -std::max(8, fontHeight_);
    const wchar_t* faces[3] = {fontName_.c_str(), L"Microsoft YaHei", L"Segoe UI Symbol"};
    for (int f = 0; f < 3; ++f) {
        for (int b = 0; b < 2; ++b) {
            LOGFONTW lf{};
            lf.lfHeight = height;
            lf.lfWeight = b ? FW_BOLD : FW_NORMAL;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfQuality = CLEARTYPE_QUALITY;
            lf.lfOutPrecision = OUT_TT_PRECIS;
            lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
            lf.lfPitchAndFamily = (f == 0) ? (FIXED_PITCH | FF_MODERN) : (DEFAULT_PITCH | FF_DONTCARE);
            wcsncpy(lf.lfFaceName, faces[f], LF_FACESIZE - 1);
            lf.lfFaceName[LF_FACESIZE - 1] = 0;
            fonts_[f][b] = CreateFontIndirectW(&lf);
            if (f == 0 && b == 0) primaryLf_ = lf;
        }
    }
    HDC dc = measureDc_;
    HGDIOBJ old = SelectObject(dc, fonts_[0][0]);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SIZE sz{};
    GetTextExtentPoint32W(dc, L"M", 1, &sz);
    SelectObject(dc, old);
    cellH_ = std::max(8, (int)tm.tmHeight + 2);
    cellW_ = (int)sz.cx;
    if (cellW_ < 4) cellW_ = std::max(4, (int)tm.tmAveCharWidth);
    if (cellW_ < 4) cellW_ = 8;
    glyphCache_.clear();
}

HBRUSH Terminal::Impl::getBrush(uint32_t rgb) {
    auto it = brushes_.find(rgb);
    if (it != brushes_.end()) return it->second;
    HBRUSH br = CreateSolidBrush(RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    brushes_[rgb] = br;
    return br;
}

void Terminal::Impl::clearBrushes() {
    for (auto& kv : brushes_) {
        if (kv.second) DeleteObject(kv.second);
    }
    brushes_.clear();
}

int Terminal::Impl::cpToWide(uint32_t cp, wchar_t* out) {
    if (cp <= 0xFFFF) {
        out[0] = (wchar_t)cp;
        return 1;
    }
    cp -= 0x10000;
    out[0] = (wchar_t)(0xD800 + (cp >> 10));
    out[1] = (wchar_t)(0xDC00 + (cp & 0x3FF));
    return 2;
}

int Terminal::Impl::familyFor(uint32_t cp) {
    if (cp < 0x80) return 0;
    auto it = glyphCache_.find(cp);
    if (it != glyphCache_.end()) return it->second;
    int res = 0;
    if (measureDc_ && fonts_[0][0]) {
        wchar_t wb[3];
        int n = cpToWide(cp, wb);
        WORD idx[3] = {0};
        auto hasGlyph = [&](HFONT font) -> bool {
            if (!font) return false;
            HGDIOBJ old = SelectObject(measureDc_, font);
            memset(idx, 0, sizeof(idx));
            GetGlyphIndicesW(measureDc_, wb, n, idx, GGI_MARK_NONEXISTING_GLYPHS);
            SelectObject(measureDc_, old);
            return idx[0] != 0xFFFF;
        };
        if (!hasGlyph(fonts_[0][0])) {
            if (hasGlyph(fonts_[1][0])) res = 1;
            else res = 2;
        }
    }
    glyphCache_[cp] = res;
    return res;
}

void Terminal::Impl::normalizeSelection(int& l1, int& c1, int& l2, int& c2) const {
    l1 = selAnchorLine_;
    c1 = selAnchorCol_;
    l2 = selEndLine_;
    c2 = selEndCol_;
    if (l1 > l2 || (l1 == l2 && c1 > c2)) {
        std::swap(l1, l2);
        std::swap(c1, c2);
    }
}

bool Terminal::Impl::cellSelected(int lineIdx, int col) const {
    if (!hasSelection_) return false;
    int l1, c1, l2, c2;
    normalizeSelection(l1, c1, l2, c2);
    if (lineIdx < l1 || lineIdx > l2) return false;
    if (lineIdx == l1 && col < c1) return false;
    if (lineIdx == l2 && col > c2) return false;
    return true;
}

bool Terminal::Impl::cursorHereAt(int lineIdx, int col) const {
    if (!cursorVisible_ || !focused_ || !cursorOn_ || imeComposing_) return false;
    if (scrollOffset_ != 0) return false;
    if (cy_ < 0 || cy_ >= rows_) return false;
    int curLine = (int)scrollback_.size() + cy_;
    int curCol = std::min(cx_, cols_ - 1);
    return lineIdx == curLine && col == curCol;
}

void Terminal::Impl::computeCellColors(int lineIdx, int col, const Cell& cell,
                                       uint32_t& fg, uint32_t& bg, bool& cursorHere) const {
    fg = cell.fg;
    bg = cell.bg;
    cursorHere = false;
    if (cell.flags & CF_INVERSE) std::swap(fg, bg);
    if (cellSelected(lineIdx, col)) bg = kSelBg;
    if (cursorHereAt(lineIdx, col)) {
        cursorHere = true;
        std::swap(fg, bg);
    }
    if (cell.flags & CF_DIM) fg = ((fg >> 1) & 0x7F7F7F);
}

void Terminal::Impl::drawComposition(HDC dc, const RECT& rc) {
    if (imeComp_.empty()) return;
    int x = padX_ + std::min(cx_, cols_ - 1) * cellW_;
    int y = padY_ + std::min(cy_, rows_ - 1) * cellH_;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    SetBkMode(dc, TRANSPARENT);
    for (size_t i = 0; i < imeComp_.size();) {
        uint32_t cp = (uint32_t)imeComp_[i];
        size_t adv = 1;
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < imeComp_.size()) {
            uint32_t lo = (uint32_t)imeComp_[i + 1];
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                adv = 2;
            }
        }
        i += adv;
        int w = CodepointWidth(cp);
        if (w <= 0) w = 1;
        if (x + w * cellW_ > rc.right - padX_) break;
        if (y + cellH_ > rc.bottom) break;
        RECT r{x, y, x + w * cellW_, y + cellH_};
        FillRect(dc, &r, getBrush(0x1F4E79));
        int fam = familyFor(cp);
        SelectObject(dc, fonts_[fam][0]);
        SetTextColor(dc, RGB(255, 255, 255));
        wchar_t wb[3];
        int n = cpToWide(cp, wb);
        SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
        int tx = x;
        if (w == 2 && fam != 0) {
            SIZE sz{};
            GetTextExtentPoint32W(dc, wb, n, &sz);
            tx = x + (2 * cellW_ - (int)sz.cx) / 2;
            if (tx < x) tx = x;
        }
        ExtTextOutW(dc, tx, y + 1, 0, nullptr, wb, n, nullptr);
        RECT ur{x, y + cellH_ - 2, x + w * cellW_, y + cellH_ - 1};
        FillRect(dc, &ur, getBrush(0xFFFFFF));
        x += w * cellW_;
    }
}

void Terminal::Impl::paint(HDC target, const RECT& rc) {
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;

    HDC mem = CreateCompatibleDC(target);
    HBITMAP bmp = CreateCompatibleBitmap(target, W, H);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    SetBkMode(mem, TRANSPARENT);

    RECT full{0, 0, W, H};
    FillRect(mem, &full, getBrush(kDefBg));

    int sb = (int)scrollback_.size();
    int visibleTop = sb - scrollOffset_;
    if (visibleTop < 0) visibleTop = 0;
    if (visibleTop > sb) visibleTop = sb;

    Cell blank = blankCell(kDefBg);

    for (int r = 0; r < rows_; ++r) {
        int lineIdx = visibleTop + r;
        Row* row = combinedRow(lineIdx);
        int y = padY_ + r * cellH_;
        if (y >= H) break;
        if (!row) continue;

        // Background runs
        int c = 0;
        while (c < cols_) {
            const Cell& cell = (c < (int)row->cells.size()) ? row->cells[(size_t)c] : blank;
            uint32_t fg, bg;
            bool cur;
            computeCellColors(lineIdx, c, cell, fg, bg, cur);
            uint32_t runBg = bg;
            int c2 = c + 1;
            while (c2 < cols_) {
                const Cell& cell2 = (c2 < (int)row->cells.size()) ? row->cells[(size_t)c2] : blank;
                uint32_t f2, b2;
                bool cu2;
                computeCellColors(lineIdx, c2, cell2, f2, b2, cu2);
                if (b2 != runBg) break;
                ++c2;
            }
            RECT rr{padX_ + c * cellW_, y, padX_ + c2 * cellW_, y + cellH_};
            FillRect(mem, &rr, getBrush(runBg));
            c = c2;
        }

        // Text
        int maxCell = std::min(cols_, (int)row->cells.size());
        for (int c = 0; c < maxCell; ++c) {
            const Cell& cell = row->cells[(size_t)c];
            if (cell.width == 0) continue;
            if (cell.ch == 0) continue;
            if (cell.ch == ' ' && cell.comb == 0) continue;
            uint32_t fg, bg;
            bool cur;
            computeCellColors(lineIdx, c, cell, fg, bg, cur);
            if (cell.flags & CF_HIDDEN) continue;
            if (fg == bg) continue;

            int fam = familyFor(cell.ch);
            int bold = (cell.flags & CF_BOLD) ? 1 : 0;
            SelectObject(mem, fonts_[fam][bold]);
            SetTextColor(mem, RGB((fg >> 16) & 0xFF, (fg >> 8) & 0xFF, fg & 0xFF));

            wchar_t wb[4];
            int n = cpToWide(cell.ch, wb);
            if (cell.comb && n < 3) n += cpToWide(cell.comb, wb + n);

            int x = padX_ + c * cellW_;
            int tx = x;
            SetTextAlign(mem, TA_LEFT | TA_TOP | TA_NOUPDATECP);
            if (cell.width == 2) {
                SIZE sz{};
                GetTextExtentPoint32W(mem, wb, n, &sz);
                tx = x + (2 * cellW_ - (int)sz.cx) / 2;
                if (tx < x) tx = x;
            }
            ExtTextOutW(mem, tx, y + 1, 0, nullptr, wb, n, nullptr);

            if (cell.flags & CF_UNDERLINE) {
                RECT ur{x, y + cellH_ - 2, x + (int)cell.width * cellW_, y + cellH_ - 1};
                FillRect(mem, &ur, getBrush(fg));
            }
        }
    }

    drawComposition(mem, rc);

    BitBlt(target, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}
