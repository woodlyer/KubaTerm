#include "dialogs.h"
#include "resource.h"
#include "KubaTermVersion.h"
#include "highlight_syntax.h"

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
    IDC_STATIC_KEY, IDC_KEYFILE, IDC_BROWSEKEY, IDC_STATIC_PASS, IDC_PASSPHRASE,
    IDC_SAVESECRETS, IDC_BASIC_HINT
};
static const int kPageNetwork[] = {
    IDC_GROUP_JUMP, IDC_JUMP_EN, IDC_STATIC_JHOST, IDC_JUMP_HOST, IDC_STATIC_JPORT, IDC_JUMP_PORT,
    IDC_STATIC_JUSER, IDC_JUMP_USER, IDC_STATIC_JAUTH, IDC_JUMP_AUTH, IDC_STATIC_JPASS, IDC_JUMP_PASSWORD,
    IDC_STATIC_JKEY, IDC_JUMP_KEYFILE, IDC_JUMP_BROWSEKEY, IDC_STATIC_JKEYPASS, IDC_JUMP_PASSPHRASE,
    IDC_GROUP_PROXY, IDC_STATIC_PTYPE, IDC_PROXY_TYPE, IDC_STATIC_PHOST, IDC_PROXY_HOST,
    IDC_STATIC_PPORT, IDC_PROXY_PORT, IDC_STATIC_PUSER, IDC_PROXY_USER, IDC_STATIC_PPASS, IDC_PROXY_PASS
};
static const int kPageTerminal[] = {
    IDC_STATIC_BS, IDC_BACKSPACE, IDC_SHOWSFTP, IDC_LOGSESSION, IDC_TERM_HINT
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

static BOOL CALLBACK LocalizeChildProc(HWND h, LPARAM lp) {
    auto* dict = reinterpret_cast<const std::map<std::wstring, std::wstring>*>(lp);
    wchar_t buf[512];
    buf[0] = 0;
    GetWindowTextW(h, buf, 512);
    auto it = dict->find(buf);
    if (it != dict->end()) SetWindowTextW(h, it->second.c_str());
    return TRUE;
}

static void LocalizeDialogTexts(HWND dlg) {
    if (GetUiLanguage() != 1) return;
    static const std::pair<const wchar_t*, const wchar_t*> kDict[] = {
        {L"New", L"新建"}, {L"Delete", L"删除"}, {L"Save", L"保存"},
        {L"Connect", L"连接"}, {L"Cancel", L"取消"}, {L"OK", L"确定"},
        {L"Name:", L"名称:"}, {L"Host:", L"主机:"}, {L"Port:", L"端口:"},
        {L"Username:", L"用户名:"}, {L"Auth:", L"认证:"}, {L"Password:", L"密码:"},
        {L"Private key:", L"私钥:"}, {L"Browse...", L"浏览..."}, {L"Passphrase:", L"私钥口令:"},
        {L"Key file:", L"密钥文件:"}, {L"Type:", L"类型:"}, {L"User:", L"用户:"}, {L"Pass:", L"密码:"},
        {L"Backspace sends:", L"退格发送:"},
        {L"SSH Jump Host (bastion)", L"SSH 跳板机（堡垒机）"},
        {L"Connect to target through this jump host", L"通过此跳板机连接目标主机"},
        {L"Proxy (to jump host, or directly to target when no jump host)", L"代理（用于连接跳板机；无跳板时直连目标）"},
        {L"Show SFTP panel after connect", L"连接后显示 SFTP 面板"},
        {L"Log terminal output to file", L"将终端输出记录到日志文件"},
        {L"Save password / passphrase in config (encrypted)", L"在配置中保存密码/口令（加密保存）"},
        {L"Chinese IME is fully supported: while the IME composition is active, Backspace, Enter and Esc are consumed by the IME and are never sent to the remote shell.",
         L"完整支持中文输入法：IME 组合输入期间，退格、回车和 Esc 由输入法处理，不会发送到远程 shell。"},
        {L"Tip: Configure SSH jump host and SOCKS5/HTTP proxy on the Network tab. They apply automatically to both the terminal and SFTP connections.",
         L"提示：可在“网络”标签页配置 SSH 跳板机和 SOCKS5/HTTP 代理，终端与 SFTP 连接都会自动复用。"},
        {L"Font name:", L"字体:"}, {L"Font height (px):", L"字号（像素）:"},
        {L"Scrollback lines:", L"回滚行数:"}, {L"Default backspace:", L"默认退格:"},
        {L"Color theme:", L"配色主题:"}, {L"Language:", L"界面语言:"},
        {L"Log terminal output by default", L"默认记录终端输出日志"},
        {L"Log folder:", L"日志目录:"},
        {L"Max log size (MB):", L"日志大小上限（MB）:"},
        {L"External editor:", L"外部编辑器:"},
        {L"Confirm before pasting multiple lines", L"粘贴多行内容前确认"},
        {L"Right click pastes clipboard (Shift+right click opens menu)", L"右键粘贴剪贴板（Shift+右键打开菜单）"},
        {L"Trusted SSH host keys (SHA256 fingerprints):", L"受信任的 SSH 主机密钥（SHA256 指纹）："},
        {L"Delete selected", L"删除选中项"}, {L"Copy fingerprint", L"复制指纹"}, {L"Close", L"关闭"},
        {L"Show SFTP panel automatically after connect", L"连接后自动显示 SFTP 面板"},
        {L"Show local file pane in SFTP browser", L"SFTP 浏览器显示本地文件面板"},
        {L"Copy selection on mouse release", L"鼠标松开时自动复制选区"},
        {L"Right click pastes clipboard", L"右键粘贴剪贴板"},
        {L"Confirm before closing connected sessions", L"关闭已连接会话前确认"},
        {L"Use master password for saved secrets (portable across PCs)", L"使用主密码加密保存密码（可跨电脑迁移）"},
        {L"Set master password...", L"设置主密码..."},
        {L"Change master password...", L"修改主密码..."},
        {L"Master password set", L"主密码已设置"},
        {L"Colors are #RRGGBB (e.g. #FF6060). Patterns use regular expressions; leave background empty for none.",
         L"颜色格式为 #RRGGBB（如 #FF6060）。匹配内容按正则表达式处理；背景色留空表示无背景。"},
        {L"Output highlighting rules...", L"输出着色规则..."},
        {L"Enable output highlighting", L"启用输出着色"},
        {L"Built-in syntax:", L"内置语法："},
        {L"Colors are #RRGGBB (e.g. #FF6060). Patterns use regular expressions; leave background empty for none. Custom rules apply on top of built-in syntax.",
         L"颜色格式为 #RRGGBB（如 #FF6060）。匹配内容按正则表达式处理；背景色留空表示无背景。自定义规则叠加在内置语法之上。"},
        {L"Match text / regex:", L"匹配文本/正则："},
        {L"Foreground:", L"前景色："},
        {L"Background (optional):", L"背景色（可选）："},
        {L"Case sensitive", L"区分大小写"},
        {L"Underline", L"下划线"},
        {L"Add / Update", L"添加/更新"},
        {L"Add presets", L"添加预设"},
        {L"Overwrite existing file", L"覆盖已存在文件"}, {L"Skip this file", L"跳过此文件"},
        {L"Keep both (auto rename)", L"保留两者（自动重命名）"},
        {L"Apply to all remaining files", L"对后续所有文件应用相同选择"},
        {L"A lightweight SSH terminal + SFTP client for Windows, powered by libghostty-vt and libssh2.",
         L"轻量级 Windows SSH 终端与 SFTP 客户端，基于 libghostty-vt 与 libssh2。"},
        {L"Features: tabbed xterm-256color terminal, UTF-8 / CJK wide characters, full IMM32 Chinese IME composition support, SFTP file browser, upload/download, host key verification, saved sessions.",
         L"功能：多标签终端、UTF-8/中文宽字符、完整 IMM32 中文输入法支持、SFTP 文件浏览与传输、主机密钥校验、会话保存。"},
    };
    std::map<std::wstring, std::wstring> dict;
    for (const auto& kv : kDict) dict[kv.first] = kv.second;
    EnumChildWindows(dlg, LocalizeChildProc, (LPARAM)&dict);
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
    CheckDlgButton(dlg, IDC_LOGSESSION, s.logSession ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_SAVESECRETS, s.saveSecrets ? BST_CHECKED : BST_UNCHECKED);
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
    s.logSession = IsDlgButtonChecked(dlg, IDC_LOGSESSION) == BST_CHECKED;
    s.saveSecrets = IsDlgButtonChecked(dlg, IDC_SAVESECRETS) == BST_CHECKED;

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
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 会话", L"KubaTerm - Sessions"));
            SendDlgItemMessageW(dlg, IDC_AUTH, CB_ADDSTRING, 0, (LPARAM)Tr(L"密码 / keyboard-interactive", L"Password / keyboard-interactive"));
            SendDlgItemMessageW(dlg, IDC_AUTH, CB_ADDSTRING, 0, (LPARAM)Tr(L"公钥", L"Public key"));
            SendDlgItemMessageW(dlg, IDC_AUTH, CB_ADDSTRING, 0, (LPARAM)Tr(L"SSH agent（Pageant / OpenSSH）", L"SSH agent (Pageant / OpenSSH)"));
            SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_ADDSTRING, 0, (LPARAM)Tr(L"密码 / keyboard-interactive", L"Password / keyboard-interactive"));
            SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_ADDSTRING, 0, (LPARAM)Tr(L"公钥", L"Public key"));
            SendDlgItemMessageW(dlg, IDC_JUMP_AUTH, CB_ADDSTRING, 0, (LPARAM)Tr(L"SSH agent（Pageant / OpenSSH）", L"SSH agent (Pageant / OpenSSH)"));
            SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_ADDSTRING, 0, (LPARAM)Tr(L"无", L"None"));
            SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_ADDSTRING, 0, (LPARAM)L"SOCKS5");
            SendDlgItemMessageW(dlg, IDC_PROXY_TYPE, CB_ADDSTRING, 0, (LPARAM)L"HTTP CONNECT");
            SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)Tr(L"DEL (^?) - xterm 标准", L"DEL (^?) - xterm standard"));
            SendDlgItemMessageW(dlg, IDC_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)Tr(L"BS (^H) - 兼容旧服务器", L"BS (^H) - legacy servers"));
            TCITEMW tabItem{};
            tabItem.mask = TCIF_TEXT;
            tabItem.pszText = (LPWSTR)Tr(L"基础", L"Basic");
            SendDlgItemMessageW(dlg, IDC_TABS, TCM_INSERTITEMW, 0, (LPARAM)&tabItem);
            tabItem.pszText = (LPWSTR)Tr(L"网络", L"Network");
            SendDlgItemMessageW(dlg, IDC_TABS, TCM_INSERTITEMW, 1, (LPARAM)&tabItem);
            tabItem.pszText = (LPWSTR)Tr(L"终端", L"Terminal");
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
                    if (MessageBoxW(dlg, (Tr(L"删除已保存会话 \"", L"Delete saved session \"") + nm + L"\"?").c_str(),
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
    std::wstring pendingMaster;
};

static bool PromptNewMasterPassword(HWND owner, std::wstring& out) {
    std::wstring p1, p2;
    if (!ShowPasswordPromptDialog(owner, L"KubaTerm",
            Tr(L"输入新的主密码（至少 4 个字符）：", L"Enter a new master password (at least 4 characters):"), p1))
        return false;
    if (p1.size() < 4) {
        MessageBoxW(owner, Tr(L"主密码至少需要 4 个字符。", L"Master password must be at least 4 characters."),
                    L"KubaTerm", MB_OK | MB_ICONWARNING);
        return false;
    }
    if (!ShowPasswordPromptDialog(owner, L"KubaTerm",
            Tr(L"请再次输入主密码：", L"Confirm the master password:"), p2))
        return false;
    if (p1 != p2) {
        MessageBoxW(owner, Tr(L"两次输入的主密码不一致。", L"The two master passwords do not match."),
                    L"KubaTerm", MB_OK | MB_ICONWARNING);
        return false;
    }
    out = p1;
    return true;
}

static INT_PTR CALLBACK SettingsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (SettingsCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (SettingsCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 设置", L"KubaTerm - Settings"));
            DlgSetText(dlg, IDC_SET_FONT, ctx->cfg->fontName);
            DlgSetText(dlg, IDC_SET_FONTSIZE, std::to_wstring(ctx->cfg->fontHeight));
            DlgSetText(dlg, IDC_SET_SCROLLBACK, std::to_wstring(ctx->cfg->scrollback));
            SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)Tr(L"DEL (^?) - xterm 标准", L"DEL (^?) - xterm standard"));
            SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_ADDSTRING, 0, (LPARAM)Tr(L"BS (^H) - 兼容旧服务器", L"BS (^H) - legacy servers"));
            SendDlgItemMessageW(dlg, IDC_SET_BACKSPACE, CB_SETCURSEL, ctx->cfg->defaultBackspace ? 1 : 0, 0);
            const auto& themes = GetThemes();
            int themeSel = 0;
            for (int i = 0; i < (int)themes.size(); ++i) {
                SendDlgItemMessageW(dlg, IDC_SET_THEME, CB_ADDSTRING, 0, (LPARAM)themes[(size_t)i].name.c_str());
                if (themes[(size_t)i].name == ctx->cfg->themeName) themeSel = i;
            }
            SendDlgItemMessageW(dlg, IDC_SET_THEME, CB_SETCURSEL, themeSel, 0);
            SendDlgItemMessageW(dlg, IDC_SET_LANG, CB_ADDSTRING, 0, (LPARAM)L"简体中文");
            SendDlgItemMessageW(dlg, IDC_SET_LANG, CB_ADDSTRING, 0, (LPARAM)L"English");
            SendDlgItemMessageW(dlg, IDC_SET_LANG, CB_SETCURSEL, ctx->cfg->language == 0 ? 1 : 0, 0);
            CheckDlgButton(dlg, IDC_SET_AUTOLOG, ctx->cfg->autoLogSessions ? BST_CHECKED : BST_UNCHECKED);
            DlgSetText(dlg, IDC_SET_LOGFOLDER, ctx->cfg->logFolder);
            DlgSetText(dlg, IDC_SET_LOGMAX, std::to_wstring(ctx->cfg->logMaxMB));
            DlgSetText(dlg, IDC_SET_EDITOR, ctx->cfg->externalEditor);
            CheckDlgButton(dlg, IDC_SET_CONFIRMPASTE, ctx->cfg->confirmMultiLinePaste ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_AUTOSFTP, ctx->cfg->autoSftp ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_COPYONSELECT, ctx->cfg->copyOnSelect ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_RIGHTCLICK, ctx->cfg->rightClickPaste ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_CONFIRMCLOSE, ctx->cfg->confirmClose ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_SET_PORTABLE, ctx->cfg->portableSecrets ? BST_CHECKED : BST_UNCHECKED);
            if (ctx->cfg->portableSecrets)
                SetWindowTextW(GetDlgItem(dlg, IDC_SET_MASTERPASS), Tr(L"修改主密码...", L"Change master password..."));
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!ctx) break;
            if (id == IDC_SET_BROWSE_LOG) {
                std::wstring f = PickFolder(dlg, Tr(L"选择日志目录", L"Choose log folder"));
                if (!f.empty()) DlgSetText(dlg, IDC_SET_LOGFOLDER, f);
                return TRUE;
            }
            if (id == IDC_SET_BROWSE_EDITOR) {
                std::wstring f = PickOpenFile(dlg, false, nullptr);
                if (!f.empty()) DlgSetText(dlg, IDC_SET_EDITOR, f);
                return TRUE;
            }
            if (id == IDC_SET_MASTERPASS) {
                std::wstring pw;
                if (PromptNewMasterPassword(dlg, pw)) {
                    ctx->pendingMaster = pw;
                    CheckDlgButton(dlg, IDC_SET_PORTABLE, BST_CHECKED);
                    SetWindowTextW(GetDlgItem(dlg, IDC_SET_MASTERPASS), Tr(L"主密码已设置", L"Master password set"));
                }
                return TRUE;
            }
            if (id == IDC_SET_HIGHLIGHTS) {
                ShowHighlightRulesDialog(dlg, *ctx->cfg);
                return TRUE;
            }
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
                int themeSel = (int)SendDlgItemMessageW(dlg, IDC_SET_THEME, CB_GETCURSEL, 0, 0);
                int langSel = (int)SendDlgItemMessageW(dlg, IDC_SET_LANG, CB_GETCURSEL, 0, 0);
                ctx->cfg->fontName = font;
                ctx->cfg->fontHeight = fh;
                ctx->cfg->scrollback = sb;
                ctx->cfg->defaultBackspace = (bsSel == 1) ? 1 : 0;
                const auto& themes = GetThemes();
                if (themeSel >= 0 && themeSel < (int)themes.size())
                    ctx->cfg->themeName = themes[(size_t)themeSel].name;
                ctx->cfg->language = (langSel == 1) ? 0 : 1;
                ctx->cfg->autoLogSessions = IsDlgButtonChecked(dlg, IDC_SET_AUTOLOG) == BST_CHECKED;
                ctx->cfg->logFolder = TrimW(DlgGetText(dlg, IDC_SET_LOGFOLDER));
                int lm = _wtoi(DlgGetText(dlg, IDC_SET_LOGMAX).c_str());
                if (lm < 1) lm = 1;
                if (lm > 1024) lm = 1024;
                ctx->cfg->logMaxMB = lm;
                ctx->cfg->externalEditor = TrimW(DlgGetText(dlg, IDC_SET_EDITOR));
                ctx->cfg->confirmMultiLinePaste = IsDlgButtonChecked(dlg, IDC_SET_CONFIRMPASTE) == BST_CHECKED;
                ctx->cfg->autoSftp = IsDlgButtonChecked(dlg, IDC_SET_AUTOSFTP) == BST_CHECKED;
                ctx->cfg->copyOnSelect = IsDlgButtonChecked(dlg, IDC_SET_COPYONSELECT) == BST_CHECKED;
                ctx->cfg->rightClickPaste = IsDlgButtonChecked(dlg, IDC_SET_RIGHTCLICK) == BST_CHECKED;
                ctx->cfg->confirmClose = IsDlgButtonChecked(dlg, IDC_SET_CONFIRMCLOSE) == BST_CHECKED;
                bool wantPortable = IsDlgButtonChecked(dlg, IDC_SET_PORTABLE) == BST_CHECKED;
                if (wantPortable) {
                    if (ctx->pendingMaster.empty() && !ctx->cfg->portableSecrets) {
                        if (!PromptNewMasterPassword(dlg, ctx->pendingMaster)) return TRUE;
                    }
                    if (!ctx->pendingMaster.empty() && !ctx->cfg->enablePortableSecrets(ctx->pendingMaster)) {
                        MessageBoxW(dlg, Tr(L"无法启用主密码保护。", L"Failed to enable master-password protection."),
                                    L"KubaTerm", MB_OK | MB_ICONERROR);
                        return TRUE;
                    }
                } else if (ctx->cfg->portableSecrets) {
                    ctx->cfg->disablePortableSecrets();
                }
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
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"关于 KubaTerm", L"About KubaTerm"));
            SetDlgItemTextW(dlg, IDC_ABOUT_VERSION, (std::wstring(L"KubaTerm ") + KUBATERM_VERSION).c_str());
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
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm", L"KubaTerm"));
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

