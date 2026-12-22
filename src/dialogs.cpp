#include "dialogs.h"
#include "resource.h"

static std::wstring DlgGetText(HWND dlg, int id) {
    wchar_t buf[2048];
    buf[0] = 0;
    GetDlgItemTextW(dlg, id, buf, 2048);
    return buf;
}
static void DlgSetText(HWND dlg, int id, const std::wstring& s) {
    SetDlgItemTextW(dlg, id, s.c_str());
}
static void CenterDialog(HWND dlg) {
    HWND owner = GetWindow(dlg, GW_OWNER);
    RECT r, ro;
    GetWindowRect(dlg, &r);
    int w = r.right - r.left, h = r.bottom - r.top;
    int x = 0, y = 0;
    if (owner && IsWindowVisible(owner)) {
        GetWindowRect(owner, &ro);
        x = ro.left + ((ro.right - ro.left) - w) / 2;
        y = ro.top + ((ro.bottom - ro.top) - h) / 2;
    } else {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        x = (sw - w) / 2;
        y = (sh - h) / 2;
    }
    SetWindowPos(dlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

static const int kPageBasic[] = {
    IDC_STATIC_NAME, IDC_NAME, IDC_STATIC_HOST, IDC_HOST, IDC_STATIC_PORT, IDC_PORT,
    IDC_STATIC_USER, IDC_USER, IDC_STATIC_AUTH, IDC_AUTH, IDC_STATIC_PASSWORD, IDC_PASSWORD,
    IDC_STATIC_KEY, IDC_KEYFILE, IDC_BROWSEKEY, IDC_STATIC_PASS, IDC_PASSPHRASE, IDC_BASIC_HINT
};
static const int kPageNetwork[] = {
    IDC_GROUP_JUMP, IDC_JUMP_EN, IDC_STATIC_JHOST, IDC_JUMP_HOST, IDC_STATIC_JPORT, IDC_JUMP_PORT,
    IDC_STATIC_JUSER, IDC_JUMP_USER, IDC_STATIC_JAUTH, IDC_JUMP_AUTH, IDC_STATIC_JPASS, IDC_JUMP_PASSWORD,
    IDC_STATIC_JKEY, IDC_JUMP_KEYFILE, IDC_JUMP_BROWSEKEY, IDC_STATIC_JKEYPASS, IDC_JUMP_PASSPHRASE,
    IDC_GROUP_PROXY, IDC_STATIC_PTYPE, IDC_PROXY_TYPE, IDC_STATIC_PHOST, IDC_PROXY_HOST,
    IDC_STATIC_PPORT, IDC_PROXY_PORT, IDC_STATIC_PUSER, IDC_PROXY_USER, IDC_STATIC_PPASS, IDC_PROXY_PASS
};
static const int kPageTerminal[] = {
    IDC_STATIC_BS, IDC_BACKSPACE, IDC_SHOWSFTP, IDC_TERM_HINT
};

static void ShowSessionPage(HWND dlg, int page) {
    auto show = [&](const int* ids, size_t n, bool vis) {
        for (size_t i = 0; i < n; ++i) {
            HWND h = GetDlgItem(dlg, ids[i]);
            if (h) ShowWindow(h, vis ? SW_SHOW : SW_HIDE);
        }
    };
    show(kPageBasic, sizeof(kPageBasic) / sizeof(kPageBasic[0]), page == 0);
    show(kPageNetwork, sizeof(kPageNetwork) / sizeof(kPageNetwork[0]), page == 1);
    show(kPageTerminal, sizeof(kPageTerminal) / sizeof(kPageTerminal[0]), page == 2);
}

static void SelectSessionTab(HWND dlg, int page) {
    SendDlgItemMessageW(dlg, IDC_TABS, TCM_SETCURSEL, (WPARAM)page, 0);
    ShowSessionPage(dlg, page);
}

static void UpdateNetworkStates(HWND dlg) {
    int proxySel = (int)SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_GETCURSEL, 0, 0);
    bool p = proxySel > 0;
    int proxyCtrl[] = {IDC_STATIC_PHOST, IDC_PROXY_HOST, IDC_STATIC_PPORT, IDC_PROXY_PORT,
                       IDC_STATIC_PUSER, IDC_PROXY_USER, IDC_STATIC_PPASS, IDC_PROXY_PASS};
    for (int id : proxyCtrl) {
        HWND h = GetDlgItem(dlg, id);
        if (h) EnableWindow(h, p);
    }
    bool j = IsDlgButtonChecked(dlg, IDC_JUMP_EN) == BST_CHECKED;
    int jumpCtrl[] = {IDC_STATIC_JHOST, IDC_JUMP_HOST, IDC_STATIC_JPORT, IDC_JUMP_PORT,
                      IDC_STATIC_JUSER, IDC_JUMP_USER, IDC_STATIC_JAUTH, IDC_JUMP_AUTH,
                      IDC_STATIC_JPASS, IDC_JUMP_PASSWORD, IDC_STATIC_JKEY, IDC_JUMP_KEYFILE,
                      IDC_JUMP_BROWSEKEY, IDC_STATIC_JKEYPASS, IDC_JUMP_PASSPHRASE};
    for (int id : jumpCtrl) {
        HWND h = GetDlgItem(dlg, id);
        if (h) EnableWindow(h, j);
    }
}

struct SessionsCtx {
    AppConfig* cfg = nullptr;
    std::vector<SessionConfig> items;
    SessionConfig result;
    int editing = -1;
    bool accepted = false;
    bool loading = false;
};

static SessionConfig DefaultNewSession(AppConfig* cfg) {
    SessionConfig s;
    s.port = 22;
    s.backspace = cfg->defaultBackspace;
    s.showSftp = cfg->autoSftp;
    return s;
}

static void FillSessionFields(HWND dlg, SessionsCtx* ctx, const SessionConfig& s) {
    ctx->loading = true;
    DlgSetText(dlg, IDC_NAME, s.name);
    DlgSetText(dlg, IDC_HOST, s.host);
    DlgSetText(dlg, IDC_PORT, std::to_wstring(s.port > 0 ? s.port : 22));
    DlgSetText(dlg, IDC_USER, s.username);
    DlgSetText(dlg, IDC_PASSWORD, s.password);
    DlgSetText(dlg, IDC_KEYFILE, s.keyfile);
    DlgSetText(dlg, IDC_PASSPHRASE, s.passphrase);
    int authSel = s.useAgent ? 2 : (s.keyfile.empty() ? 0 : 1);
    SendDlgItemMessageW(dlg, IDC_AUTH, CB_SETCURSEL, authSel, 0);
    SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_SETCURSEL, s.backspace ? 1 : 0, 0);
    CheckDlgButton(dlg, IDC_SHOWSFTP, s.showSftp ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_JUMP_EN, s.useJump ? BST_CHECKED : BST_UNCHECKED);
    DlgSetText(dlg, IDC_JUMP_HOST, s.jumpHost);
    DlgSetText(dlg, IDC_JUMP_PORT, std::to_wstring(s.jumpPort > 0 ? s.jumpPort : 22));
    DlgSetText(dlg, IDC_JUMP_USER, s.jumpUser);
    DlgSetText(dlg, IDC_JUMP_PASSWORD, s.jumpPassword);
    DlgSetText(dlg, IDC_JUMP_KEYFILE, s.jumpKeyfile);
    DlgSetText(dlg, IDC_JUMP_PASSPHRASE, s.jumpPassphrase);
    int jumpAuth = std::max(0, std::min(2, s.jumpAuth));
    SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_SETCURSEL, jumpAuth, 0);
    int proxyType = std::max(0, std::min(2, s.proxyType));
    SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_SETCURSEL, proxyType, 0);
    DlgSetText(dlg, IDC_PROXY_HOST, s.proxyHost);
    DlgSetText(dlg, IDC_PROXY_PORT, s.proxyPort > 0 ? std::to_wstring(s.proxyPort) : L"");
    DlgSetText(dlg, IDC_PROXY_USER, s.proxyUser);
    DlgSetText(dlg, IDC_PROXY_PASS, s.proxyPass);
    UpdateNetworkStates(dlg);
    ctx->loading = false;
}

