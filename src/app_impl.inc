// Message handlers and application entry (included by app.cpp)

static void AppLog(const std::wstring& s) {
    std::wstring path = JoinPathW(ExeDir(), L"KubaTerm.log");
    FILE* f = nullptr;
    _wfopen_s(&f, path.c_str(), L"a, ccs=UTF-8");
    if (f) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fwprintf(f, L"%04d-%02d-%02d %02d:%02d:%02d %ls\n", st.wYear, st.wMonth, st.wDay,
                 st.wHour, st.wMinute, st.wSecond, s.c_str());
        fclose(f);
    }
}

int App::Impl::run(HINSTANCE hInst, int nCmdShow) {
    AppConfig::SetMasterPrompt([](std::wstring& pw) -> bool {
        return ShowPasswordPromptDialog(nullptr, L"KubaTerm",
            Tr(L"此配置已启用主密码保护，请输入主密码：",
               L"This configuration is protected by a master password. Enter the master password:"), pw);
    });
    if (!config.load()) return 1;
    SetUiLanguage(config.language);
    showSftp_ = true;
    sidebarTab_ = 0;
    sftpWidth_ = std::max(200, config.sftpWidth);
    if (!createMain(hInst, nCmdShow)) return 1;
    ParsePrefill();
    if (!prefill_.name.empty() && prefill_.host.empty()) hasPrefill_ = false;
    if (hasPrefill_ && prefill_.name.empty()) {
        prefill_.name = (prefill_.username.empty() ? L"" : prefill_.username + L"@") + prefill_.host;
    }
    if (autoConnect_ && hasPrefill_ && !prefill_.host.empty()) {
        OpenSession(prefill_);
    } else if (hasPrefill_ && !prefill_.host.empty()) {
        SessionConfig out;
        if (ShowSessionsDialog(hwnd_, config, out, &prefill_)) {
            OpenSession(out);
        }
        RefreshSidebar();
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (accel_ && TranslateAcceleratorW(hwnd_, accel_, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

// ===========================================================================
// Left icon rail, quick connect and user sessions sidebar
// ===========================================================================
bool App::Impl::IsSavedSessionConnected(const SessionConfig& sc) const {
    for (const auto& sp : sessions_) {
        if (sp->connected &&
            ToLowerW(sp->cfg.host) == ToLowerW(sc.host) &&
            sp->cfg.port == sc.port &&
            sp->cfg.username == sc.username) {
            return true;
        }
    }
    return false;
}

std::vector<int> App::Impl::FilteredSavedIndices() const {
    std::vector<int> out;
    std::wstring f = ToLowerW(TrimW(quickFilter_));
    for (int i = 0; i < (int)config.sessions.size(); ++i) {
        const auto& s = config.sessions[(size_t)i];
        if (f.empty()) {
            out.push_back(i);
            continue;
        }
        std::wstring hay = ToLowerW(s.name + L" " + s.host + L" " + s.username);
        if (hay.find(f) != std::wstring::npos) out.push_back(i);
    }
    return out;
}

void App::Impl::HandleQuickConnectEnter() {
    std::wstring q = TrimW(quickFilter_);
    if (q.empty()) return;
    auto list = FilteredSavedIndices();
    if (!list.empty()) {
        OpenSession(config.sessions[(size_t)list[0]]);
        SetWindowTextW(quickEdit_, L"");
        return;
    }
    // Parse user@host[:port] or host[:port]
    SessionConfig sc;
    sc.port = 22;
    sc.backspace = config.defaultBackspace;
    sc.showSftp = config.autoSftp;
    std::wstring rest = q;
    size_t at = rest.find_last_of(L'@');
    if (at != std::wstring::npos) {
        sc.username = rest.substr(0, at);
        rest = rest.substr(at + 1);
    }
    size_t colon = rest.rfind(L':');
    if (colon != std::wstring::npos) {
        int p = _wtoi(rest.substr(colon + 1).c_str());
        if (p > 0 && p <= 65535) {
            sc.port = p;
            rest = rest.substr(0, colon);
        }
    }
    sc.host = rest;
    if (sc.host.empty()) return;
    if (sc.username.empty()) sc.name = sc.host;
    // Connect directly: password (if needed) is prompted inside the terminal.
    OpenSession(sc);
    SetWindowTextW(quickEdit_, L"");
}

void App::Impl::PaintRail(HDC dc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(RGB(240, 240, 240));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    RECT border{rc.right - 1, rc.top, rc.right, rc.bottom};
    HBRUSH brd = CreateSolidBrush(RGB(206, 206, 206));
    FillRect(dc, &border, brd);
    DeleteObject(brd);

    auto drawBtn = [&](int idx, int topY, const wchar_t* glyph, COLORREF glyphColor) {
        RECT r{2, topY, rc.right - 2, topY + 34};
        bool active = (showSftp_ && sidebarTab_ == idx);
        if (active) {
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(180, 195, 215));
            HBRUSH wb = CreateSolidBrush(RGB(255, 255, 255));
            HGDIOBJ op = SelectObject(dc, pen);
            HGDIOBJ ob = SelectObject(dc, wb);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, 4, 4);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(wb);
            DeleteObject(pen);
        }
        HFONT f = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_SWISS, L"Segoe UI Symbol");
        HGDIOBJ of = SelectObject(dc, f ? f : uiFont_);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, active ? glyphColor : RGB(120, 128, 138));
        DrawTextW(dc, glyph, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of);
        if (f) DeleteObject(f);
    };

    // Tab 0: Sessions (Gold Star), Tab 1: SFTP (Folder)
    drawBtn(0, 6, L"\u2605", RGB(230, 175, 20));
    drawBtn(1, 46, L"\U0001F4C1", RGB(60, 135, 210));
}