struct ConflictCtx {
    SftpConflictPrompt* prompt = nullptr;
};

static INT_PTR CALLBACK ConflictDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (ConflictCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (ConflictCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 文件冲突", L"KubaTerm - File Conflict"));
            SftpConflictPrompt* p = ctx->prompt;
            std::wstring info = p->isUpload
                ? (std::wstring(Tr(L"远程主机已存在同名文件：", L"A file with the same name already exists on the remote host:")) + L"\n")
                : (std::wstring(Tr(L"本地已存在同名文件：", L"A file with the same name already exists locally:")) + L"\n");
            info += p->fileName;
            if (p->newSize > 0 || p->existingSize > 0) {
                info += L"\n" + std::wstring(Tr(L"新文件：", L"New: ")) + FormatSize(p->newSize) +
                        L"    " + std::wstring(Tr(L"现有：", L"Existing: ")) + FormatSize(p->existingSize);
            }
            DlgSetText(dlg, IDC_CONFLICT_INFO, info);
            CheckRadioButton(dlg, IDC_CONFLICT_OVERWRITE, IDC_CONFLICT_RENAME,
                             p->policy == 1 ? IDC_CONFLICT_SKIP : (p->policy == 2 ? IDC_CONFLICT_RENAME : IDC_CONFLICT_OVERWRITE));
            CheckDlgButton(dlg, IDC_CONFLICT_APPLYALL, BST_UNCHECKED);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK && ctx) {
                SftpConflictPrompt* p = ctx->prompt;
                if (IsDlgButtonChecked(dlg, IDC_CONFLICT_SKIP) == BST_CHECKED) p->policy = 1;
                else if (IsDlgButtonChecked(dlg, IDC_CONFLICT_RENAME) == BST_CHECKED) p->policy = 2;
                else p->policy = 0;
                p->applyAll = IsDlgButtonChecked(dlg, IDC_CONFLICT_APPLYALL) == BST_CHECKED;
                p->cancelled = false;
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL && ctx) {
                ctx->prompt->cancelled = true;
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
            break;
        case WM_CLOSE:
            if (ctx) ctx->prompt->cancelled = true;
            EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool ShowConflictDialog(HWND owner, SftpConflictPrompt& p) {
    ConflictCtx ctx;
    ctx.prompt = &p;
    p.cancelled = false;
    INT_PTR r = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_CONFLICT), owner, ConflictDlgProc, (LPARAM)&ctx);
    if (r == IDOK) return true;
    p.cancelled = true;
    return false;
}