static bool ReadSessionFields(HWND dlg, SessionConfig& s, bool validate) {
    s = SessionConfig{};
    s.name = TrimW(DlgGetText(dlg, IDC_NAME));
    s.host = TrimW(DlgGetText(dlg, IDC_HOST));
    s.username = TrimW(DlgGetText(dlg, IDC_USER));
    s.password = DlgGetText(dlg, IDC_PASSWORD);
    s.keyfile = TrimW(DlgGetText(dlg, IDC_KEYFILE));
    s.passphrase = DlgGetText(dlg, IDC_PASSPHRASE);
    int port = _wtoi(DlgGetText(dlg, IDC_PORT).c_str());
    if (port <= 0 || port > 65535) port = 22;
    s.port = port;
    int authSel = (int)SendDlgItemMessageW(dlg, IDC_AUTH, CB_GETCURSEL, 0, 0);
    s.useAgent = (authSel == 2);
    if (authSel == 0 || authSel == 2) {
        s.keyfile.clear();
        s.passphrase.clear();
    }
    int bsSel = (int)SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_GETCURSEL, 0, 0);
    s.backspace = (bsSel == 1) ? 1 : 0;
    s.showSftp = IsDlgButtonChecked(dlg, IDC_SHOWSFTP) == BST_CHECKED;

    int proxySel = (int)SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_GETCURSEL, 0, 0);
    if (proxySel < 0) proxySel = 0;
    s.proxyType = proxySel;
    s.proxyHost = TrimW(DlgGetText(dlg, IDC_PROXY_HOST));
    s.proxyPort = _wtoi(DlgGetText(dlg, IDC_PROXY_PORT).c_str());
    if (s.proxyPort < 0 || s.proxyPort > 65535) s.proxyPort = 0;
    s.proxyUser = TrimW(DlgGetText(dlg, IDC_PROXY_USER));
    s.proxyPass = DlgGetText(dlg, IDC_PROXY_PASS);

    s.useJump = IsDlgButtonChecked(dlg, IDC_JUMP_EN) == BST_CHECKED;
    s.jumpHost = TrimW(DlgGetText(dlg, IDC_JUMP_HOST));
    s.jumpPort = _wtoi(DlgGetText(dlg, IDC_JUMP_PORT).c_str());
    if (s.jumpPort <= 0 || s.jumpPort > 65535) s.jumpPort = 22;
    s.jumpUser = TrimW(DlgGetText(dlg, IDC_JUMP_USER));
    int jumpAuthSel = (int)SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_GETCURSEL, 0, 0);
    if (jumpAuthSel < 0) jumpAuthSel = 0;
    s.jumpAuth = jumpAuthSel;
    s.jumpPassword = DlgGetText(dlg, IDC_JUMP_PASSWORD);
    s.jumpKeyfile = TrimW(DlgGetText(dlg, IDC_JUMP_KEYFILE));
    s.jumpPassphrase = DlgGetText(dlg, IDC_JUMP_PASSPHRASE);
    if (s.jumpAuth != 1) {
        s.jumpKeyfile.clear();
        s.jumpPassphrase.clear();
    }

    auto fail = [&](int page, int focusId, const wchar_t* msg) -> bool {
        SelectSessionTab(dlg, page);
        UpdateNetworkStates(dlg);
        MessageBoxW(dlg, msg, L"KubaTerm", MB_OK | MB_ICONWARNING);
        HWND h = GetDlgItem(dlg, focusId);
        if (h) SetFocus(h);
        return false;
    };
    if (validate) {
        if (s.host.empty()) return fail(0, IDC_HOST, L"Please enter a host name or IP address.");
        if (s.username.empty()) return fail(0, IDC_USER, L"Please enter a username.");
        if (authSel == 1 && s.keyfile.empty()) return fail(0, IDC_KEYFILE, L"Please choose a private key file.");
        if (s.proxyType != 0) {
            if (s.proxyHost.empty()) return fail(1, IDC_PROXY_HOST, L"Please enter the proxy host.");
            if (s.proxyPort <= 0 || s.proxyPort > 65535) return fail(1, IDC_PROXY_PORT, L"Please enter a valid proxy port.");
        }
        if (s.useJump) {
            if (s.jumpHost.empty()) return fail(1, IDC_JUMP_HOST, L"Please enter the jump host name or IP address.");
            if (s.jumpPort <= 0 || s.jumpPort > 65535) return fail(1, IDC_JUMP_PORT, L"Please enter a valid jump host port.");
            if (s.jumpUser.empty()) return fail(1, IDC_JUMP_USER, L"Please enter the jump host username.");
            if (s.jumpAuth == 1 && s.jumpKeyfile.empty()) return fail(1, IDC_JUMP_KEYFILE, L"Please choose a private key file for the jump host.");
        }
        if (s.name.empty()) s.name = s.username + L"@" + s.host;
    }
    return true;
}