void App::Impl::OnRailClick(int, int y) {
    int target = -1;
    if (y >= 6 && y <= 40) target = 0;
    else if (y >= 46 && y <= 80) target = 1;
    if (target < 0) return;
    if (showSftp_ && sidebarTab_ == target) {
        // Clicking the active rail icon collapses the side pane (rail stays visible).
        showSftp_ = false;
    } else {
        showSftp_ = true;
        sidebarTab_ = target;
        if (target == 1) {
            Session* a = ActiveSession();
            if (a && a->connected && (!a->sftp || !a->sftp->isRunning())) {
                a->wantSftp = true;
                StartSftp(a);
            }
        }
    }
    Layout();
}

void App::Impl::PaintSessionsList(HDC dc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    RECT rBorder{rc.right - 1, rc.top, rc.right, rc.bottom};
    HBRUSH rb = CreateSolidBrush(RGB(210, 210, 210));
    FillRect(dc, &rBorder, rb);
    DeleteObject(rb);

    HGDIOBJ oldFont = SelectObject(dc, uiFont_ ? uiFont_ : tabFont_);
    SetBkMode(dc, TRANSPARENT);

    // Header: "User sessions"
    RECT hdr{8, 6, rc.right - 6, 28};
    SetTextColor(dc, RGB(40, 48, 60));
    DrawTextW(dc, Tr(L"用户会话", L"User sessions"), -1, &hdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    auto items = FilteredSavedIndices();
    int y = 30;
    const int rowH = 24;
    if (items.empty()) {
        RECT emptyR{16, y + 6, rc.right - 8, y + 48};
        SetTextColor(dc, RGB(130, 138, 148));
        DrawTextW(dc, L"No saved sessions.\nClick + or right-click to add.", -1, &emptyR, DT_LEFT | DT_WORDBREAK);
    }
    for (int idx : items) {
        if (y >= rc.bottom) break;
        const auto& sc = config.sessions[(size_t)idx];
        bool sel = (idx == selectedSavedIdx_);
        bool conn = IsSavedSessionConnected(sc);

        RECT rowR{4, y, rc.right - 4, y + rowH};
        if (sel) {
            HBRUSH sb = CreateSolidBrush(RGB(0, 120, 215));
            FillRect(dc, &rowR, sb);
            DeleteObject(sb);
        }

        // Small gold SSH key badge
        RECT badge{16, y + 5, 30, y + 19};
        HBRUSH kb = CreateSolidBrush(RGB(34, 38, 46));
        FillRect(dc, &badge, kb);
        DeleteObject(kb);
        SetTextColor(dc, RGB(240, 195, 45));
        DrawTextW(dc, L">_", 2, &badge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        std::wstring label = sc.name;
        if (label.empty()) {
            label = sc.host + (sc.username.empty() ? L"" : (L" (" + sc.username + L")"));
        }
        RECT textR{36, y, rc.right - (conn ? 24 : 8), y + rowH};
        SetTextColor(dc, sel ? RGB(255, 255, 255) : RGB(30, 30, 30));
        DrawTextW(dc, label.c_str(), (int)label.size(), &textR,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        if (conn) {
            HBRUSH gb = CreateSolidBrush(RGB(46, 204, 113));
            HPEN gp = CreatePen(PS_SOLID, 1, RGB(46, 204, 113));
            HGDIOBJ op = SelectObject(dc, gp);
            HGDIOBJ ob = SelectObject(dc, gb);
            Ellipse(dc, rc.right - 18, y + 8, rc.right - 10, y + 16);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(gb);
            DeleteObject(gp);
        }
        y += rowH;
    }
    SelectObject(dc, oldFont);
}

void App::Impl::OnSessionsClick(int x, int y, bool dblClick, bool rightClick) {
    auto items = FilteredSavedIndices();
    int hitIdx = -1;
    if (y >= 30) {
        int pos = (y - 30) / 24;
        if (pos >= 0 && pos < (int)items.size()) hitIdx = items[(size_t)pos];
    }
    selectedSavedIdx_ = hitIdx;
    RefreshSidebar();

    if (dblClick && hitIdx >= 0) {
        OpenSession(config.sessions[(size_t)hitIdx]);
        return;
    }
    if (rightClick) {
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        if (hitIdx >= 0) {
            AppendMenuW(menu, MF_STRING, 1, Tr(L"连接", L"Connect"));
            AppendMenuW(menu, MF_STRING, 2, Tr(L"编辑会话...", L"Edit session..."));
            AppendMenuW(menu, MF_STRING, 3, Tr(L"删除会话", L"Delete session"));
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        AppendMenuW(menu, MF_STRING, 4, Tr(L"新建会话...", L"New session..."));
        POINT pt{x, y};
        ClientToScreen(sessionsWnd_, &pt);
        SetForegroundWindow(hwnd_);
        int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_, nullptr);
        DestroyMenu(menu);
        if (cmd == 1 && hitIdx >= 0) {
            OpenSession(config.sessions[(size_t)hitIdx]);
        } else if (cmd == 2 && hitIdx >= 0) {
            SessionConfig out;
            if (ShowSessionsDialog(hwnd_, config, out, &config.sessions[(size_t)hitIdx])) {
                OpenSession(out);
            }
            RefreshSidebar();
        } else if (cmd == 3 && hitIdx >= 0) {
            std::wstring msg = std::wstring(Tr(L"删除已保存会话 \"", L"Delete saved session \"")) + config.sessions[(size_t)hitIdx].name + L"\"?";
            if (MessageBoxW(hwnd_, msg.c_str(), L"KubaTerm", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                config.sessions.erase(config.sessions.begin() + hitIdx);
                selectedSavedIdx_ = -1;
                config.save();
                RefreshSidebar();
            }
        } else if (cmd == 4) {
            MenuNewSession();
        }
    }
}

LRESULT CALLBACK App::Impl::RailWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Impl* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lParam;
        self = (Impl*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    } else {
        self = (Impl*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            if (dc) self->PaintRail(dc, rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            self->OnRailClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK App::Impl::SessionsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Impl* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lParam;
        self = (Impl*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    } else {
        self = (Impl*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            if (dc) self->PaintSessionsList(dc, rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            self->OnSessionsClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false, false);
            return 0;
        case WM_LBUTTONDBLCLK:
            self->OnSessionsClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), true, false);
            return 0;
        case WM_RBUTTONUP:
            self->OnSessionsClick(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false, true);
            return 0;
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK App::Impl::QuickEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = (Impl*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (self && msg == WM_KEYDOWN && wParam == VK_RETURN) {
        self->HandleQuickConnectEnter();
        return 0;
    }
    if (self && self->origQuickProc_) return CallWindowProcW(self->origQuickProc_, hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void App::Impl::OnPasswordPrompt(PasswordPrompt* p) {
    if (!p) return;
    Session* s = FindSession(p->sessionId);
    if (!s || !s->term || !s->term->hwnd()) {
        p->accepted = false;
        return;
    }
    int idx = FindSessionIndex(s);
    if (idx >= 0 && idx != activeIdx_) ActivateSession(idx);
    // Keep the rest of the UI from stealing focus/input while the nested terminal prompt runs.
    promptActive_ = true;
    HWND disableList[] = {tabBar_, railWnd_, sessionsWnd_, quickEdit_,
                          sftpPanel_ ? sftpPanel_->hwnd() : nullptr};
    for (HWND h : disableList) if (h) EnableWindow(h, FALSE);

    bool done = false;
    bool submitted = false;
    std::string result;
    s->term->beginPasswordPrompt(p->prompt,
        [&](const std::string& value) {
            result = value;
            submitted = true;
            done = true;
        },
        [&]() {
            submitted = false;
            done = true;
        });

    while (!done && IsWindow(hwnd_)) {
        MSG msg;
        BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r <= 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (!done && s->term) s->term->cancelPasswordPrompt();

    for (HWND h : disableList) if (h && IsWindow(h)) EnableWindow(h, TRUE);
    promptActive_ = false;

    p->accepted = done && submitted;
    if (p->accepted) {
        p->value = Utf8ToWide(result);
        if (p->kind == 0) s->cfg.password = p->value;
        else if (p->kind == 1) s->cfg.jumpPassword = p->value;
    }
    if (IsActive(s)) FocusActive();
}

void App::Impl::OnSavePasswordPrompt(PasswordSavePrompt* p) {
    if (!p) return;
    Session* s = FindSession(p->sessionId);
    if (!s) { p->save = false; return; }
    // Always keep the verified password in this session's memory so SFTP/reconnect
    // do not prompt again; persist it only when the user confirms.
    if (p->kind == 0) s->cfg.password = p->password;
    else if (p->kind == 1) s->cfg.jumpPassword = p->password;

    std::wstring msg = p->kind == 1
        ? Tr(L"跳板机认证成功，是否保存该密码？", L"Jump host authentication succeeded. Save this password?")
        : Tr(L"密码验证成功，是否保存该密码？", L"Authentication succeeded. Save this password?");
    int r = MessageBoxW(hwnd_, msg.c_str(), L"KubaTerm", MB_YESNO | MB_ICONQUESTION);
    if (r != IDYES) {
        p->save = false;
        return;
    }
    p->save = true;
    s->cfg.saveSecrets = true;

    SessionConfig* matched = nullptr;
    for (auto& sc : config.sessions) {
        if (ToLowerW(sc.host) == ToLowerW(s->cfg.host) && sc.port == s->cfg.port &&
            ToLowerW(sc.username) == ToLowerW(s->cfg.username)) {
            if (selectedSavedIdx_ >= 0 && selectedSavedIdx_ < (int)config.sessions.size() &&
                &config.sessions[(size_t)selectedSavedIdx_] == &sc) {
                matched = &sc;
                break;
            }
            if (!matched) matched = &sc;
        }
    }
    if (matched) {
        SessionConfig keep = *matched;
        keep.password = s->cfg.password;
        keep.jumpPassword = s->cfg.jumpPassword;
        keep.saveSecrets = true;
        *matched = keep;
    } else {
        SessionConfig sc = s->cfg;
        sc.saveSecrets = true;
        if (sc.name.empty()) sc.name = sc.username + L"@" + sc.host;
        config.sessions.push_back(sc);
    }
    config.save();
    RefreshSidebar();
    UpdateSavedMenu();
}

void App::Impl::OnShellState(ShellStateMsg* msg) {
    Session* s = FindSession(msg->sessionId);
    if (!s || !s->shell) return;
    if (msg->state != 1) AppLog(L"shell state=" + std::to_wstring(msg->state) + L" msg=" + Utf8ToWide(msg->message));
    if (msg->state == 1) {
        s->connected = true;
        s->connecting = false;
        if (s->term) { s->term->setConnected(true); s->term->clearEndedState(); }
        if (s->wantSftp && (!s->sftp || !s->sftp->isRunning())) StartSftp(s);
        if (s->wantSftp && IsActive(s)) {
            sidebarTab_ = 1;
            Layout();
        }
        UpdateTabBar();
        UpdateStatusBar();
        RefreshSidebar();
        if (IsActive(s)) UpdateSftpPanelForActive();
    } else if (msg->state == 2) {
        s->connected = false;
        s->connecting = false;
        std::wstring reason = msg->message.empty()
            ? std::wstring(Tr(L"连接已关闭。", L"Connection closed."))
            : (std::wstring(Tr(L"连接已关闭：", L"Connection closed: ")) + Utf8ToWide(msg->message));
        if (s->term) {
            s->term->setConnected(false);
            ShowStoppedForSession(s, reason);
        }
        StopSftp(s);
        UpdateTabBar();
        UpdateStatusBar();
        RefreshSidebar();
        if (IsActive(s)) UpdateSftpPanelForActive();
    } else {
        s->connected = false;
        s->connecting = false;
        std::wstring reason = std::wstring(Tr(L"SSH 错误：", L"SSH error: ")) + Utf8ToWide(msg->message);
        if (s->term) {
            s->term->setConnected(false);
            ShowStoppedForSession(s, reason);
        }
        StopSftp(s);
        UpdateTabBar();
        UpdateStatusBar();
        RefreshSidebar();
        if (IsActive(s)) UpdateSftpPanelForActive();
    }
}

void App::Impl::OnShellData(ShellDataMsg* msg) {
    Session* s = FindSession(msg->sessionId);
    if (!s || !s->shell || !s->term) return;
    s->term->feed(msg->data);
    if (!IsActive(s) && !s->hasActivity) {
        s->hasActivity = true;
        UpdateTabBar();
    }
}

void App::Impl::OnSftpResult(SftpResult* r) {
    Session* s = FindSession(r->sessionId);
    if (!s || !s->sftp) return;
    if (r->type == SftpResult::Type::State && !r->ok) AppLog(L"sftp error=" + Utf8ToWide(r->message));

    auto findTransfer = [&](int jobId) -> TransferItem* {
        if (jobId <= 0) return nullptr;
        for (auto& t : s->sf.transfers) {
            if (t.jobId == jobId) return &t;
        }
        return nullptr;
    };

    if (r->type == SftpResult::Type::Operation) {
        auto djt = dragJobs_.find(r->jobId);
        if (djt != dragJobs_.end()) {
            if (r->ok) dragDone_[r->jobId] = djt->second;
            dragJobs_.erase(djt);
        }
    }
    switch (r->type) {
        case SftpResult::Type::State: {
            if (r->ok) {
                s->sf.connected = true;
                s->sf.connecting = false;
                s->sf.error.clear();
                if (!r->path.empty()) s->sf.path = r->path;
                s->sf.status = Tr(L"已连接", L"Connected");
                s->sftpPending = 0;
            } else {
                bool wasConnecting = s->sf.connecting;
                s->sf.connected = false;
                s->sf.connecting = false;
                s->sf.error = r->message;
                s->sftpPending = 0;
                s->sf.status = wasConnecting ? Tr(L"SFTP 连接失败", L"SFTP connection failed")
                                             : Tr(L"SFTP 已断开", L"SFTP disconnected");
                if (wasConnecting && !r->message.empty() && s->term) {
                    s->term->appendSystem(std::wstring(Tr(L"SFTP：", L"SFTP: ")) + Utf8ToWide(r->message));
                }
            }
            break;
        }
        case SftpResult::Type::List: {
            if (s->sftpPending > 0) --s->sftpPending;
            if (r->ok) {
                s->sf.connected = true;
                s->sf.path = r->path;
                s->sf.entries = r->entries;
                s->sf.error.clear();
                s->sf.status = Utf8ToWide(r->path) + L"  (" +
                               std::to_wstring(r->entries.size()) +
                               Tr(L" 项)", L" items)");
            } else {
                s->sf.error = r->message;
                s->sf.status = std::wstring(Tr(L"SFTP 错误：", L"SFTP error: ")) + Utf8ToWide(r->message);
            }
            s->sf.busy = (s->sftpPending > 0);
            break;
        }
        case SftpResult::Type::Operation: {
            if (s->sftpPending > 0) --s->sftpPending;
            if (TransferItem* item = findTransfer(r->jobId)) {
                if (r->ok) {
                    item->status = 2;
                    item->percent = 100;
                    item->detail.clear();
                } else if (r->message == "Transfer cancelled") {
                    item->status = 4;
                    item->detail.clear();
                } else {
                    item->status = 3;
                    item->detail = Utf8ToWide(r->message);
                }
            }
            auto cit = clipDownloads_.find(r->jobId);
            if (cit != clipDownloads_.end()) {
                if (r->ok) clipDone_.push_back(cit->second.local);
                clipDownloads_.erase(cit);
                if (clipDownloads_.empty()) FinishClipboardIfReady();
            }
            auto pit = pendingEdits_.find(r->jobId);
            if (pit != pendingEdits_.end()) {
                if (r->ok) {
                    PendingEdit pe = pit->second;
                    pendingEdits_.erase(pit);
                    if (pe.program == L"__internal__") {
                        int sid = pe.sessionId;
                        std::string remote = pe.remote;
                        ShowInternalEditor(hwnd_, pe.local, pe.name,
                            [this, sid, remote](const std::wstring& savedPath) {
                                Session* rs = FindSession(sid);
                                if (!rs || !rs->sftp || !rs->sf.connected) return;
                                rs->sftpPending++;
                                rs->sf.busy = true;
                                int job = rs->sftp->upload(savedPath, remote, 0);
                                AddTransferItem(rs, job, 0,
                                    std::wstring(Tr(L"上传 ", L"Upload ")) + Utf8ToWide(RemoteBaseName(remote)),
                                    savedPath, remote, "", false, 0);
                                rs->sf.status = Tr(L"正在上传...", L"Uploading...");
                                if (IsActive(rs)) UpdateSftpPanelForActive();
                                UpdateStatusBar();
                            });
                        s->sf.status = std::wstring(Tr(L"已用内置编辑器打开 ", L"Opened in built-in editor: ")) + pe.name;
                        s->sf.busy = (s->sftpPending > 0);
                        UpdateTransfersPanel(s);
                        break;
                    }
                    if (pe.program == L"__openwith__") {
                        OPENASINFO oi{};
                        oi.pcszFile = pe.local.c_str();
                        oi.pcszClass = nullptr;
                        oi.oaifInFlags = OAIF_ALLOW_REGISTRATION | OAIF_EXEC;
                        HRESULT ohr = SHOpenWithDialog(hwnd_, &oi);
                        if (FAILED(ohr)) {
                            ShellExecuteW(hwnd_, L"openas", pe.local.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        }
                        EditWatch w;
                        w.sessionId = pe.sessionId;
                        w.remote = pe.remote;
                        w.local = pe.local;
                        WIN32_FILE_ATTRIBUTE_DATA fad{};
                        if (GetFileAttributesExW(w.local.c_str(), GetFileExInfoStandard, &fad)) {
                            w.mtime = fad.ftLastWriteTime;
                            w.size = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                        }
                        editWatches_.push_back(w);
                        SetTimer(hwnd_, 3, 1500, nullptr);
                        s->sf.status = std::wstring(Tr(L"正在编辑 ", L"Editing ")) +
                                       Utf8ToWide(RemoteBaseName(pe.remote)) +
                                       Tr(L"（保存后自动上传）", L" (auto upload on save)");
                        s->sf.busy = (s->sftpPending > 0);
                        UpdateTransfersPanel(s);
                        break;
                    }
                    std::wstring program = pe.program;
                    if (program.empty()) {
                        std::wstring ext = L"*";
                        size_t dot = pe.name.rfind(L'.');
                        if (dot != std::wstring::npos && dot + 1 < pe.name.size()) ext = ToLowerW(pe.name.substr(dot));
                        auto oit = config.openWith.find(ext);
                        if (oit != config.openWith.end()) program = oit->second;
                        if (program.empty()) program = config.externalEditor;
                    }
                    if (!program.empty()) {
                        std::wstring args = L"\"" + pe.local + L"\"";
                        ShellExecuteW(nullptr, L"open", program.c_str(), args.c_str(), nullptr, SW_SHOWNORMAL);
                    } else {
                        ShellExecuteW(nullptr, L"open", pe.local.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    EditWatch w;
                    w.sessionId = pe.sessionId;
                    w.remote = pe.remote;
                    w.local = pe.local;
                    WIN32_FILE_ATTRIBUTE_DATA fad{};
                    if (GetFileAttributesExW(w.local.c_str(), GetFileExInfoStandard, &fad)) {
                        w.mtime = fad.ftLastWriteTime;
                        w.size = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
                    }
                    editWatches_.push_back(w);
                    SetTimer(hwnd_, 3, 1500, nullptr);
                    s->sf.status = std::wstring(Tr(L"正在编辑 ", L"Editing ")) +
                                   Utf8ToWide(RemoteBaseName(pe.remote)) +
                                   Tr(L"（保存后自动上传）", L" (auto upload on save)");
                } else {
                    pendingEdits_.erase(pit);
                }
            }
            if (r->ok) {
                s->sf.status = Utf8ToWide(r->message);
                bool isDownload = r->opName.rfind("Download", 0) == 0;
                if (!isDownload && s->sftp && s->sf.connected) {
                    s->sftpPending++;
                    s->sftp->list(s->sf.path.empty() ? "." : s->sf.path);
                }
            } else if (r->message == "Transfer cancelled") {
                s->sf.status = Tr(L"传输已取消", L"Transfer cancelled");
            } else {
                s->sf.status = std::wstring(Tr(L"错误：", L"Error: ")) + Utf8ToWide(r->message);
            }
            s->sf.busy = (s->sftpPending > 0);
            if (!s->sf.busy) s->sf.paused = false;
            UpdateTransfersPanel(s);
            break;
        }
        case SftpResult::Type::Progress: {
            std::wstring op = Utf8ToWide(r->opName);
            std::wstring fn = Utf8ToWide(r->message);
            int pct = 0;
            if (r->total > 0) pct = (int)((r->done * 100ULL) / r->total);
            s->sf.status = op + L" " + fn + L"  " + std::to_wstring(pct) + L"% (" +
                           FormatSize(r->done) + L" / " + FormatSize(r->total) + L")";
            if (TransferItem* item = findTransfer(r->jobId)) {
                item->status = 1;
                item->percent = pct;
                item->detail = fn;
                UpdateTransfersPanel(s);
            }
            break;
        }
    }
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::OnConflictPrompt(SftpConflictPrompt* p) {
    if (!p) return;
    if (!ShowConflictDialog(hwnd_, *p)) {
        p->cancelled = true;
    }
}

void App::Impl::OnHostKeyPrompt(HostKeyPrompt* p) {
    std::wstring title = p->isNew ? Tr(L"主机密钥验证（新主机）", L"Host Key Verification (new host)")
                                  : Tr(L"警告：主机密钥已变更！", L"WARNING: Host Key Has Changed!");
    std::wstring body;
    body += Tr(L"主机：", L"Host: ");
    body += p->host + L":" + std::to_wstring(p->port) + L"\n";
    body += L"Fingerprint: " + p->fingerprint + L"\n\n";
    if (p->isNew) {
        body += Tr(L"该主机尚未保存在已知主机列表中。是否信任此主机密钥并继续连接？", L"This host is not in your known hosts list. Do you trust this host key and want to continue connecting?");
    } else {
        body += L"The host key does not match the stored key. Someone could be intercepting the connection (man-in-the-middle attack).\n\nDo you really want to continue and replace the stored key?";
    }
    UINT flags = MB_YESNO | (p->isNew ? MB_ICONQUESTION : MB_ICONWARNING);
    int res = MessageBoxW(hwnd_, body.c_str(), title.c_str(), flags);
    p->accepted = (res == IDYES);
    if (p->accepted) {
        config.setKnownHost(p->host, p->port, p->rawHex);
        config.save();
    }
}

void App::Impl::UpdateSavedMenu() {
    HMENU root = menu_;
    if (!root) return;
    HMENU sm = GetSubMenu(root, 0);
    if (!sm) return;
    HMENU saved = GetSubMenu(sm, 3);
    if (saved) {
        while (GetMenuItemCount(saved) > 0) DeleteMenu(saved, 0, MF_BYPOSITION);
        if (config.sessions.empty()) {
            AppendMenuW(saved, MF_STRING | MF_GRAYED, 0, Tr(L"(无已保存会话)", L"(no saved sessions)"));
        } else {
            for (int i = 0; i < (int)config.sessions.size() && i < 500; ++i) {
                AppendMenuW(saved, MF_STRING, IDM_SESSION_SAVED_BASE + i,
                            config.sessions[(size_t)i].name.c_str());
            }
        }
    }
    Session* a = ActiveSession();
    EnableMenuItem(sm, IDM_SESSION_DISCONNECT,
                   MF_BYCOMMAND | ((a && a->connected) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(sm, IDM_SESSION_RECONNECT, MF_BYCOMMAND | (a ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(sm, IDM_SESSION_CLOSE, MF_BYCOMMAND | (a ? MF_ENABLED : MF_GRAYED));
    bool multiTab = sessions_.size() > 1;
    EnableMenuItem(sm, IDM_SESSION_PREV_TAB, MF_BYCOMMAND | (multiTab ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(sm, IDM_SESSION_NEXT_TAB, MF_BYCOMMAND | (multiTab ? MF_ENABLED : MF_GRAYED));
    HMENU view = GetSubMenu(root, 2);
    if (view) {
        CheckMenuItem(view, IDM_VIEW_SFTP, MF_BYCOMMAND | (showSftp_ ? MF_CHECKED : MF_UNCHECKED));
        CheckMenuItem(view, IDM_VIEW_BROADCAST, MF_BYCOMMAND | (broadcast_ ? MF_CHECKED : MF_UNCHECKED));
    }
}

void App::Impl::DownloadFilesToClipboard(Session* s, const std::vector<std::string>& remotes) {
    if (!s || !s->sftp || !s->sf.connected || remotes.empty()) return;
    wchar_t tmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(tmp) : ExeDir();
    std::wstring dir = JoinPathW(base, L"KubaTerm_clip");
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    clipDone_.clear();
    for (const auto& remote : remotes) {
        std::wstring name = Utf8ToWide(RemoteBaseName(remote));
        if (name.empty()) continue;
        std::wstring local = JoinPathW(dir, name);
        int jobId = s->sftp->download(remote, local);
        s->sftpPending++;
        s->sf.busy = true;
        clipDownloads_[jobId] = ClipboardDl{s->id, local};
        AddTransferItem(s, jobId, 1, std::wstring(Tr(L"剪贴板下载 ", L"Clipboard download ")) + name,
                        local, remote);
    }
    s->sf.status = Tr(L"正在下载文件到剪贴板...", L"Downloading files for clipboard...");
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

bool App::Impl::PrepareDragFiles(Session* s, const std::vector<std::pair<std::string, bool>>& items, std::vector<std::wstring>& localPaths) {
    localPaths.clear();
    if (!s || !s->sftp || !s->sf.connected || items.empty()) return false;
    wchar_t tmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(tmp) : ExeDir();
    std::wstring dir = JoinPathW(base, L"KubaTerm_drag");
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    dragJobs_.clear();
    dragDone_.clear();
    dragOrder_.clear();
    for (const auto& it : items) {
        std::wstring name = Utf8ToWide(RemoteBaseName(it.first));
        if (name.empty()) continue;
        std::wstring local = JoinPathW(dir, name);
        int jobId = it.second ? s->sftp->downloadDir(it.first, local)
                              : s->sftp->download(it.first, local, 0);
        s->sftpPending++;
        s->sf.busy = true;
        dragJobs_[jobId] = local;
        dragOrder_.push_back(jobId);
        AddTransferItem(s, jobId, it.second ? 2 : 1,
                        std::wstring(Tr(L"拖拽下载 ", L"Drag download ")) + name,
                        local, it.first, "", it.second);
    }
    if (dragJobs_.empty()) return false;
    s->sf.status = Tr(L"正在准备拖拽文件...", L"Preparing files for drag...");
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
    ULONGLONG start = GetTickCount64();
    while (!dragJobs_.empty() && GetTickCount64() - start < 120000) {
        MSG msg;
        if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        } else {
            Sleep(10);
        }
    }
    for (int jid : dragOrder_) {
        auto it = dragDone_.find(jid);
        if (it != dragDone_.end() && !it->second.empty()) localPaths.push_back(it->second);
    }
    if (!dragJobs_.empty()) {
        if (s->sftp) s->sftp->cancel();
    }
    dragJobs_.clear();
    dragDone_.clear();
    dragOrder_.clear();
    return !localPaths.empty();
}

void App::Impl::FinishClipboardIfReady() {
    if (clipDone_.empty()) return;
    size_t bytes = sizeof(DROPFILES);
    for (const auto& p : clipDone_) bytes += (p.size() + 1) * sizeof(wchar_t);
    bytes += sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
    if (h) {
        auto* df = (DROPFILES*)GlobalLock(h);
        if (df) {
            df->pFiles = sizeof(DROPFILES);
            df->fWide = TRUE;
            wchar_t* dst = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(df) + sizeof(DROPFILES));
            for (const auto& p : clipDone_) {
                memcpy(dst, p.c_str(), (p.size() + 1) * sizeof(wchar_t));
                dst += p.size() + 1;
            }
            *dst = 0;
            GlobalUnlock(h);
            if (OpenClipboard(hwnd_)) {
                EmptyClipboard();
                SetClipboardData(CF_HDROP, h);
                CloseClipboard();
            } else {
                GlobalFree(h);
            }
        } else {
            GlobalFree(h);
        }
    }
    clipDone_.clear();
    Session* s = ActiveSession();
    if (s) {
        s->sf.status = Tr(L"文件已下载并复制到剪贴板，可粘贴到资源管理器。", L"Files copied to clipboard; paste into Explorer.");
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    }
}

void App::Impl::ExecuteMenuCommand(int id) {
    if (id >= IDM_SESSION_SAVED_BASE && id < IDM_SESSION_SAVED_BASE + 10000) {
        int idx = id - IDM_SESSION_SAVED_BASE;
        if (idx >= 0 && idx < (int)config.sessions.size()) OpenSession(config.sessions[(size_t)idx]);
        return;
    }
    Session* s = ActiveSession();
    switch (id) {
        case IDM_SESSION_NEW:
            MenuNewSession();
            break;
        case IDM_SESSION_MANAGER:
            MenuNewSession();
            break;
        case IDM_SESSION_DISCONNECT:
            DisconnectActive();
            break;
        case IDM_SESSION_RECONNECT:
            ReconnectActive();
            break;
        case IDM_SESSION_PREV_TAB:
            CycleTab(-1);
            break;
        case IDM_SESSION_NEXT_TAB:
            CycleTab(1);
            break;
        case IDM_SESSION_CLOSE:
            if (s) CloseSession(activeIdx_);
            break;
        case IDM_SESSION_EXIT:
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            break;
        case IDM_EDIT_COPY:
            if (s && s->term) s->term->copySelection();
            break;
        case IDM_EDIT_PASTE:
            if (s && s->term) s->term->pasteClipboard();
            break;
        case IDM_EDIT_SELECTALL:
            if (s && s->term) s->term->selectAll();
            break;
        case IDM_EDIT_FIND:
            if (s && s->term) s->term->showFindBar();
            break;
        case IDM_TOOLS_TOGGLE_LOG:
            if (s && s->term) {
                if (s->term->isLogging()) {
                    s->term->stopLogging();
                    s->term->appendSystem(Tr(L"已停止记录终端日志。", L"Terminal logging stopped."));
                } else {
                    if (s->logPath.empty()) s->logPath = BuildLogFilePath(s->cfg);
                    if (s->term->startLogging(s->logPath)) {
                        s->term->appendSystem(std::wstring(Tr(L"开始记录终端日志：", L"Logging terminal output to: ")) + s->logPath);
                    } else {
                        s->term->appendSystem(Tr(L"无法创建日志文件。", L"Cannot create log file."));
                    }
                }
            }
            break;
        case IDM_EDIT_CLEAR:
            if (s && s->term) s->term->clearScrollback();
            break;
        case IDM_VIEW_SFTP: {
            showSftp_ = !showSftp_;
            if (showSftp_) sidebarTab_ = 1;
            Session* a = ActiveSession();
            if (showSftp_ && a && a->connected && a->wantSftp && (!a->sftp || !a->sftp->isRunning())) {
                StartSftp(a);
            }
            Layout();
            UpdateSftpPanelForActive();
            UpdateStatusBar();
            UpdateTabBar();
            break;
        }
        case IDM_VIEW_FONT_INC:
        case IDM_VIEW_FONT_DEC: {
            int fh = config.fontHeight + (id == IDM_VIEW_FONT_INC ? 1 : -1);
            config.fontHeight = std::max(8, std::min(48, fh));
            config.save();
            UpdateAllTerminals();
            break;
        }
        case IDM_TOOLS_SETTINGS:
            if (ShowSettingsDialog(hwnd_, config)) {
                SetUiLanguage(config.language);
                RebuildMenu();
                if (sftpPanel_) sftpPanel_->refreshLocalization();
                UpdateAllTerminals();
                UpdateSftpPanelForActive();
                RefreshSidebar();
                UpdateStatusBar();
                UpdateTabBar();
                UpdateWindowTitle();
                InvalidateRect(hwnd_, nullptr, TRUE);
                Layout();
            }
            break;
        case IDM_TOOLS_KNOWNHOSTS:
            ShowKnownHostsDialog(hwnd_, config);
            break;
        case IDM_VIEW_BROADCAST:
            broadcast_ = !broadcast_;
            if (s && s->term) s->term->appendSystem(broadcast_ ? Tr(L"已开启多标签广播输入。", L"Broadcast input to all tabs enabled.")
                                                              : Tr(L"已关闭多标签广播输入。", L"Broadcast input disabled."));
            UpdateSavedMenu();
            break;
        case IDM_HELP_ABOUT:
            ShowAboutDialog(hwnd_);
            break;
        case IDM_HELP_LICENSES:
            ShowLicensesDialog(hwnd_);
            break;
        default:
            break;
    }
}

LRESULT App::Impl::handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE:
            Layout();
            return 0;
        case WM_NCCALCSIZE:
            if (wParam) {
                if (IsZoomed(hwnd)) {
                    auto* params = (NCCALCSIZE_PARAMS*)lParam;
                    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi{};
                    mi.cbSize = sizeof(mi);
                    if (mon && GetMonitorInfoW(mon, &mi)) params->rgrc[0] = mi.rcWork;
                }
                return 0;
            }
            break;
        case WM_NCACTIVATE:
            return TRUE;
        case WM_NCPAINT:
            return 0;
        case WM_NCHITTEST: {
            if (IsZoomed(hwnd)) return HTCLIENT;
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            const int b = 6;
            bool left = pt.x < wr.left + b;
            bool right = pt.x >= wr.right - b;
            bool top = pt.y < wr.top + b;
            bool bottom = pt.y >= wr.bottom - b;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            return HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lParam;
            mmi->ptMinTrackSize.x = 760;
            mmi->ptMinTrackSize.y = 500;
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (mon && GetMonitorInfoW(mon, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
                mmi->ptMaxTrackSize.x = mmi->ptMaxSize.x;
                mmi->ptMaxTrackSize.y = mmi->ptMaxSize.y;
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (dc) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
                if (sessions_.empty()) {
                    int sideW = showSftp_ ? std::max(180, std::min((int)(rc.right - rc.left) - 240, sftpWidth_)) : 0;
                    RECT termR{sideW + (showSftp_ ? 4 : 0), kTitleBarHeight + kTopBarHeight, rc.right, rc.bottom - 24};
                    HBRUSH dark = CreateSolidBrush(RGB(16, 16, 16));
                    FillRect(dc, &termR, dark);
                    DeleteObject(dark);
                    SetBkMode(dc, TRANSPARENT);
                    if (welcomeFont_) {
                        HGDIOBJ old = SelectObject(dc, welcomeFont_);
                        SetTextColor(dc, RGB(90, 155, 235));
                        RECT r = termR;
                        r.top += 120;
                        r.bottom = r.top + 52;
                        DrawTextW(dc, L"KubaTerm", -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                        SelectObject(dc, old);
                    }
                    if (uiFont_) {
                        HGDIOBJ old = SelectObject(dc, uiFont_);
                        SetTextColor(dc, RGB(155, 162, 172));
                        RECT r = termR;
                        r.top += 180;
                        r.bottom = r.top + 80;
                        DrawTextW(dc, Tr(L"双击左侧会话、在快速连接中输入 user@host，或通过菜单新建会话。", L"Double-click a session on the left, type in Quick connect, or click + to start."), -1, &r, DT_CENTER | DT_WORDBREAK);
                        SelectObject(dc, old);
                    }
                }
                PaintTitleBar(dc, rc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_INITMENUPOPUP:
            if (LOWORD(lParam) == 0) UpdateSavedMenu();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (promptActive_) return 0;
            if (id == IDC_QUICK_CONNECT && code == EN_CHANGE && quickEdit_) {
                wchar_t buf[256] = {0};
                GetWindowTextW(quickEdit_, buf, 256);
                quickFilter_ = buf;
                RefreshSidebar();
                return 0;
            }
            if ((id >= IDM_SESSION_SAVED_BASE && id < IDM_SESSION_SAVED_BASE + 10000) ||
                (id >= 40000 && id < 41000)) {
                ExecuteMenuCommand(id);
                return 0;
            }
            break;
        }
        case WM_APP_SHELL_STATE: {
            std::unique_ptr<ShellStateMsg> m((ShellStateMsg*)lParam);
            if (m) OnShellState(m.get());
            return 0;
        }
        case WM_APP_SHELL_DATA: {
            std::unique_ptr<ShellDataMsg> m((ShellDataMsg*)lParam);
            if (m) OnShellData(m.get());
            return 0;
        }
        case WM_APP_SFTP_RESULT: {
            std::unique_ptr<SftpResult> r((SftpResult*)lParam);
            if (r) OnSftpResult(r.get());
            return 0;
        }
        case WM_APP_HOSTKEY_PROMPT: {
            auto* p = (HostKeyPrompt*)lParam;
            if (p) OnHostKeyPrompt(p);
            return 0;
        }
        case WM_APP_SFTP_CONFLICT: {
            auto* p = (SftpConflictPrompt*)lParam;
            if (p) OnConflictPrompt(p);
            return 0;
        }
        case WM_APP_PASSWORD_PROMPT: {
            auto* p = (PasswordPrompt*)lParam;
            if (p) OnPasswordPrompt(p);
            return 0;
        }
        case WM_APP_PASSWORD_SAVE: {
            auto* p = (PasswordSavePrompt*)lParam;
            if (p) OnSavePasswordPrompt(p);
            return 0;
        }
        case WM_TIMER: {
            if (wParam == 3) {
                CheckEditWatches();
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (y >= 0 && y < kTitleBarHeight) {
                HandleTitleMouseDown(x, y, false);
                return 0;
            }
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (showSftp_ && y >= kTitleBarHeight + kTopBarHeight && y < rc.bottom - 24 &&
                x >= sftpWidth_ - 4 && x <= sftpWidth_ + 8) {
                draggingSplitter_ = true;
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            if (y >= 0 && y < kTitleBarHeight) {
                HandleTitleMouseDown(x, y, true);
                return 0;
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lParam), my = GET_Y_LPARAM(lParam);
            if (my < kTitleBarHeight) {
                if (!titleMouseTracked_) {
                    TRACKMOUSEEVENT tme{};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    TrackMouseEvent(&tme);
                    titleMouseTracked_ = true;
                }
                UpdateTitleHover(mx, my);
            } else {
                UpdateTitleHover(-1, -1);
            }
            if (draggingSplitter_) {
                int x = mx;
                int nw = std::max(180, std::min(640, x));
                if (nw != sftpWidth_) {
                    sftpWidth_ = nw;
                    config.sftpWidth = nw;
                    Layout();
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            titleMouseTracked_ = false;
            UpdateTitleHover(-1, -1);
            return 0;
        case WM_LBUTTONUP: {
            if (draggingSplitter_) {
                draggingSplitter_ = false;
                ReleaseCapture();
                config.save();
            }
            return 0;
        }
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                RECT rc;
                GetClientRect(hwnd, &rc);
                if (pt.y < kTitleBarHeight) {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }
                if (showSftp_ && pt.y >= kTitleBarHeight + kTopBarHeight && pt.y < rc.bottom - 24 &&
                    pt.x >= sftpWidth_ - 4 && pt.x <= sftpWidth_ + 8) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
            }
            break;
        }
        case WM_CLOSE: {
            if (config.confirmClose) {
                bool anyConnected = false;
                for (auto& sp : sessions_) if (sp->connected) anyConnected = true;
                if (anyConnected) {
                    if (MessageBoxW(hwnd, L"Close KubaTerm and disconnect active sessions?",
                                    L"KubaTerm", MB_YESNO | MB_ICONQUESTION) != IDYES) {
                        return 0;
                    }
                }
            }
            config.save();
            for (auto& sp : sessions_) {
                Session* s = sp.get();
                if (s->shell) { s->shell->stop(); s->shell.reset(); }
                if (s->sftp) { s->sftp->stop(); s->sftp.reset(); }
                if (s->term) { s->term->destroy(); s->term.reset(); }
            }
            sessions_.clear();
            activeIdx_ = -1;
            DestroyWindow(hwnd);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK App::Impl::MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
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