struct KnownHostsCtx {
    AppConfig* cfg = nullptr;
};

static void FillKnownHostsList(HWND dlg, KnownHostsCtx* ctx) {
    HWND lb = GetDlgItem(dlg, IDC_KH_LIST);
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (const auto& kv : ctx->cfg->knownHosts) {
        std::wstring item = kv.first + L"    " + kv.second;
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)item.c_str());
    }
}

static INT_PTR CALLBACK KnownHostsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (KnownHostsCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG:
            ctx = (KnownHostsCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 已知主机密钥", L"KubaTerm - Known Host Keys"));
            FillKnownHostsList(dlg, ctx);
            return TRUE;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!ctx) break;
            if (id == IDC_KH_DELETE) {
                HWND lb = GetDlgItem(dlg, IDC_KH_LIST);
                int sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    std::vector<std::wstring> keys;
                    for (const auto& kv : ctx->cfg->knownHosts) keys.push_back(kv.first);
                    if (sel < (int)keys.size()) {
                        ctx->cfg->knownHosts.erase(keys[(size_t)sel]);
                        ctx->cfg->save();
                        FillKnownHostsList(dlg, ctx);
                    }
                }
                return TRUE;
            }
            if (id == IDC_KH_COPY) {
                HWND lb = GetDlgItem(dlg, IDC_KH_LIST);
                int sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    wchar_t buf[2048];
                    buf[0] = 0;
                    SendMessageW(lb, LB_GETTEXT, (WPARAM)sel, (LPARAM)buf);
                    std::wstring item = buf;
                    size_t pos = item.find(L"    ");
                    std::wstring fp = (pos == std::wstring::npos) ? item : item.substr(pos + 4);
                    if (OpenClipboard(dlg)) {
                        EmptyClipboard();
                        size_t bytes = (fp.size() + 1) * sizeof(wchar_t);
                        HGLOBAL hm = GlobalAlloc(GMEM_MOVEABLE, bytes);
                        if (hm) {
                            void* p = GlobalLock(hm);
                            if (p) { memcpy(p, fp.c_str(), bytes); GlobalUnlock(hm); SetClipboardData(CF_UNICODETEXT, hm); }
                            else GlobalFree(hm);
                        }
                        CloseClipboard();
                    }
                }
                return TRUE;
            }
            if (id == IDC_KH_CLOSE || id == IDCANCEL) {
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            break;
        }
        case WM_CLOSE:
            EndDialog(dlg, IDOK);
            return TRUE;
    }
    return FALSE;
}