static void RefreshSessionList(HWND dlg, SessionsCtx* ctx, int selectIdx) {
    HWND list = GetDlgItem(dlg, IDC_SESSION_LIST);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (auto& s : ctx->items) {
        SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)s.name.c_str());
    }
    if (selectIdx >= 0 && selectIdx < (int)ctx->items.size())
        SendMessageW(list, LB_SETCURSEL, (WPARAM)selectIdx, 0);
    else
        SendMessageW(list, LB_SETCURSEL, (WPARAM)-1, 0);
}

static bool CommitSession(HWND dlg, SessionsCtx* ctx, bool validate) {
    SessionConfig sc;
    if (!ReadSessionFields(dlg, sc, validate)) return false;
    int idx = ctx->editing;
    if (idx >= 0 && idx < (int)ctx->items.size()) {
        ctx->items[(size_t)idx] = sc;
    } else {
        int found = -1;
        for (int i = 0; i < (int)ctx->items.size(); ++i) {
            if (ctx->items[(size_t)i].name == sc.name) { found = i; break; }
        }
        if (found >= 0) {
            ctx->items[(size_t)found] = sc;
            idx = found;
        } else {
            ctx->items.push_back(sc);
            idx = (int)ctx->items.size() - 1;
        }
    }
    ctx->editing = idx;
    ctx->result = sc;
    ctx->accepted = true;
    ctx->cfg->sessions = ctx->items;
    ctx->cfg->save();
    RefreshSessionList(dlg, ctx, idx);
    return true;
}

