// Message handlers and application entry (included by app.cpp)

static void AppLog(const std::wstring& s) {
    std::wstring path = JoinPathW(GetAppDataDir(), L"GobaXterm.log");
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
    config.load();
    showSftp_ = config.autoSftp;
    sftpWidth_ = config.sftpWidth;
    if (!createMain(hInst, nCmdShow)) return 1;
    ParsePrefill();
    if (!prefill_.name.empty() && prefill_.host.empty()) hasPrefill_ = false;
    if (hasPrefill_ && prefill_.name.empty()) {
        prefill_.name = (prefill_.username.empty() ? L"" : prefill_.username + L"@") + prefill_.host;
    }
    if (autoConnect_ && hasPrefill_ && !prefill_.host.empty()) {
        OpenSession(prefill_);
    } else {
        SessionConfig out;
        if (ShowSessionsDialog(hwnd_, config, out, hasPrefill_ ? &prefill_ : nullptr)) {
            OpenSession(out);
        }
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (accel_ && TranslateAcceleratorW(hwnd_, accel_, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

void App::Impl::OnShellState(ShellStateMsg* msg) {
    Session* s = FindSession(msg->sessionId);
    if (!s || !s->shell) return;
    if (msg->state != 1) AppLog(L"shell state=" + std::to_wstring(msg->state) + L" msg=" + Utf8ToWide(msg->message));
    if (msg->state == 1) {
        s->connected = true;
        s->connecting = false;
        if (s->term) s->term->setConnected(true);
        if (s->wantSftp && (!s->sftp || !s->sftp->isRunning())) StartSftp(s);
        UpdateTabBar();
        UpdateStatusBar();
        if (IsActive(s)) UpdateSftpPanelForActive();
    } else if (msg->state == 2) {
        s->connected = false;
        s->connecting = false;
        if (s->term) {
            s->term->setConnected(false);
            if (!msg->message.empty())
                s->term->appendSystem(L"Connection closed: " + Utf8ToWide(msg->message));
            else
                s->term->appendSystem(L"Connection closed.");
        }
        StopSftp(s);
        UpdateTabBar();
        UpdateStatusBar();
        if (IsActive(s)) UpdateSftpPanelForActive();
    } else {
        s->connected = false;
        s->connecting = false;
        if (s->term) {
            s->term->setConnected(false);
            s->term->appendSystem(L"SSH error: " + Utf8ToWide(msg->message));
        }
        StopSftp(s);
        UpdateTabBar();
        UpdateStatusBar();
        if (IsActive(s)) UpdateSftpPanelForActive();
    }
}

void App::Impl::OnShellData(ShellDataMsg* msg) {
    Session* s = FindSession(msg->sessionId);
    if (!s || !s->shell || !s->term) return;
    s->term->feed(msg->data);
}

void App::Impl::OnSftpResult(SftpResult* r) {
    Session* s = FindSession(r->sessionId);
    if (!s || !s->sftp) return;
    if (r->type == SftpResult::Type::State && !r->ok) AppLog(L"sftp error=" + Utf8ToWide(r->message));

    switch (r->type) {
        case SftpResult::Type::State: {
            if (r->ok) {
                s->sf.connected = true;
                s->sf.connecting = false;
                s->sf.error.clear();
                if (!r->path.empty()) s->sf.path = r->path;
                s->sf.status = L"Connected";
                s->sftpPending = 0;
            } else {
                bool wasConnecting = s->sf.connecting;
                s->sf.connected = false;
                s->sf.connecting = false;
                s->sf.error = r->message;
                s->sftpPending = 0;
                s->sf.status = wasConnecting ? L"SFTP connection failed" : L"SFTP disconnected";
                if (wasConnecting && !r->message.empty() && s->term) {
                    s->term->appendSystem(L"SFTP: " + Utf8ToWide(r->message));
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
                               std::to_wstring(r->entries.size()) + L" items)";
            } else {
                s->sf.error = r->message;
                s->sf.status = L"SFTP error: " + Utf8ToWide(r->message);
            }
            s->sf.busy = (s->sftpPending > 0);
            break;
        }
        case SftpResult::Type::Operation: {
            if (s->sftpPending > 0) --s->sftpPending;
            if (r->ok) {
                s->sf.status = Utf8ToWide(r->message);
                bool isDownload = r->opName.rfind("Download", 0) == 0;
                if (!isDownload && s->sftp && s->sf.connected) {
                    s->sftpPending++;
                    s->sftp->list(s->sf.path.empty() ? "." : s->sf.path);
                }
            } else if (r->message == "Transfer cancelled") {
                s->sf.status = L"Transfer cancelled";
            } else {
                s->sf.status = L"Error: " + Utf8ToWide(r->message);
            }
            s->sf.busy = (s->sftpPending > 0);
            break;
        }
        case SftpResult::Type::Progress: {
            std::wstring op = Utf8ToWide(r->opName);
            std::wstring fn = Utf8ToWide(r->message);
            int pct = 0;
            if (r->total > 0) pct = (int)((r->done * 100ULL) / r->total);
            s->sf.status = op + L" " + fn + L"  " + std::to_wstring(pct) + L"% (" +
                           FormatSize(r->done) + L" / " + FormatSize(r->total) + L")";
            break;
        }
    }
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::OnHostKeyPrompt(HostKeyPrompt* p) {
    std::wstring title = p->isNew ? L"Host Key Verification (new host)"
                                  : L"WARNING: Host Key Has Changed!";
    std::wstring body;
    body += L"Host: ";
    body += p->host + L":" + std::to_wstring(p->port) + L"\n";
    body += L"Fingerprint: " + p->fingerprint + L"\n\n";
    if (p->isNew) {
        body += L"This host is not in your known hosts list. Do you trust this host key and want to continue connecting?";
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
    HMENU root = GetMenu(hwnd_);
    if (!root) return;
    HMENU sm = GetSubMenu(root, 0);
    if (!sm) return;
    HMENU saved = GetSubMenu(sm, 3);
    if (saved) {
        while (GetMenuItemCount(saved) > 0) DeleteMenu(saved, 0, MF_BYPOSITION);
        if (config.sessions.empty()) {
            AppendMenuW(saved, MF_STRING | MF_GRAYED, 0, L"(no saved sessions)");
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
    EnableMenuItem(sm, IDM_SESSION_CLOSE, MF_BYCOMMAND | (a ? MF_ENABLED : MF_GRAYED));
    HMENU view = GetSubMenu(root, 2);
    if (view) CheckMenuItem(view, IDM_VIEW_SFTP, MF_BYCOMMAND | (showSftp_ ? MF_CHECKED : MF_UNCHECKED));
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
            if (s && s->term) {
                std::wstring q = lastFind_;
                if (InputBox(hwnd_, L"Find", L"Find text (Enter finds next occurrence):", q)) {
                    q = TrimW(q);
                    if (!q.empty()) {
                        bool next = (q == lastFind_);
                        lastFind_ = q;
                        if (!s->term->findText(q, next)) MessageBeep(MB_OK);
                    }
                }
            }
            break;
        case IDM_EDIT_CLEAR:
            if (s && s->term) s->term->clearScrollback();
            break;
        case IDM_VIEW_SFTP: {
            showSftp_ = !showSftp_;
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
                UpdateAllTerminals();
                UpdateSftpPanelForActive();
                Layout();
            }
            break;
        case IDM_HELP_ABOUT:
            ShowAboutDialog(hwnd_);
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
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lParam;
            mmi->ptMinTrackSize.x = 760;
            mmi->ptMinTrackSize.y = 480;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (sessions_.empty() && dc) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
                SetBkMode(dc, TRANSPARENT);
                if (welcomeFont_) {
                    HGDIOBJ old = SelectObject(dc, welcomeFont_);
                    SetTextColor(dc, RGB(46, 105, 180));
                    RECT r = rc;
                    r.top += 120;
                    r.bottom = r.top + 52;
                    DrawTextW(dc, L"GobaXterm", -1, &r, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                    SelectObject(dc, old);
                }
                if (uiFont_) {
                    HGDIOBJ old = SelectObject(dc, uiFont_);
                    SetTextColor(dc, RGB(70, 78, 90));
                    RECT r = rc;
                    r.top += 180;
                    r.bottom = r.top + 80;
                    DrawTextW(dc, L"SSH terminal + SFTP client  -  UTF-8 and Chinese IME ready\n\nPress Ctrl+Shift+N to create a new session, or choose Session > New Session...", -1, &r, DT_CENTER | DT_WORDBREAK);
                    SelectObject(dc, old);
                }
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_INITMENUPOPUP:
            if (LOWORD(lParam) == 0) UpdateSavedMenu();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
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
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            RECT rc;
            GetClientRect(hwnd, &rc);
            Session* a = ActiveSession();
            if (showSftp_ && a && y >= 32 && y < rc.bottom - 24 &&
                x >= sftpWidth_ - 4 && x <= sftpWidth_ + 8) {
                draggingSplitter_ = true;
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (draggingSplitter_) {
                int x = GET_X_LPARAM(lParam);
                int nw = std::max(220, std::min(640, x));
                if (nw != sftpWidth_) {
                    sftpWidth_ = nw;
                    config.sftpWidth = nw;
                    Layout();
                }
            }
            return 0;
        }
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
                if (showSftp_ && ActiveSession() && pt.y >= 32 && pt.y < rc.bottom - 24 &&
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
                    if (MessageBoxW(hwnd, L"Close GobaXterm and disconnect active sessions?",
                                    L"GobaXterm", MB_YESNO | MB_ICONQUESTION) != IDYES) {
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