bool ShowKnownHostsDialog(HWND owner, AppConfig& cfg) {
    KnownHostsCtx ctx;
    ctx.cfg = &cfg;
    DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_KNOWNHOSTS), owner, KnownHostsDlgProc, (LPARAM)&ctx);
    return true;
}

struct PropsCtx {
    const SftpEntry* entry = nullptr;
    uint32_t* outMode = nullptr;
};

static INT_PTR CALLBACK PropsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (PropsCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (PropsCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 远程文件属性", L"KubaTerm - Remote File Properties"));
            const SftpEntry& e = *ctx->entry;
            std::wstring info;
            info += Tr(L"名称：", L"Name: "); info += Utf8ToWide(e.name); info += L"\r\n";
            info += Tr(L"类型：", L"Type: ");
            info += Tr(e.isDir ? L"文件夹" : (e.isLink ? L"符号链接" : L"文件"),
                        e.isDir ? L"Directory" : (e.isLink ? L"Symbolic link" : L"File"));
            info += L"\r\n";
            info += Tr(L"大小：", L"Size: "); info += FormatSize(e.size); info += L"\r\n";
            info += Tr(L"修改时间：", L"Modified: "); info += FormatTime(e.mtime); info += L"\r\n";
            info += Tr(L"所有者/组：", L"Owner/Group: "); info += Utf8ToWide(e.owner); info += L" / "; info += Utf8ToWide(e.group); info += L"\r\n";
            info += Tr(L"权限：", L"Permissions: "); info += Utf8ToWide(e.access);
            DlgSetText(dlg, IDC_PROP_INFO, info);
            uint32_t mode = e.perms & 07777;
            wchar_t obuf[32];
            swprintf(obuf, 32, L"%o", mode);
            DlgSetText(dlg, IDC_PROP_MODE, obuf);
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!ctx) break;
            if (id == IDOK) {
                std::wstring ms = TrimW(DlgGetText(dlg, IDC_PROP_MODE));
                if (ms.empty()) ms = L"644";
                unsigned int parsed = 0;
                bool valid = true;
                for (wchar_t ch : ms) {
                    if (ch < L'0' || ch > L'7') { valid = false; break; }
                    parsed = parsed * 8 + (unsigned int)(ch - L'0');
                }
                if (!valid || parsed > 07777) {
                    MessageBoxW(dlg, Tr(L"请输入 0-7777 的八进制权限值。", L"Please enter a valid octal permission value (0-7777)."),
                                L"KubaTerm", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                uint32_t typeBits = ctx->entry->perms & ~07777u;
                *ctx->outMode = typeBits | parsed;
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

bool ShowSftpPropertiesDialog(HWND owner, const SftpEntry& entry, uint32_t& outMode) {
    PropsCtx ctx;
    ctx.entry = &entry;
    ctx.outMode = &outMode;
    return DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_PROPS), owner, PropsDlgProc, (LPARAM)&ctx) == IDOK;
}

static INT_PTR CALLBACK LicensesDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_INITDIALOG: {
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 开源许可", L"KubaTerm - Open Source Licenses"));
            std::wstring text = GetEmbeddedLicenseText();
            std::wstring crlf;
            crlf.reserve(text.size() + text.size() / 16);
            for (wchar_t ch : text) {
                if (ch == L'\n') crlf += L"\r\n";
                else if (ch != L'\r') crlf += ch;
            }
            SetDlgItemTextW(dlg, IDC_LICENSE_TEXT, crlf.c_str());
            return TRUE;
        }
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

void ShowLicensesDialog(HWND owner) {
    DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_LICENSES), owner, LicensesDlgProc, 0);
}