static INT_PTR CALLBACK SessionsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (SessionsCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (SessionsCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            SendDlgItemMessageW(dlg, IDC_AUTH, CB_ADDSTRING, 0, (LPARAM)L"Password / keyboard-interactive");
            SendDlgItemMessageW(dlg, IDC_AUTH, CB_ADDSTRING, 0, (LPARAM)L"Public key");
            SendDlgItemMessageW(dlg, IDC_AUTH, CB_ADDSTRING, 0, (LPARAM)L"SSH agent (Pageant / OpenSSH)");
            SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_ADDSTRING, 0, (LPARAM)L"Password / keyboard-interactive");
            SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_ADDSTRING, 0, (LPARAM)L"Public key");
            SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_ADDSTRING, 0, (LPARAM)L"SSH agent (Pageant / OpenSSH)");
            SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_ADDSTRING, 0, (LPARAM)L"None");
            SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_ADDSTRING, 0, (LPARAM)L"SOCKS5");
            SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_ADDSTRING, 0, (LPARAM)L"HTTP CONNECT");
            SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)L"DEL (^?) - xterm standard");
            SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)L"BS (^H) - legacy servers");
            TCITEMW tabItem{};
            tabItem.mask = TCIF_TEXT;
            tabItem.pszText = (LPWSTR)L"Basic";
            SendDlgItemMessageW(dlg, IDC_TABS, TCM_INSERTITEMW, 0, (LPARAM)&tabItem);
            tabItem.pszText = (LPWSTR)L"Network";
            SendDlgItemMessageW(dlg, IDC_TABS, TCM_INSERTITEMW, 1, (LPARAM)&tabItem);
            tabItem.pszText = (LPWSTR)L"Terminal";
            SendDlgItemMessageW(dlg, IDC_TABS, TCM_INSERTITEMW, 2, (LPARAM)&tabItem);
            RefreshSessionList(dlg, ctx, -1);

            if (!ctx->result.host.empty()) {
                // Prefill from command line
                ctx->editing = -1;
                FillSessionFields(dlg, ctx, ctx->result);
            } else if (!ctx->items.empty()) {
                ctx->editing = 0;
                RefreshSessionList(dlg, ctx, 0);
                FillSessionFields(dlg, ctx, ctx->items[0]);
            } else {
                ctx->editing = -1;
                FillSessionFields(dlg, ctx, DefaultNewSession(ctx->cfg));
            }
            SelectSessionTab(dlg, 0);
            UpdateNetworkStates(dlg);
            return TRUE;
        }
        case WM_NOTIFY: {
            auto* nm = (NMHDR*)lParam;
            if (nm && nm->idFrom == IDC_TABS && nm->code == TCN_SELCHANGE) {
                int sel = (int)SendDlgItemMessageW(dlg, IDC_TABS, TCM_GETCURSEL, 0, 0);
                ShowSessionPage(dlg, sel);
                UpdateNetworkStates(dlg);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!ctx) break;
            if ((id == IDC_PROXY_TYPE && code == CBN_SELCHANGE) ||
                (id == IDC_JUMP_EN && code == BN_CLICKED) ||
                (id == IDC_JUMP_AUTH && code == CBN_SELCHANGE)) {
                UpdateNetworkStates(dlg);
                return TRUE;
            }
            if (id == IDC_JUMP_BROWSEKEY) {
                std::wstring f = PickOpenFile(dlg, false, nullptr);
                if (!f.empty()) {
                    DlgSetText(dlg, IDC_JUMP_KEYFILE, f);
                    SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_SETCURSEL, 1, 0);
                }
                return TRUE;
            }
            if (id == IDC_SESSION_LIST && code == LBN_SELCHANGE) {
                int sel = (int)SendDlgItemMessageW(dlg, IDC_SESSION_LIST, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)ctx->items.size()) {
                    ctx->editing = sel;
                    FillSessionFields(dlg, ctx, ctx->items[(size_t)sel]);
                }
                return TRUE;
            }
            if (id == IDC_SESSION_LIST && code == LBN_DBLCLK) {
                if (CommitSession(dlg, ctx, true)) EndDialog(dlg, IDOK);
                return TRUE;
            }
            if (id == IDC_NEW) {
                ctx->editing = -1;
                SendDlgItemMessageW(dlg, IDC_SESSION_LIST, LB_SETCURSEL, (WPARAM)-1, 0);
                FillSessionFields(dlg, ctx, DefaultNewSession(ctx->cfg));
                SetFocus(GetDlgItem(dlg, IDC_NAME));
                return TRUE;
            }
            if (id == IDC_DELETE) {
                int sel = ctx->editing;
                if (sel < 0) sel = (int)SendDlgItemMessageW(dlg, IDC_SESSION_LIST, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)ctx->items.size()) {
                    std::wstring nm = ctx->items[(size_t)sel].name;
                    if (MessageBoxW(dlg, (L"Delete saved session \"" + nm + L"\"?").c_str(),
                                    L"KubaTerm", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        ctx->items.erase(ctx->items.begin() + sel);
                        ctx->cfg->sessions = ctx->items;
                        ctx->cfg->save();
                        ctx->editing = -1;
                        RefreshSessionList(dlg, ctx, -1);
                        FillSessionFields(dlg, ctx, DefaultNewSession(ctx->cfg));
                    }
                }
                return TRUE;
            }
            if (id == IDC_SAVE) {
                if (CommitSession(dlg, ctx, true)) {
                    // saved silently; update list selection
                    SetFocus(GetDlgItem(dlg, IDC_SESSION_LIST));
                }
                return TRUE;
            }
            if (id == IDC_BROWSEKEY) {
                std::wstring f = PickOpenFile(dlg, false, nullptr);
                if (!f.empty()) {
                    DlgSetText(dlg, IDC_KEYFILE, f);
                    SendDlgItemMessageW(dlg, IDC_AUTH, CB_SETCURSEL, 1, 0);
                }
                return TRUE;
            }
            if (id == IDOK) {
                if (CommitSession(dlg, ctx, true)) {
                    EndDialog(dlg, IDOK);
                }
                return TRUE;
            }
            if (id == IDCANCEL) {
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool ShowSessionsDialog(HWND owner, AppConfig& cfg, SessionConfig& outCfg,
                        const SessionConfig* prefill) {
    SessionsCtx ctx;
    ctx.cfg = &cfg;
    ctx.items = cfg.sessions;
    if (prefill) ctx.result = *prefill;
    INT_PTR r = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_SESSIONS), owner,
                                SessionsDlgProc, (LPARAM)&ctx);
    if (r == IDOK && ctx.accepted) {
        outCfg = ctx.result;
        return true;
    }
    return false;
}

