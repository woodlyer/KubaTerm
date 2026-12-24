// Direct2D + DirectWrite GPU-accelerated terminal renderer (included by terminal.cpp)

namespace {

ID2D1Factory* GetD2DFactory() {
    static ID2D1Factory* factory = []() -> ID2D1Factory* {
        ID2D1Factory* f = nullptr;
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &f);
        return f;
    }();
    return factory;
}

IDWriteFactory* GetDWriteFactory() {
    static IDWriteFactory* factory = []() -> IDWriteFactory* {
        IDWriteFactory* f = nullptr;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(&f));
        return f;
    }();
    return factory;
}

template <typename T>
void SafeRelease(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

inline D2D1_COLOR_F ColorFromU32(uint32_t rgb, float a = 1.0f) {
    return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.0f,
                        ((rgb >> 8) & 0xFF) / 255.0f,
                        (rgb & 0xFF) / 255.0f,
                        a);
}

inline bool IsCjkCodepoint(uint32_t cp) {
    return (cp >= 0x2E80 && cp <= 0x9FFF) ||
           (cp >= 0xAC00 && cp <= 0xD7AF) ||
           (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE10 && cp <= 0xFE6F) ||
           (cp >= 0xFF00 && cp <= 0xFFEF) ||
           (cp >= 0x20000 && cp <= 0x2FA1F);
}

uint32_t ResolveStyleColor(const gvt::StyleColor& sc, const gvt::RenderColors& colors, uint32_t fallback) {
    if (sc.tag == gvt::StyleColorRgb) {
        return ((uint32_t)sc.v0 << 16) | ((uint32_t)sc.v1 << 8) | (uint32_t)sc.v2;
    }
    if (sc.tag == gvt::StyleColorPalette) {
        return colors.paletteColor(sc.v0);
    }
    return fallback;
}

} // namespace

void Terminal::Impl::discardRenderTarget() {
    SafeRelease(brush_);
    SafeRelease(rt_);
}

bool Terminal::Impl::ensureRenderTarget() {
    if (rt_) return true;
    if (!hwnd_) return false;
    ID2D1Factory* factory = GetD2DFactory();
    if (!factory) return false;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    UINT w = (UINT)std::max(1L, rc.right - rc.left);
    UINT h = (UINT)std::max(1L, rc.bottom - rc.top);

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        96.0f, 96.0f);
    D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd_, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_IMMEDIATELY);

    HRESULT hr = factory->CreateHwndRenderTarget(rtProps, hwndProps, &rt_);
    if (FAILED(hr) || !rt_) return false;
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

    // Match Windows Terminal's crisp light-on-dark DirectWrite rendering parameters:
    // enhancedContrast + symmetric ClearType prevents thin/washed-out CJK horizontal strokes.
    if (IDWriteFactory* dw = GetDWriteFactory()) {
        IDWriteRenderingParams* defParams = nullptr;
        IDWriteRenderingParams* customParams = nullptr;
        if (SUCCEEDED(dw->CreateRenderingParams(&defParams)) && defParams) {
            DWRITE_PIXEL_GEOMETRY geom = defParams->GetPixelGeometry();
            if (geom == DWRITE_PIXEL_GEOMETRY_FLAT) geom = DWRITE_PIXEL_GEOMETRY_RGB;
            if (SUCCEEDED(dw->CreateCustomRenderingParams(
                    1.8f,                                           // gamma (brighter light-on-dark strokes)
                    0.85f,                                          // enhancedContrast (solid CJK strokes)
                    1.0f,                                           // clearTypeLevel
                    geom,
                    DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL_SYMMETRIC,
                    &customParams)) && customParams) {
                rt_->SetTextRenderingParams(customParams);
                customParams->Release();
            }
            defParams->Release();
        }
    }

    hr = rt_->CreateSolidColorBrush(ColorFromU32(kDefFg), &brush_);
    if (FAILED(hr) || !brush_) {
        discardRenderTarget();
        return false;
    }
    return true;
}