struct PasswordPromptCtx {
    std::wstring prompt;
    std::wstring value;
    bool accepted = false;
};

static INT_PTR CALLBACK PasswordPromptDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (PasswordPromptCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG:
            ctx = (PasswordPromptCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 主密码", L"KubaTerm - Master Password"));
            DlgSetText(dlg, IDC_PW_PROMPT, ctx->prompt);
            DlgSetText(dlg, IDC_PW_EDIT, ctx->value);
            SendDlgItemMessageW(dlg, IDC_PW_EDIT, EM_SETSEL, 0, -1);
            SetFocus(GetDlgItem(dlg, IDC_PW_EDIT));
            return FALSE;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDOK && ctx) {
                ctx->value = DlgGetText(dlg, IDC_PW_EDIT);
                ctx->accepted = true;
                EndDialog(dlg, IDOK);
                return TRUE;
            }
            if (LOWORD(wParam) == IDCANCEL) {
                EndDialog(dlg, IDCANCEL);
                return TRUE;
            }
            break;
        case WM_CLOSE:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

bool ShowPasswordPromptDialog(HWND owner, const std::wstring& title,
                              const std::wstring& prompt, std::wstring& value) {
    (void)title;
    PasswordPromptCtx ctx;
    ctx.prompt = prompt;
    ctx.value = value;
    INT_PTR r = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_PASSWORDPROMPT), owner,
                                PasswordPromptDlgProc, (LPARAM)&ctx);
    if (r == IDOK && ctx.accepted) {
        value = ctx.value;
        return true;
    }
    return false;
}