// ===========================================================================
// Settings dialog
// ===========================================================================
struct SettingsCtx {
    AppConfig* cfg = nullptr;
};

static INT_PTR CALLBACK SettingsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (SettingsCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (SettingsCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            DlgSetText(dlg, IDC_SET_FONT, ctx->cfg->fontName);
            DlgSetText(dlg, IDC_SET_FONTSIZE, std::to_wstring(ctx->cfg->fontHeight));
            DlgSetText(dlg, IDC_SET_SCROLLBACK, std::to_wstring(ctx->cfg->scrollback));
            SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)L"DEL (^?) - xterm standard");
            SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)L"BS (^H) - legacy servers");
            SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_SETCURSEL, ctx->cfg->defaultBackspace ? 1 : 0, 0);
            CheckDlgButton(dlg, IDC_SET_AUTOSFTP, ctx->cfg->autoSftp ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_COPYONSELECT, ctx->cfg->copyOnSelect ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_RIGHTCLICK, ctx->cfg->rightClickPaste ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_CONFIRMCLOSE, ctx->cfg->confirmClose ? BST_CHECKED : BST_UNCHECKED);
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!ctx) break;
            if (id == IDOK) {
                std::wstring font = TrimW(DlgGetText(dlg, IDC_SET_FONT));
                if (font.empty()) font = L"Consolas";
                int fh = _wtoi(DlgGetText(dlg, IDC_SET_FONTSIZE).c_str());
                if (fh < 8) fh = 8;
                if (fh > 48) fh = 48;
                int sb = _wtoi(DlgGetText(dlg, IDC_SET_SCROLLBACK).c_str());
                if (sb < 100) sb = 100;
                if (sb > 100000) sb = 100000;
                int bsSel = (int)SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_GETCURSEL, 0, 0);
                ctx->cfg->fontName = font;
                ctx->cfg->fontHeight = fh;
                ctx->cfg->scrollback = sb;
                ctx->cfg->defaultBackspace = (bsSel == 1) ? 1 : 0;
                ctx->cfg->autoSftp = IsDlgButtonChecked(dlg, IDC_SET_AUTOSFTP) == BST_CHECKED;
                ctx->cfg->copyOnSelect = IsDlgButtonChecked(dlg, IDC_SET_COPYONSELECT) == BST_CHECKED;
                ctx->cfg->rightClickPaste = IsDlgButtonChecked(dlg, IDC_SET_RIGHTCLICK) == BST_CHECKED;
                ctx->cfg->confirmClose = IsDlgButtonChecked(dlg, IDC_SET_CONFIRMCLOSE) == BST_CHECKED;
                ctx->cfg->save();
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            if (id == IDCANCEL) {
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool ShowSettingsDialog(HWND owner, AppConfig& cfg) {
    SettingsCtx ctx;
    ctx.cfg = &cfg;
    return DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_SETTINGS), owner,
                           SettingsDlgProc, (LPARAM)&ctx) == IDOK;
}

