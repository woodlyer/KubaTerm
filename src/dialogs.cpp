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
    if (validate) {
        if (s.host.empty()) {
            MessageBoxW(dlg, L"Please enter a host name or IP address.", L"GobaXterm", MB_OK | MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, IDC_HOST));
            return false;
        }
        if (s.username.empty()) {
            MessageBoxW(dlg, L"Please enter a username.", L"GobaXterm", MB_OK | MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, IDC_USER));
            return false;
        }
        if (authSel == 1 && s.keyfile.empty()) {
            MessageBoxW(dlg, L"Please choose a private key file.", L"GobaXterm", MB_OK | MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, IDC_KEYFILE));
            return false;
        }
        if (authSel == 2 && s.username.empty()) {
            MessageBoxW(dlg, L"Please enter a username.", L"GobaXterm", MB_OK | MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, IDC_USER));
            return false;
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
            SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)L"DEL (^?) - xterm standard");
            SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)L"BS (^H) - legacy servers");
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
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!ctx) break;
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
                                    L"GobaXterm", MB_YESNO | MB_ICONQUESTION) == IDYES) {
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