struct HighlightCtx {
    AppConfig* cfg = nullptr;
    std::vector<HighlightRule> rules;
    bool enabled = true;
    bool loading = false;
    std::wstring syntax = L"standard";
};

static std::wstring ColorToHex(uint32_t c) {
    wchar_t buf[16];
    swprintf(buf, 16, L"#%06X", c & 0xFFFFFF);
    return buf;
}

static uint32_t ParseHexOr(const std::wstring& text, uint32_t fallback, bool allowEmpty, bool& ok) {
    ok = true;
    std::wstring t = TrimW(text);
    if (t.empty()) {
        if (allowEmpty) return 0;
        ok = false;
        return fallback;
    }
    if (t[0] == L'#') t = t.substr(1);
    if (t.size() != 6) { ok = false; return fallback; }
    uint32_t v = 0;
    for (wchar_t ch : t) {
        int d = -1;
        if (ch >= L'0' && ch <= L'9') d = ch - L'0';
        else if (ch >= L'a' && ch <= L'f') d = ch - L'a' + 10;
        else if (ch >= L'A' && ch <= L'F') d = ch - L'A' + 10;
        if (d < 0) { ok = false; return fallback; }
        v = (v << 4) | (uint32_t)d;
    }
    return v;
}

static void RefreshHighlightList(HWND dlg, HighlightCtx* ctx, int selectIdx) {
    HWND lb = GetDlgItem(dlg, IDC_HL_LIST);
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (const auto& r : ctx->rules) {
        std::wstring line = ColorToHex(r.fg);
        if (r.hasBg) line += L"/" + ColorToHex(r.bg);
        line += L"  " + r.pattern;
        if (r.caseSensitive) line += L"  [Aa]";
        if (r.underline) line += L"  [_]";
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)line.c_str());
    }
    if (selectIdx >= 0 && selectIdx < (int)ctx->rules.size())
        SendMessageW(lb, LB_SETCURSEL, (WPARAM)selectIdx, 0);
    else
        SendMessageW(lb, LB_SETCURSEL, (WPARAM)-1, 0);
}