void Terminal::Impl::clearGlyphLayouts() {
    for (auto& kv : glyphLayouts_) {
        if (kv.second) kv.second->Release();
    }
    glyphLayouts_.clear();
}

void Terminal::Impl::deleteFonts() {
    clearGlyphLayouts();
    SafeRelease(fmtNormal_);
    SafeRelease(fmtBold_);
    SafeRelease(fmtItalic_);
    SafeRelease(fmtCjkNormal_);
    SafeRelease(fmtCjkBold_);
}

IDWriteTextLayout* Terminal::Impl::getGlyphLayout(wchar_t ch, IDWriteTextFormat* fmt) {
    if (!fmt) return nullptr;
    uint64_t key = ((uint64_t)(uintptr_t)fmt * 1315423911ULL) ^ (uint64_t)(uint16_t)ch;
    auto it = glyphLayouts_.find(key);
    if (it != glyphLayouts_.end()) return it->second;
    IDWriteFactory* dw = GetDWriteFactory();
    if (!dw) return nullptr;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dw->CreateTextLayout(&ch, 1, fmt, (float)(cellW_ + 2), (float)std::max(8, cellH_), &layout)) || !layout)
        return nullptr;
    glyphLayouts_[key] = layout;
    return layout;
}

void Terminal::Impl::loadFonts() {
    deleteFonts();
    IDWriteFactory* dw = GetDWriteFactory();
    if (!dw) return;

    float pxSize = (float)std::max(8, MulDiv(std::max(8, fontHeight_), (int)dpi_, 96));
    // Keep primaryLf_ populated for IME candidate font hint
    memset(&primaryLf_, 0, sizeof(primaryLf_));
    primaryLf_.lfHeight = -(LONG)pxSize;
    primaryLf_.lfWeight = FW_NORMAL;
    primaryLf_.lfCharSet = DEFAULT_CHARSET;
    primaryLf_.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy(primaryLf_.lfFaceName, fontName_.c_str(), LF_FACESIZE - 1);

    auto makeFmt = [&](const wchar_t* face, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STYLE style, float size) -> IDWriteTextFormat* {
        IDWriteTextFormat* fmt = nullptr;
        dw->CreateTextFormat(face, nullptr, weight, style, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", &fmt);
        if (fmt) {
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        }
        return fmt;
    };

    fmtNormal_ = makeFmt(fontName_.c_str(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, pxSize);
    fmtBold_ = makeFmt(fontName_.c_str(), DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, pxSize);
    fmtItalic_ = makeFmt(fontName_.c_str(), DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_ITALIC, pxSize);
    // Full integer em size for Microsoft YaHei so horizontal strokes snap crisply to pixels
    float cjkSize = pxSize;
    fmtCjkNormal_ = makeFmt(L"Microsoft YaHei", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, cjkSize);
    fmtCjkBold_ = makeFmt(L"Microsoft YaHei", DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, cjkSize);

    // Measure monospace cell dimensions cleanly
    cellW_ = std::max(4, (int)(pxSize * 0.55f + 0.5f));
    cellH_ = std::max(8, (int)(pxSize * 1.32f + 0.5f));
    if (fmtNormal_) {
        IDWriteTextLayout* layout = nullptr;
        if (SUCCEEDED(dw->CreateTextLayout(L"MMMMMMMMMM", 10, fmtNormal_, 1000.0f, 1000.0f, &layout)) && layout) {
            DWRITE_TEXT_METRICS tm{};
            if (SUCCEEDED(layout->GetMetrics(&tm))) {
                int w = (int)(tm.width / 10.0f + 0.5f);
                int h = (int)(tm.height + 3.0f);
                if (w >= 4) cellW_ = w;
                if (h >= 8) cellH_ = h;
            }
            layout->Release();
        }
    }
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

void Terminal::Impl::drawComposition(const RECT& rc) {
    if (imeComp_.empty() || !rt_ || !brush_) return;
    float x = (float)(padX_ + std::min(curX_, std::max(0, cols_ - 1)) * cellW_);
    float y = (float)(padY_ + std::min(curY_, std::max(0, rows_ - 1)) * cellH_);
    if (x < 0) x = 0;
    if (y < 0) y = 0;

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
        wchar_t wb[3];
        int n = cpToWide(cp, wb);
        i += adv;
        int w = CodepointWidth(cp);
        if (w <= 0) w = 1;
        float cw = (float)(w * cellW_);
        if (x + cw > (float)(rc.right - padX_)) break;
        if (y + cellH_ > (float)rc.bottom) break;

        brush_->SetColor(ColorFromU32(0x1F4E79));
        rt_->FillRectangle(D2D1::RectF(x, y, x + cw, y + (float)cellH_), brush_);

        IDWriteTextFormat* fmt = (w == 2 || IsCjkCodepoint(cp))
                                     ? (fmtCjkNormal_ ? fmtCjkNormal_ : fmtNormal_)
                                     : fmtNormal_;
        if (fmt) {
            brush_->SetColor(ColorFromU32(0xFFFFFF));
            D2D1_RECT_F tr = D2D1::RectF(x, y, x + cw, y + (float)cellH_);
            rt_->DrawText(wb, (UINT32)n, fmt, tr, brush_, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        brush_->SetColor(ColorFromU32(0xFFFFFF));
        rt_->FillRectangle(D2D1::RectF(x, y + (float)cellH_ - 2.0f, x + cw, y + (float)cellH_ - 1.0f), brush_);
        x += cw;
    }
}

void Terminal::Impl::paint(const RECT& rc) {
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;
    if (!ensureRenderTarget()) return;

    uint32_t defBg = kDefBg;
    uint32_t defFg = kDefFg;

    rt_->BeginDraw();

    if (!term_ || !vt_ || !renderState_) {
        rt_->Clear(ColorFromU32(defBg));
        HRESULT hr = rt_->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET) discardRenderTarget();
        return;
    }

    vt_->render_state_update(renderState_, term_);

    uint16_t rCols = 0, rRows = 0;
    gvt::RenderColors colors{};
    colors.size = sizeof(colors);
    gvt::RenderCursor cursor{};
    cursor.size = sizeof(cursor);
    vt_->render_state_get(renderState_, gvt::RenderDataCols, &rCols);
    vt_->render_state_get(renderState_, gvt::RenderDataRows, &rRows);
    vt_->render_state_get(renderState_, gvt::RenderDataColors, &colors);
    vt_->render_state_get(renderState_, gvt::RenderDataCursor, &cursor);

    defBg = colors.background.toU32();
    defFg = colors.foreground.toU32();
    if (cursor.viewport_has_value) {
        curX_ = cursor.viewport_x;
        curY_ = cursor.viewport_y;
    }
    curBlink_ = (cursor.blinking != 0);

    rt_->Clear(ColorFromU32(defBg));

    bool showCursor = (cursor.visible != 0 && cursor.viewport_has_value != 0 &&
                       focused_ && cursorOn_ && !imeComposing_);
    uint32_t cursorColor = colors.cursor_has_value ? colors.cursor.toU32() : defFg;

    intptr_t it = rowIter_;
    vt_->render_state_get(renderState_, gvt::RenderDataRowIterator, &it);

    if (lineBuf_.size() < (size_t)std::max<uint16_t>(1, rCols)) {
        lineBuf_.resize((size_t)std::max<uint16_t>(1, rCols));
    }

    const int keys[3] = {gvt::CellDataGraphemesBuf, gvt::CellDataStyle, gvt::CellDataSelected};
    uint32_t cpBuf[16];
    std::wstring runText;
    runText.reserve((size_t)rCols + 8);

    std::vector<uint8_t> rowSel((size_t)std::max<uint16_t>(1, rCols), 0);
    int r = 0;
    while (vt_->row_iterator_next(it)) {
        float y = (float)(padY_ + r * cellH_);
        if (y >= (float)H) break;
        float yBot = y + (float)cellH_;

        intptr_t cells = rowCells_;
        vt_->row_get(it, gvt::RowDataCells, &cells);

        int c = 0;
        while (c < (int)rCols && vt_->row_cells_next(cells)) {
            gvt::CodepointBuffer cb{cpBuf, 16, 0};
            gvt::Style st{};
            uint8_t sel = 0;
            void* vals[3] = {&cb, &st, &sel};
            vt_->row_cells_get_multi(cells, 3, keys, vals, nullptr);

            uint32_t fg = ResolveStyleColor(st.fg, colors, defFg);
            uint32_t bg = ResolveStyleColor(st.bg, colors, defBg);
            if (st.flags & gvt::StyleFlagInverse) std::swap(fg, bg);
            if (sel) bg = selBg_;
            if (showCursor && r == cursor.viewport_y && c == cursor.viewport_x && cursor.visual_style == 0) {
                fg = defBg;
                bg = cursorColor;
            }
            if (st.flags & gvt::StyleFlagFaint) fg = ((fg >> 1) & 0x7F7F7F);
            if ((size_t)c < rowSel.size()) rowSel[(size_t)c] = sel;

            DrawCell& dc = lineBuf_[(size_t)c];
            dc.fg = fg;
            dc.bg = bg;
            dc.flags = st.flags;
            dc.textLen = 0;
            dc.firstCp = 0;
            dc.width = 1;
            if (cb.len > 0) {
                dc.firstCp = cpBuf[0];
                int w = CodepointWidth(cpBuf[0]);
                dc.width = (w == 2) ? 2 : 1;
                size_t nCp = std::min<size_t>(cb.len, 16);
                for (size_t k = 0; k < nCp && dc.textLen + 2 <= 16; ++k) {
                    dc.textLen += cpToWide(cpBuf[k], dc.text + dc.textLen);
                }
            }
            ++c;
        }

        // 0) Custom output highlight rules (cached per row text; only re-run regex when row text changes)
        if (!highlights_.empty() && c > 0) {
            std::wstring rowText((size_t)c, L' ');
            for (int i = 0; i < c; ++i) {
                const DrawCell& dc = lineBuf_[(size_t)i];
                if (dc.textLen > 0 && dc.firstCp <= 0xFFFF) {
                    rowText[(size_t)i] = (wchar_t)dc.firstCp;
                }
            }
            auto cacheIt = hlCache_.find(rowText);
            if (cacheIt == hlCache_.end()) {
                std::vector<HlColStyle> styles((size_t)c);
                for (const auto& rule : highlights_) {
                    std::wsregex_iterator itm(rowText.begin(), rowText.end(), rule.re);
                    std::wsregex_iterator end;
                    for (; itm != end; ++itm) {
                        size_t pos = (size_t)itm->position();
                        size_t len = (size_t)itm->length();
                        if (itm->size() > 1 && (*itm)[1].matched) {
                            pos = (size_t)(*itm).position(1);
                            len = (size_t)(*itm).length(1);
                        }
                        if (len == 0) continue;
                        size_t last = std::min<size_t>((size_t)c, pos + len);
                        for (size_t i = pos; i < last; ++i) {
                            HlColStyle& hs = styles[i];
                            hs.fg = rule.fg; hs.hasFg = true;
                            if (rule.hasBg) { hs.bg = rule.bg; hs.hasBg = true; }
                            if (rule.underline) hs.underline = true;
                        }
                    }
                }
                if (hlCache_.size() > 512) hlCache_.clear();
                cacheIt = hlCache_.emplace(rowText, std::move(styles)).first;
            }
            const auto& styles = cacheIt->second;
            for (int i = 0; i < c && i < (int)styles.size(); ++i) {
                const HlColStyle& hs = styles[(size_t)i];
                if (!hs.hasFg && !hs.hasBg && !hs.underline) continue;
                DrawCell& dc = lineBuf_[(size_t)i];
                bool isCursor = showCursor && r == cursor.viewport_y &&
                                i == cursor.viewport_x && cursor.visual_style == 0;
                if (isCursor) continue;
                if (hs.hasFg) dc.fg = hs.fg;
                bool isSel = (i < (int)rowSel.size() && rowSel[(size_t)i] != 0);
                if (hs.hasBg && !isSel) dc.bg = hs.bg;
                if (hs.underline) dc.flags |= (1u << gvt::StyleUnderlineShift);
            }
        }

        // 1) Batched background runs
        int col = 0;
        while (col < c) {
            uint32_t runBg = lineBuf_[(size_t)col].bg;
            int col2 = col + 1;
            while (col2 < c && lineBuf_[(size_t)col2].bg == runBg) ++col2;
            if (runBg != defBg) {
                brush_->SetColor(ColorFromU32(runBg));
                rt_->FillRectangle(D2D1::RectF((float)(padX_ + col * cellW_), y,
                                               (float)(padX_ + col2 * cellW_), yBot),
                                   brush_);
            }
            col = col2;
        }

        // 2) Batched narrow text runs using fixed grid advances, plus single-cell wide/emoji glyphs
        col = 0;
        uint32_t lastBrushColor = 0xFFFFFFFFu;
        while (col < c) {
            const DrawCell& dc = lineBuf_[(size_t)col];
            if ((dc.flags & gvt::StyleFlagInvisible) || dc.textLen == 0 ||
                (dc.textLen == 1 && dc.firstCp == ' ')) {
                ++col;
                continue;
            }
            bool narrow = (dc.width == 1 && dc.textLen == 1 && dc.firstCp < 0x2E80 && !IsCjkCodepoint(dc.firstCp));
            if (narrow) {
                uint32_t runFg = dc.fg;
                uint16_t runStyle = dc.flags & (gvt::StyleFlagBold | gvt::StyleFlagItalic);
                int startCol = col;
                runText.clear();
                while (col < c) {
                    const DrawCell& cur = lineBuf_[(size_t)col];
                    if (cur.flags & gvt::StyleFlagInvisible) break;
                    if (cur.textLen == 0 || (cur.textLen == 1 && cur.firstCp == ' ')) {
                        runText.push_back(L' ');
                        ++col;
                        continue;
                    }
                    bool ok = (cur.width == 1 && cur.textLen == 1 &&
                               cur.firstCp < 0x2E80 && !IsCjkCodepoint(cur.firstCp) &&
                               cur.fg == runFg &&
                               (cur.flags & (gvt::StyleFlagBold | gvt::StyleFlagItalic)) == runStyle);
                    if (!ok) break;
                    runText.push_back(cur.text[0]);
                    ++col;
                }
                while (!runText.empty() && runText.back() == L' ') runText.pop_back();
                if (!runText.empty()) {
                    IDWriteTextFormat* fmt = (runStyle & gvt::StyleFlagBold) ? fmtBold_
                                           : (runStyle & gvt::StyleFlagItalic) ? fmtItalic_
                                                                               : fmtNormal_;
                    IDWriteFactory* dw = GetDWriteFactory();
                    if (fmt && dw) {
                        IDWriteTextLayout* layout = nullptr;
                        float layoutW = (float)((int)runText.size() * cellW_ + 4);
                        if (SUCCEEDED(dw->CreateTextLayout(runText.c_str(), (UINT32)runText.size(), fmt,
                                                          layoutW, (float)std::max(8, cellH_), &layout)) && layout) {
                            IDWriteTextLayout1* layout1 = nullptr;
                            if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1), (void**)&layout1)) && layout1) {
                                DWRITE_TEXT_RANGE range{0, (UINT32)runText.size()};
                                layout1->SetCharacterSpacing(0.0f, 0.0f, (float)cellW_, range);
                            }
                            if (runFg != lastBrushColor) {
                                brush_->SetColor(ColorFromU32(runFg));
                                lastBrushColor = runFg;
                            }
                            float x0 = (float)(padX_ + startCol * cellW_);
                            rt_->DrawTextLayout(D2D1::Point2F(x0, y), layout, brush_, D2D1_DRAW_TEXT_OPTIONS_NONE);
                            if (layout1) layout1->Release();
                            layout->Release();
                        }
                    }
                }
                continue;
            }
            bool useCjk = (dc.width == 2 || IsCjkCodepoint(dc.firstCp));
            IDWriteTextFormat* fmt = nullptr;
            if (useCjk) {
                fmt = (dc.flags & gvt::StyleFlagBold) ? fmtCjkBold_ : fmtCjkNormal_;
            } else {
                fmt = (dc.flags & gvt::StyleFlagBold) ? fmtBold_
                    : (dc.flags & gvt::StyleFlagItalic) ? fmtItalic_
                                                        : fmtNormal_;
            }
            if (!fmt) fmt = fmtNormal_;
            if (fmt) {
                if (dc.fg != lastBrushColor) {
                    brush_->SetColor(ColorFromU32(dc.fg));
                    lastBrushColor = dc.fg;
                }
                float x0 = (float)(padX_ + col * cellW_);
                float spanW = (float)(dc.width * cellW_);
                DWRITE_TEXT_ALIGNMENT prevAlign = fmt->GetTextAlignment();
                if (dc.width == 2) fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                rt_->DrawText(dc.text, (UINT32)dc.textLen, fmt,
                              D2D1::RectF(x0, y, x0 + spanW, yBot), brush_,
                              D2D1_DRAW_TEXT_OPTIONS_NONE);
                if (dc.width == 2) fmt->SetTextAlignment(prevAlign);
            }
            ++col;
        }

        // 3) Underlines & strikethrough
        for (int k = 0; k < c; ++k) {
            const DrawCell& dc = lineBuf_[(size_t)k];
            if (dc.flags & gvt::StyleFlagInvisible) continue;
            if ((dc.flags & gvt::StyleUnderlineMask) != 0) {
                float x0 = (float)(padX_ + k * cellW_);
                brush_->SetColor(ColorFromU32(dc.fg));
                rt_->FillRectangle(D2D1::RectF(x0, yBot - 2.0f, x0 + (float)(dc.width * cellW_), yBot - 1.0f), brush_);
            }
            if (dc.flags & gvt::StyleFlagStrikethrough) {
                float x0 = (float)(padX_ + k * cellW_);
                float mid = y + (float)(cellH_ / 2);
                brush_->SetColor(ColorFromU32(dc.fg));
                rt_->FillRectangle(D2D1::RectF(x0, mid, x0 + (float)(dc.width * cellW_), mid + 1.0f), brush_);
            }
        }
        ++r;
    }

    // Non-block cursors (bar / underline)
    if (showCursor && cursor.visual_style != 0) {
        float cx = (float)(padX_ + cursor.viewport_x * cellW_);
        float cy = (float)(padY_ + cursor.viewport_y * cellH_);
        brush_->SetColor(ColorFromU32(cursorColor));
        if (cursor.visual_style == 1) {
            rt_->FillRectangle(D2D1::RectF(cx, cy, cx + 2.0f, cy + (float)cellH_), brush_);
        } else {
            rt_->FillRectangle(D2D1::RectF(cx, cy + (float)cellH_ - 2.0f, cx + (float)cellW_, cy + (float)cellH_), brush_);
        }
    }

    vt_->render_state_clean(renderState_);

    drawComposition(rc);

    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        discardRenderTarget();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}