// ===========================================================================
// About / InputBox
// ===========================================================================
static INT_PTR CALLBACK AboutDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_INITDIALOG:
            CenterDialog(dlg);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            break;
        case WM_CLOSE:
            EndDialog(dlg, IDOK);
            return TRUE;
    }
    return FALSE;
}

bool ShowAboutDialog(HWND owner) {
    DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_ABOUT), owner, AboutDlgProc, 0);
    return true;
}

struct InputBoxCtx {
    std::wstring prompt;
    std::wstring value;
    bool accepted = false;
};

static INT_PTR CALLBACK InputBoxProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (InputBoxCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (InputBoxCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            DlgSetText(dlg, IDC_INPUT_PROMPT, ctx->prompt);
            DlgSetText(dlg, IDC_INPUT_EDIT, ctx->value);
            SendDlgItemMessageW(dlg, IDC_INPUT_EDIT, EM_SETSEL, 0, -1);
            SetFocus(GetDlgItem(dlg, IDC_INPUT_EDIT));
            return FALSE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!ctx) break;
            if (id == IDOK) {
                ctx->value = DlgGetText(dlg, IDC_INPUT_EDIT);
                ctx->accepted = true;
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            if (id == IDCANCEL) {
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool InputBox(HWND owner, const std::wstring& title, const std::wstring& prompt,
              std::wstring& value) {
    InputBoxCtx ctx;
    ctx.prompt = prompt;
    ctx.value = value;
    if (!title.empty()) {
        // Dialog resource caption is fixed; reuse it (title is only a hint).
    }
    INT_PTR r = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_INPUTBOX), owner,
                                InputBoxProc, (LPARAM)&ctx);
    if (r == IDOK && ctx.accepted) {
        value = ctx.value;
        return true;
    }
    return false;
}