static void LoadHighlightFields(HWND dlg, HighlightCtx* ctx, int idx) {
    if (idx < 0 || idx >= (int)ctx->rules.size()) {
        DlgSetText(dlg, IDC_HL_PATTERN, L"");
        DlgSetText(dlg, IDC_HL_FG, L"#FFFFFF");
        DlgSetText(dlg, IDC_HL_BG, L"");
        CheckDlgButton(dlg, IDC_HL_CASE, BST_UNCHECKED);
        CheckDlgButton(dlg, IDC_HL_UNDERLINE, BST_UNCHECKED);
        return;
    }
    ctx->loading = true;
    const auto& r = ctx->rules[(size_t)idx];
    DlgSetText(dlg, IDC_HL_PATTERN, r.pattern);
    DlgSetText(dlg, IDC_HL_FG, ColorToHex(r.fg));
    DlgSetText(dlg, IDC_HL_BG, r.hasBg ? ColorToHex(r.bg) : L"");
    CheckDlgButton(dlg, IDC_HL_CASE, r.caseSensitive ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_HL_UNDERLINE, r.underline ? BST_CHECKED : BST_UNCHECKED);
    ctx->loading = false;
}

static INT_PTR CALLBACK HighlightsDlgProc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = (HighlightCtx*)GetWindowLongPtrW(dlg, GWLP_USERDATA);
    switch (msg) {
        case WM_INITDIALOG: {
            ctx = (HighlightCtx*)lParam;
            SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)ctx);
            CenterDialog(dlg);
            LocalizeDialogTexts(dlg);
            SetWindowTextW(dlg, Tr(L"KubaTerm - 输出着色规则", L"KubaTerm - Output Highlight Rules"));
            CheckDlgButton(dlg, IDC_HL_ENABLED, ctx->enabled ? BST_CHECKED : BST_UNCHECKED);
            int synSel = 0;
            const auto& choices = HighlightSyntaxChoices();
            for (int i = 0; i < (int)choices.size(); ++i) {
                const wchar_t* label = GetUiLanguage() == 1 ? choices[(size_t)i].nameZh.c_str() : choices[(size_t)i].nameEn.c_str();
                SendDlgItemMessageW(dlg, IDC_HL_SYNTAX, CB_ADDSTRING, 0, (LPARAM)label);
                if (choices[(size_t)i].id == ctx->syntax) synSel = i;
            }
            SendDlgItemMessageW(dlg, IDC_HL_SYNTAX, CB_SETCURSEL, synSel, 0);
            RefreshHighlightList(dlg, ctx, -1);
            LoadHighlightFields(dlg, ctx, -1);
            return TRUE;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!ctx) break;
            if (id == IDC_HL_LIST && code == LBN_SELCHANGE) {
                int sel = (int)SendDlgItemMessageW(dlg, IDC_HL_LIST, LB_GETCURSEL, 0, 0);
                LoadHighlightFields(dlg, ctx, sel);
                return TRUE;
            }
            if (id == IDC_HL_ADD) {
                std::wstring pattern = TrimW(DlgGetText(dlg, IDC_HL_PATTERN));
                if (pattern.empty()) {
                    MessageBoxW(dlg, Tr(L"请输入要匹配的文本或正则表达式。", L"Enter the text or regular expression to match."),
                                L"KubaTerm", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                bool okFg = false, okBg = false;
                uint32_t fg = ParseHexOr(DlgGetText(dlg, IDC_HL_FG), 0xFFFFFF, false, okFg);
                uint32_t bg = ParseHexOr(DlgGetText(dlg, IDC_HL_BG), 0, true, okBg);
                if (!okFg || !okBg) {
                    MessageBoxW(dlg, Tr(L"颜色格式应为 #RRGGBB，例如 #FF6060。", L"Colors must be #RRGGBB, e.g. #FF6060."),
                                L"KubaTerm", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                HighlightRule r;
                r.pattern = pattern;
                r.fg = fg;
                r.bg = bg;
                std::wstring bgText = TrimW(DlgGetText(dlg, IDC_HL_BG));
                r.hasBg = !bgText.empty();
                r.caseSensitive = IsDlgButtonChecked(dlg, IDC_HL_CASE) == BST_CHECKED;
                r.underline = IsDlgButtonChecked(dlg, IDC_HL_UNDERLINE) == BST_CHECKED;
                int sel = (int)SendDlgItemMessageW(dlg, IDC_HL_LIST, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)ctx->rules.size()) {
                    ctx->rules[(size_t)sel] = r;
                    RefreshHighlightList(dlg, ctx, sel);
                } else {
                    ctx->rules.push_back(r);
                    RefreshHighlightList(dlg, ctx, (int)ctx->rules.size() - 1);
                }
                return TRUE;
            }
            if (id == IDC_HL_DELETE) {
                int sel = (int)SendDlgItemMessageW(dlg, IDC_HL_LIST, LB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel < (int)ctx->rules.size()) {
                    ctx->rules.erase(ctx->rules.begin() + sel);
                    RefreshHighlightList(dlg, ctx, sel >= (int)ctx->rules.size() ? sel - 1 : sel);
                    LoadHighlightFields(dlg, ctx, -1);
                }
                return TRUE;
            }
            if (id == IDC_HL_PRESETS) {
                auto defaults = AppConfig::DefaultHighlightRules();
                for (auto& d : defaults) {
                    bool exists = false;
                    for (auto& r : ctx->rules) if (r.pattern == d.pattern) { exists = true; break; }
                    if (!exists) ctx->rules.push_back(d);
                }
                RefreshHighlightList(dlg, ctx, -1);
                return TRUE;
            }
            if (id == IDOK) {
                ctx->enabled = IsDlgButtonChecked(dlg, IDC_HL_ENABLED) == BST_CHECKED;
                int synSel = (int)SendDlgItemMessageW(dlg, IDC_HL_SYNTAX, CB_GETCURSEL, 0, 0);
                const auto& choices = HighlightSyntaxChoices();
                if (synSel >= 0 && synSel < (int)choices.size())
                    ctx->cfg->highlightSyntax = choices[(size_t)synSel].id;
                ctx->cfg->highlightRules = ctx->rules;
                ctx->cfg->highlightEnabled = ctx->enabled;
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

bool ShowHighlightRulesDialog(HWND owner, AppConfig& cfg) {
    HighlightCtx ctx;
    ctx.cfg = &cfg;
    ctx.rules = cfg.highlightRules;
    ctx.enabled = cfg.highlightEnabled;
    ctx.syntax = cfg.highlightSyntax;
    return DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_HIGHLIGHTS), owner,
                           HighlightsDlgProc, (LPARAM)&ctx) == IDOK;
}
