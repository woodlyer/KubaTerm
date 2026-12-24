#include "app.h"
#include "config.h"
#include "terminal.h"
#include "ssh_client.h"
#include "sftp_client.h"
#include "sftp_panel.h"
#include "dialogs.h"
#include "editor.h"
#include "resource.h"
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include "KubaTermVersion.h"

static const wchar_t* kMainClass = L"KubaTermMain";
static const wchar_t* kTabClass = L"KubaTermTabBar";
static const wchar_t* kRailClass = L"KubaTermIconRail";
static const wchar_t* kSessionsClass = L"KubaTermSessionsList";
static const int IDC_QUICK_CONNECT = 29001;
static const int kRailWidth = 34;
static const int kTopBarHeight = 30;
static const int kTitleBarHeight = 32;

struct TransferItem {
    int jobId = 0;
    int kind = 0; // 0 upload, 1 download, 2 downloadDir, 3 mkdir, 4 delete, 5 rename, 6 edit-download
    int status = 0; // 0 queued, 1 running, 2 done, 3 failed, 4 cancelled
    int percent = 0;
    int conflictMode = -1;
    bool isDir = false;
    std::wstring title;
    std::wstring detail;
    std::wstring local;
    std::string remote;
    std::string remote2;
};

struct SftpUiState {
    bool connected = false;
    bool connecting = false;
    bool busy = false;
    std::string error;
    std::string path;
    std::vector<SftpEntry> entries;
    std::wstring status;
    bool paused = false;
    std::vector<TransferItem> transfers;
};

struct PendingEdit {
    int sessionId = 0;
    std::string remote;
    std::wstring local;
    std::wstring name;
    std::wstring program;
};

struct EditWatch {
    int sessionId = 0;
    std::string remote;
    std::wstring local;
    FILETIME mtime{};
    uint64_t size = 0;
};

struct Session {
    int id = 0;
    SessionConfig cfg;
    std::unique_ptr<Terminal> term;
    std::unique_ptr<ShellConnection> shell;
    std::unique_ptr<SftpClient> sftp;
    bool connected = false;
    bool connecting = false;
    bool wantSftp = false;
    int sftpPending = 0;
    std::wstring title;
    std::wstring logPath;
    bool customTitle = false;
    bool hasActivity = false;
    SftpUiState sf;
};

struct App::Impl {
    HWND hwnd_ = nullptr;
    HWND tabBar_ = nullptr;
    HWND statusBar_ = nullptr;
    HWND quickEdit_ = nullptr;
    HWND railWnd_ = nullptr;
    HWND sessionsWnd_ = nullptr;
    WNDPROC origQuickProc_ = nullptr;
    AppConfig config;
    std::vector<std::unique_ptr<Session>> sessions_;
    int activeIdx_ = -1;
    int nextId_ = 1;
    bool showSftp_ = true;       // controls left sidebar visibility
    int sidebarTab_ = 0;         // 0 = Sessions, 1 = SFTP
    int selectedSavedIdx_ = -1;  // index into config.sessions
    std::wstring quickFilter_;
    int sftpWidth_ = 260;
    bool draggingSplitter_ = false;
    HACCEL accel_ = nullptr;
    HMENU menu_ = nullptr;
    HICON titleIcon_ = nullptr;
    int titleHot_ = -1;
    bool titleMouseTracked_ = false;
    bool titleMenuOpen_ = false;
    std::unique_ptr<SftpPanel> sftpPanel_;

    HFONT uiFont_ = nullptr;
    HFONT tabFont_ = nullptr;
    HFONT welcomeFont_ = nullptr;

    std::vector<RECT> tabRects_;
    std::vector<RECT> closeRects_;
    RECT plusRect_{};
    int tabPressIdx_ = -1;
    int tabPressX_ = 0;
    int tabPressY_ = 0;
    bool tabPressClose_ = false;
    bool tabDragging_ = false;

    bool hasPrefill_ = false;
    bool autoConnect_ = false;
    std::wstring lastFind_;
    SessionConfig prefill_;
    std::map<int, PendingEdit> pendingEdits_;
    std::vector<EditWatch> editWatches_;
    struct ClipboardDl { int sessionId = 0; std::wstring local; };
    std::map<int, ClipboardDl> clipDownloads_;
    std::vector<std::wstring> clipDone_;
    std::map<int, std::wstring> dragJobs_;
    std::map<int, std::wstring> dragDone_;
    std::vector<int> dragOrder_;
    bool broadcast_ = false;
    bool promptActive_ = false;

    Impl();
    ~Impl();

    int run(HINSTANCE hInst, int nCmdShow);
    bool createMain(HINSTANCE hInst, int nCmdShow);
    void createChildren();
    void destroyResources();
    void centerWindow();
    void LoadFontsUi();

    Session* ActiveSession();
    Session* FindSession(int id);
    bool IsActive(Session* s);

    void Layout();
    void UpdateWindowTitle();
    void InvalidateTitleBar();
    void ComputeTitleRects(HDC dc, std::vector<RECT>& menuRects, RECT& minR, RECT& maxR, RECT& closeR);
    void ShowTitleMenu(int index);
    void HandleTitleMouseDown(int x, int y, bool dblClick);
    void UpdateTitleHover(int x, int y);
    void PaintTitleBar(HDC dc, const RECT& rc);
    void UpdateStatusBar();
    void UpdateTabBar();
    void RefreshSidebar();
    bool IsSavedSessionConnected(const SessionConfig& sc) const;
    std::vector<int> FilteredSavedIndices() const;
    void HandleQuickConnectEnter();
    void PaintRail(HDC dc, const RECT& rc);
    void OnRailClick(int x, int y);
    void PaintSessionsList(HDC dc, const RECT& rc);
    void OnSessionsClick(int x, int y, bool dblClick, bool rightClick);
    void ComputeTabRects(HDC dc, std::vector<RECT>& tabs, std::vector<RECT>& closes, RECT& plus);
    void PaintTabs(HDC dc, const RECT& rc);
    void OnTabMouse(int x, int y, bool middle);

    void OpenSession(const SessionConfig& cfg);
    void StartSftp(Session* s);
    void StopSftp(Session* s);
    void CloseSession(int idx);
    void DisconnectActive();
    void ReconnectActive();
    std::wstring BuildLogFilePath(const SessionConfig& sc) const;
    void ActivateSession(int idx);
    void FocusActive();
    int FindSessionIndex(Session* s) const;
    void CycleTab(int delta);
    void ReconnectSession(Session* s);
    void ShowStoppedForSession(Session* s, const std::wstring& reason);
    void MenuNewSession();
    void SetupSftpCallbacks();
    void UpdateSftpPanelForActive();
    void UpdateAllTerminals();
    void RequestSftpList(Session* s, const std::string& path);
    void ParsePrefill();

    void OnShellState(ShellStateMsg* msg);
    void OnShellData(ShellDataMsg* msg);
    void OnPasswordPrompt(PasswordPrompt* p);
    void OnSavePasswordPrompt(PasswordSavePrompt* p);
    void OnSftpResult(SftpResult* r);
    void OnHostKeyPrompt(HostKeyPrompt* p);
    void OnConflictPrompt(SftpConflictPrompt* p);
    void AddTransferItem(Session* s, int jobId, int kind, const std::wstring& title,
                         const std::wstring& local, const std::string& remote,
                         const std::string& remote2 = "", bool isDir = false, int conflictMode = -1);
    void UpdateTransfersPanel(Session* s);
    void RetryTransfer(Session* s, int jobId);
    void ClearDoneTransfers(Session* s);
    void EditRemoteFile(Session* s, const std::string& remote, const std::wstring& name,
                        const std::wstring& programOverride = L"");
    void OpenRemoteBuiltin(Session* s, const std::string& remote, const std::wstring& name);
    void CheckEditWatches();
    void DownloadFilesToClipboard(Session* s, const std::vector<std::string>& remotes);
    void FinishClipboardIfReady();
    bool PrepareDragFiles(Session* s, const std::vector<std::pair<std::string, bool>>& items, std::vector<std::wstring>& localPaths);
    void OnTabLButtonDown(int x, int y);
    void OnTabMouseMove(int x, int y);
    void OnTabLButtonUp(int x, int y);
    void OnTabContextMenu(int x, int y);
    void ReorderTab(int from, int to);
    static std::wstring BuildEditTempPath(int sessionId, const std::wstring& name);

    void ExecuteMenuCommand(int id);
    void UpdateSavedMenu();
    void RebuildMenu();
    LRESULT handleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    static LRESULT CALLBACK MainWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK TabWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK RailWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK SessionsWndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK QuickEditProc(HWND, UINT, WPARAM, LPARAM);
};

App::App() : impl_(std::make_unique<Impl>()) {}
App::~App() {
    if (impl_) impl_->destroyResources();
}
int App::run(HINSTANCE hInst, int nCmdShow) { return impl_->run(hInst, nCmdShow); }

// ===========================================================================
// Impl basic
// ===========================================================================
App::Impl::Impl() {}

App::Impl::~Impl() {
    for (auto& sp : sessions_) {
        Session* s = sp.get();
        if (s->shell) { s->shell->stop(); s->shell.reset(); }
        if (s->sftp) { s->sftp->stop(); s->sftp.reset(); }
        if (s->term) { s->term->destroy(); s->term.reset(); }
    }
    sessions_.clear();
    sftpPanel_.reset();
    destroyResources();
}

void App::Impl::destroyResources() {
    if (uiFont_) { DeleteObject(uiFont_); uiFont_ = nullptr; }
    if (tabFont_) { DeleteObject(tabFont_); tabFont_ = nullptr; }
    if (welcomeFont_) { DeleteObject(welcomeFont_); welcomeFont_ = nullptr; }
    if (accel_) { DestroyAcceleratorTable(accel_); accel_ = nullptr; }
    if (menu_) { DestroyMenu(menu_); menu_ = nullptr; }
    if (titleIcon_) { DestroyIcon(titleIcon_); titleIcon_ = nullptr; }
}

void App::Impl::LoadFontsUi() {
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        uiFont_ = CreateFontIndirectW(&ncm.lfMessageFont);
    } else {
        uiFont_ = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    }
    tabFont_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (!tabFont_) tabFont_ = uiFont_;
    welcomeFont_ = CreateFontW(-30, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (!welcomeFont_) welcomeFont_ = tabFont_;
}

void App::Impl::centerWindow() {
    RECT wr;
    GetWindowRect(hwnd_, &wr);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    RECT work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.left + ((work.right - work.left) - w) / 2;
    int y = work.top + ((work.bottom - work.top) - h) / 2;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;
    SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

bool App::Impl::createMain(HINSTANCE hInst, int nCmdShow) {
    LoadFontsUi();
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = MainWndProc;
        wc.hInstance = hInst;
        wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APPICON));
        wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                       16, 16, LR_DEFAULTCOLOR);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kMainClass;
        RegisterClassExW(&wc);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, kMainClass, L"KubaTerm", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800,
                            nullptr, nullptr, hInst, this);
    if (!hwnd_) return false;
    titleIcon_ = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    SetMenu(hwnd_, nullptr);
    RebuildMenu();
    accel_ = LoadAcceleratorsW(hInst, MAKEINTRESOURCEW(IDR_ACCEL));
    createChildren();
    centerWindow();
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}


void App::Impl::RebuildMenu() {
    if (!hwnd_) return;
    HMENU root = CreateMenu();
    auto addSub = [&](const wchar_t* zh, const wchar_t* en) -> HMENU {
        HMENU sub = CreatePopupMenu();
        AppendMenuW(root, MF_POPUP, (UINT_PTR)sub, Tr(zh, en));
        return sub;
    };
    HMENU sm = addSub(L"会话(&S)", L"&Session");
    AppendMenuW(sm, MF_STRING, IDM_SESSION_NEW, Tr(L"新建会话...\tCtrl+Shift+N", L"&New Session...\tCtrl+Shift+N"));
    AppendMenuW(sm, MF_STRING, IDM_SESSION_MANAGER, Tr(L"会话管理器...\tCtrl+M", L"Session &Manager...\tCtrl+M"));
    AppendMenuW(sm, MF_SEPARATOR, 0, nullptr);
    HMENU saved = CreatePopupMenu();
    AppendMenuW(saved, MF_STRING, IDM_SESSION_MANAGER, Tr(L"(已保存会话)", L"(saved sessions)"));
    AppendMenuW(sm, MF_POPUP, (UINT_PTR)saved, Tr(L"已保存的会话", L"Saved Sessions"));
    AppendMenuW(sm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sm, MF_STRING, IDM_SESSION_DISCONNECT, Tr(L"断开连接", L"&Disconnect"));
    AppendMenuW(sm, MF_STRING, IDM_SESSION_RECONNECT, Tr(L"重新连接\tCtrl+Shift+R", L"&Reconnect\tCtrl+Shift+R"));
    AppendMenuW(sm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sm, MF_STRING, IDM_SESSION_PREV_TAB, Tr(L"上一个标签页\tCtrl+Alt+Left / Ctrl+Tab", L"Pre&vious Tab\tCtrl+Alt+Left / Ctrl+Tab"));
    AppendMenuW(sm, MF_STRING, IDM_SESSION_NEXT_TAB, Tr(L"下一个标签页\tCtrl+Alt+Right / Ctrl+Tab", L"&Next Tab\tCtrl+Alt+Right / Ctrl+Tab"));
    AppendMenuW(sm, MF_STRING, IDM_SESSION_CLOSE, Tr(L"关闭标签页\tCtrl+W", L"&Close Tab\tCtrl+W"));
    AppendMenuW(sm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sm, MF_STRING, IDM_SESSION_EXIT, Tr(L"退出(&X)", L"E&xit"));

    HMENU em = addSub(L"编辑(&E)", L"&Edit");
    AppendMenuW(em, MF_STRING, IDM_EDIT_COPY, Tr(L"复制\tCtrl+Shift+C", L"&Copy\tCtrl+Shift+C"));
    AppendMenuW(em, MF_STRING, IDM_EDIT_PASTE, Tr(L"粘贴\tCtrl+Shift+V", L"&Paste\tCtrl+Shift+V"));
    AppendMenuW(em, MF_STRING, IDM_EDIT_SELECTALL, Tr(L"全选", L"Select &All"));
    AppendMenuW(em, MF_STRING, IDM_EDIT_FIND, Tr(L"查找...\tCtrl+Shift+F", L"&Find...\tCtrl+Shift+F"));
    AppendMenuW(em, MF_STRING, IDM_EDIT_CLEAR, Tr(L"清除回滚缓冲", L"&Clear Scrollback"));

    HMENU vm = addSub(L"视图(&V)", L"&View");
    AppendMenuW(vm, MF_STRING, IDM_VIEW_SFTP, Tr(L"显示 SFTP 面板\tF9", L"Show &SFTP Panel\tF9"));
    AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(vm, MF_STRING, IDM_VIEW_FONT_INC, Tr(L"增大字体\tCtrl+Plus", L"Font &Bigger\tCtrl+Plus"));
    AppendMenuW(vm, MF_STRING, IDM_VIEW_FONT_DEC, Tr(L"减小字体\tCtrl+Minus", L"Font &Smaller\tCtrl+Minus"));

    HMENU tm = addSub(L"工具(&T)", L"&Tools");
    AppendMenuW(tm, MF_STRING, IDM_TOOLS_SETTINGS, Tr(L"设置...", L"&Settings..."));
    AppendMenuW(tm, MF_STRING, IDM_TOOLS_TOGGLE_LOG, Tr(L"开始/停止会话日志", L"Start/Stop Session Logging"));
    AppendMenuW(tm, MF_STRING, IDM_TOOLS_KNOWNHOSTS, Tr(L"已知主机密钥...", L"Known Host Keys..."));

    HMENU hm = addSub(L"帮助(&H)", L"&Help");
    AppendMenuW(hm, MF_STRING, IDM_HELP_ABOUT, Tr(L"关于 KubaTerm", L"&About KubaTerm"));
    AppendMenuW(hm, MF_STRING, IDM_HELP_LICENSES, Tr(L"开源许可...", L"Open Source Licenses..."));

    HMENU old = menu_;
    menu_ = root;
    if (old) DestroyMenu(old);
    InvalidateTitleBar();
}

void App::Impl::createChildren() {
    static bool childRegs = false;
    if (!childRegs) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = TabWndProc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kTabClass;
        RegisterClassExW(&wc);

        wc.lpfnWndProc = RailWndProc;
        wc.lpszClassName = kRailClass;
        RegisterClassExW(&wc);

        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = SessionsWndProc;
        wc.lpszClassName = kSessionsClass;
        RegisterClassExW(&wc);
        childRegs = true;
    }

    quickEdit_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                 0, 0, 200, 24, hwnd_, (HMENU)(INT_PTR)IDC_QUICK_CONNECT, g_hInst, nullptr);
    if (quickEdit_) {
        if (uiFont_) SendMessageW(quickEdit_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
        SendMessageW(quickEdit_, EM_SETCUEBANNER, TRUE, (LPARAM)Tr(L"快速连接：user@host 或搜索会话...", L"Quick connect: user@host or filter sessions..."));
        SetWindowLongPtrW(quickEdit_, GWLP_USERDATA, (LONG_PTR)this);
        origQuickProc_ = (WNDPROC)SetWindowLongPtrW(quickEdit_, GWLP_WNDPROC, (LONG_PTR)QuickEditProc);
    }

    railWnd_ = CreateWindowExW(0, kRailClass, L"", WS_CHILD | WS_VISIBLE,
                               0, kTopBarHeight, kRailWidth, 400, hwnd_, nullptr, g_hInst, this);
    sessionsWnd_ = CreateWindowExW(0, kSessionsClass, L"", WS_CHILD | WS_VISIBLE,
                                   kRailWidth, kTopBarHeight, 220, 400, hwnd_, nullptr, g_hInst, this);

    tabBar_ = CreateWindowExW(0, kTabClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 100, kTopBarHeight,
                              hwnd_, nullptr, g_hInst, this);
    statusBar_ = CreateWindowExW(0, STATUSCLASSNAMEW, L"",
                                 WS_CHILD | WS_VISIBLE,
                                 0, 0, 100, 24, hwnd_, nullptr, g_hInst, nullptr);
    if (statusBar_ && uiFont_) SendMessageW(statusBar_, WM_SETFONT, (WPARAM)uiFont_, TRUE);

    sftpPanel_ = std::make_unique<SftpPanel>();
    sftpPanel_->create(hwnd_, hwnd_);
    sftpPanel_->refreshLocalization();
    sftpPanel_->setQueueVisible(config.sftpQueueVisible);
    SetupSftpCallbacks();
    if (sftpPanel_->hwnd()) ShowWindow(sftpPanel_->hwnd(), SW_HIDE);
    showSftp_ = true;
    sidebarTab_ = 0;
    sftpWidth_ = std::max(200, config.sftpWidth);
}

Session* App::Impl::ActiveSession() {
    if (activeIdx_ < 0 || activeIdx_ >= (int)sessions_.size()) return nullptr;
    return sessions_[(size_t)activeIdx_].get();
}

Session* App::Impl::FindSession(int id) {
    for (auto& sp : sessions_) {
        if (sp->id == id) return sp.get();
    }
    return nullptr;
}

bool App::Impl::IsActive(Session* s) {
    Session* a = ActiveSession();
    return a && s && a->id == s->id;
}

void App::Impl::FocusActive() {
    Session* s = ActiveSession();
    if (s && s->term) s->term->focusTerminal();
}

// ===========================================================================
// Layout / status / tabs
// ===========================================================================
void App::Impl::UpdateWindowTitle() {
    if (!hwnd_) return;
    Session* a = ActiveSession();
    std::wstring ver = L"KubaTerm " + std::wstring(KUBATERM_VERSION);
    std::wstring t = a ? (a->title + L" - " + ver) : ver;
    SetWindowTextW(hwnd_, t.c_str());
    InvalidateTitleBar();
}

void App::Impl::RefreshSidebar() {
    if (railWnd_) InvalidateRect(railWnd_, nullptr, FALSE);
    if (sessionsWnd_) InvalidateRect(sessionsWnd_, nullptr, FALSE);
}

void App::Impl::InvalidateTitleBar() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    RECT tr{0, 0, rc.right, kTitleBarHeight};
    InvalidateRect(hwnd_, &tr, FALSE);
}

void App::Impl::ComputeTitleRects(HDC dc, std::vector<RECT>& menuRects, RECT& minR, RECT& maxR, RECT& closeR) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int W = rc.right - rc.left;
    const int btnW = 46;
    closeR = {W - btnW, 0, W, kTitleBarHeight};
    maxR = {W - 2 * btnW, 0, W - btnW, kTitleBarHeight};
    minR = {W - 3 * btnW, 0, W - 2 * btnW, kTitleBarHeight};
    menuRects.clear();
    int count = menu_ ? GetMenuItemCount(menu_) : 0;
    HGDIOBJ oldFont = nullptr;
    if (dc) oldFont = SelectObject(dc, uiFont_ ? uiFont_ : tabFont_);
    int x = 30;
    for (int i = 0; i < count; ++i) {
        wchar_t buf[128] = {0};
        GetMenuStringW(menu_, i, buf, 127, MF_BYPOSITION);
        std::wstring label = buf;
        label.erase(std::remove(label.begin(), label.end(), L'&'), label.end());
        SIZE sz{0, 0};
        if (dc) GetTextExtentPoint32W(dc, label.c_str(), (int)label.size(), &sz);
        else sz.cx = (int)label.size() * 8;
        int w = sz.cx + 16;
        if (x + w > minR.left - 16) break;
        menuRects.push_back(RECT{x, 0, x + w, kTitleBarHeight});
        x += w;
    }
    if (dc && oldFont) SelectObject(dc, oldFont);
}

void App::Impl::ShowTitleMenu(int index) {
    if (!menu_ || index < 0 || index >= GetMenuItemCount(menu_)) return;
    HDC dc = GetDC(hwnd_);
    std::vector<RECT> menus;
    RECT minR{}, maxR{}, closeR{};
    ComputeTitleRects(dc, menus, minR, maxR, closeR);
    ReleaseDC(hwnd_, dc);
    if (index >= (int)menus.size()) return;
    UpdateSavedMenu();
    HMENU sub = GetSubMenu(menu_, index);
    if (!sub) return;
    POINT pt{menus[(size_t)index].left, menus[(size_t)index].bottom};
    ClientToScreen(hwnd_, &pt);
    titleMenuOpen_ = true;
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(sub, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,
                                  pt.x, pt.y, 0, hwnd_, nullptr);
    titleMenuOpen_ = false;
    titleHot_ = -1;
    InvalidateTitleBar();
    if (cmd > 0) PostMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
}

void App::Impl::HandleTitleMouseDown(int x, int y, bool dblClick) {
    HDC dc = GetDC(hwnd_);
    std::vector<RECT> menus;
    RECT minR{}, maxR{}, closeR{};
    ComputeTitleRects(dc, menus, minR, maxR, closeR);
    ReleaseDC(hwnd_, dc);
    POINT pt{x, y};
    if (PtInRect(&closeR, pt)) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        return;
    }
    if (PtInRect(&maxR, pt)) {
        ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
        InvalidateTitleBar();
        return;
    }
    if (PtInRect(&minR, pt)) {
        ShowWindow(hwnd_, SW_MINIMIZE);
        return;
    }
    for (int i = 0; i < (int)menus.size(); ++i) {
        if (PtInRect(&menus[(size_t)i], pt)) {
            ShowTitleMenu(i);
            return;
        }
    }
    if (dblClick) {
        ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
        InvalidateTitleBar();
        return;
    }
    POINT sp;
    GetCursorPos(&sp);
    ReleaseCapture();
    SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(sp.x, sp.y));
}

void App::Impl::UpdateTitleHover(int x, int y) {
    if (x == -1 && y == -1) {
        titleMouseTracked_ = false;
        if (titleHot_ != -1) {
            titleHot_ = -1;
            InvalidateTitleBar();
        }
        return;
    }
    if (y < 0 || y >= kTitleBarHeight) {
        if (titleHot_ != -1) {
            titleHot_ = -1;
            InvalidateTitleBar();
        }
        return;
    }
    HDC dc = GetDC(hwnd_);
    std::vector<RECT> menus;
    RECT minR{}, maxR{}, closeR{};
    ComputeTitleRects(dc, menus, minR, maxR, closeR);
    ReleaseDC(hwnd_, dc);
    POINT pt{x, y};
    int hot = -1;
    if (PtInRect(&closeR, pt)) hot = 102;
    else if (PtInRect(&maxR, pt)) hot = 101;
    else if (PtInRect(&minR, pt)) hot = 100;
    else {
        for (int i = 0; i < (int)menus.size(); ++i) {
            if (PtInRect(&menus[(size_t)i], pt)) { hot = i; break; }
        }
    }
    if (hot != titleHot_) {
        titleHot_ = hot;
        InvalidateTitleBar();
    }
}

void App::Impl::PaintTitleBar(HDC dc, const RECT& rc) {
    if (!dc || rc.right <= 0) return;
    RECT bar{0, 0, rc.right, kTitleBarHeight};
    HBRUSH bg = CreateSolidBrush(RGB(243, 243, 243));
    FillRect(dc, &bar, bg);
    DeleteObject(bg);
    RECT border{0, kTitleBarHeight - 1, rc.right, kTitleBarHeight};
    HBRUSH br = CreateSolidBrush(RGB(205, 205, 205));
    FillRect(dc, &border, br);
    DeleteObject(br);

    std::vector<RECT> menus;
    RECT minR{}, maxR{}, closeR{};
    ComputeTitleRects(dc, menus, minR, maxR, closeR);

    if (titleIcon_) {
        DrawIconEx(dc, 8, (kTitleBarHeight - 16) / 2, titleIcon_, 16, 16, 0, nullptr, DI_NORMAL);
    }

    HGDIOBJ oldFont = SelectObject(dc, uiFont_ ? uiFont_ : tabFont_);
    SetBkMode(dc, TRANSPARENT);
    if (menu_) {
        for (int i = 0; i < (int)menus.size(); ++i) {
            RECT r = menus[(size_t)i];
            if (titleHot_ == i) {
                HBRUSH hb = CreateSolidBrush(RGB(224, 233, 245));
                FillRect(dc, &r, hb);
                DeleteObject(hb);
            }
            wchar_t buf[128] = {0};
            GetMenuStringW(menu_, i, buf, 127, MF_BYPOSITION);
            std::wstring label = buf;
            label.erase(std::remove(label.begin(), label.end(), L'&'), label.end());
            SetTextColor(dc, RGB(35, 42, 52));
            DrawTextW(dc, label.c_str(), (int)label.size(), &r,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    // Window title + version centered in the remaining drag area
    int titleLeft = menus.empty() ? 34 : menus.back().right + 12;
    int titleRight = minR.left - 12;
    if (titleRight > titleLeft + 20) {
        wchar_t tbuf[512] = {0};
        GetWindowTextW(hwnd_, tbuf, 511);
        RECT tr{titleLeft, 0, titleRight, kTitleBarHeight};
        SetTextColor(dc, RGB(105, 112, 122));
        DrawTextW(dc, tbuf, -1, &tr,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    // Caption buttons (minimize / maximize-restore / close)
    auto drawGlyph = [&](const RECT& r, int kind, bool hover) {
        if (hover) {
            HBRUSH hb = CreateSolidBrush(kind == 102 ? RGB(232, 17, 35) : RGB(226, 226, 226));
            FillRect(dc, &r, hb);
            DeleteObject(hb);
        }
        COLORREF col = (kind == 102 && hover) ? RGB(255, 255, 255) : RGB(55, 60, 68);
        int cx = (r.left + r.right) / 2;
        int cy = (r.top + r.bottom) / 2;
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HGDIOBJ op = SelectObject(dc, pen);
        if (kind == 100) {
            MoveToEx(dc, cx - 5, cy, nullptr);
            LineTo(dc, cx + 5, cy);
        } else if (kind == 101) {
            if (IsZoomed(hwnd_)) {
                RECT a{cx - 5, cy - 3, cx + 3, cy + 5};
                Rectangle(dc, a.left, a.top, a.right, a.bottom);
                MoveToEx(dc, cx - 3, cy - 3, nullptr);
                LineTo(dc, cx - 3, cy - 5);
                LineTo(dc, cx + 5, cy - 5);
                LineTo(dc, cx + 5, cy + 3);
                LineTo(dc, cx + 3, cy + 3);
            } else {
                Rectangle(dc, cx - 5, cy - 5, cx + 5, cy + 5);
            }
        } else if (kind == 102) {
            MoveToEx(dc, cx - 5, cy - 5, nullptr);
            LineTo(dc, cx + 5, cy + 5);
            MoveToEx(dc, cx + 5, cy - 5, nullptr);
            LineTo(dc, cx - 5, cy + 5);
        }
        SelectObject(dc, op);
        DeleteObject(pen);
    };
    drawGlyph(minR, 100, titleHot_ == 100);
    drawGlyph(maxR, 101, titleHot_ == 101);
    drawGlyph(closeR, 102, titleHot_ == 102);

    SelectObject(dc, oldFont);
}

void App::Impl::Layout() {
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    int tabH = kTopBarHeight;
    int statusH = 24;
    if (statusBar_) MoveWindow(statusBar_, 0, H - statusH, W, statusH, TRUE);

    int contentY = kTitleBarHeight + tabH;
    int contentH = std::max(0, H - contentY - statusH);
    bool showSidebar = showSftp_; // side pane open (rail always remains visible)
    int sidebarW = std::max(180, std::min(W - 240, sftpWidth_));
    int sideW = showSidebar ? sidebarW : kRailWidth;
    int gap = showSidebar ? 4 : 0;

    // Keep quick connect visible at the top-left even when the side pane is collapsed;
    // tabs stay to its right, matching the MobaXterm-style layout.
    if (quickEdit_) {
        int quickW = std::max(40, sidebarW - 6);
        MoveWindow(quickEdit_, 4, kTitleBarHeight + 3, quickW, tabH - 6, TRUE);
        ShowWindow(quickEdit_, SW_SHOW);
    }
    if (railWnd_) {
        MoveWindow(railWnd_, 0, contentY, kRailWidth, contentH, TRUE);
        ShowWindow(railWnd_, SW_SHOW);
    }
    int paneX = kRailWidth;
    int paneW = std::max(0, sideW - kRailWidth);
    if (sessionsWnd_) {
        if (showSidebar && sidebarTab_ == 0) {
            MoveWindow(sessionsWnd_, paneX, contentY, paneW, contentH, TRUE);
            ShowWindow(sessionsWnd_, SW_SHOW);
        } else {
            ShowWindow(sessionsWnd_, SW_HIDE);
        }
    }
    if (sftpPanel_ && sftpPanel_->hwnd()) {
        if (showSidebar && sidebarTab_ == 1) {
            sftpPanel_->resizeTo(paneX, contentY, paneW, contentH);
            ShowWindow(sftpPanel_->hwnd(), SW_SHOW);
        } else {
            ShowWindow(sftpPanel_->hwnd(), SW_HIDE);
        }
    }

    int rightX = sideW + gap;
    int rightW = std::max(1, W - rightX);
    int tabX = showSidebar ? rightX : sidebarW;
    if (tabBar_) MoveWindow(tabBar_, tabX, kTitleBarHeight, std::max(1, W - tabX), tabH, TRUE);

    for (int i = 0; i < (int)sessions_.size(); ++i) {
        Session* s = sessions_[(size_t)i].get();
        if (!s->term || !s->term->hwnd()) continue;
        MoveWindow(s->term->hwnd(), rightX, contentY, rightW, std::max(1, contentH), FALSE);
        ShowWindow(s->term->hwnd(), (i == activeIdx_) ? SW_SHOW : SW_HIDE);
    }
    if (showSidebar && sidebarTab_ == 1) UpdateSftpPanelForActive();
    if (sessions_.empty()) {
        // The start screen is painted by the main window (no terminal child to cover
        // uncovered areas), so repaint it fully when the side pane is toggled/resized.
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
    InvalidateTitleBar();
    UpdateWindowTitle();
    UpdateStatusBar();
    UpdateTabBar();
    RefreshSidebar();
}

void App::Impl::UpdateStatusBar() {
    if (!statusBar_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int W = rc.right - rc.left;
    int parts[4] = {(int)(W * 0.33), (int)(W * 0.53), (int)(W * 0.67), -1};
    SendMessageW(statusBar_, SB_SETPARTS, 4, (LPARAM)parts);
    auto setPart = [&](int i, const std::wstring& t) {
        SendMessageW(statusBar_, SB_SETTEXTW, (WPARAM)i, (LPARAM)t.c_str());
    };
    Session* s = ActiveSession();
    if (!s) {
        setPart(0, Tr(L"无会话", L"No session"));
        setPart(1, L"");
        setPart(2, L"");
        setPart(3, L"");
        return;
    }
    std::wstring hostPort = s->cfg.host + L":" + std::to_wstring(s->cfg.port);
    std::wstring route;
    if (s->cfg.useJump && !s->cfg.jumpHost.empty()) route += L" [jump]";
    if (s->cfg.proxyType == 1) route += L" [socks5]";
    else if (s->cfg.proxyType == 2) route += L" [http-proxy]";
    std::wstring part0;
    if (s->connected) part0 = std::wstring(Tr(L"已连接：", L"Connected: ")) + s->cfg.username + L"@" + hostPort + route;
    else if (s->connecting) part0 = std::wstring(Tr(L"连接中：", L"Connecting: ")) + s->cfg.username + L"@" + hostPort + route;
    else part0 = std::wstring(Tr(L"已断开：", L"Disconnected: ")) + s->cfg.username + L"@" + hostPort + route;
    setPart(0, part0);
    int cols = s->term ? s->term->cols() : 0;
    int rows = s->term ? s->term->rows() : 0;
    setPart(1, std::to_wstring(cols) + L"x" + std::to_wstring(rows) + L"  UTF-8");
    setPart(2, s->cfg.backspace ? Tr(L"退格: ^H (0x08)", L"BS: ^H (0x08)") : Tr(L"退格: ^? (DEL)", L"BS: ^? (DEL)"));
    std::wstring sf = s->sf.status;
    if (sf.empty()) sf = s->sf.connected ? Tr(L"SFTP 已连接", L"SFTP connected") : Tr(L"SFTP 未连接", L"SFTP not connected");
    setPart(3, sf);
}

void App::Impl::UpdateTabBar() {
    if (tabBar_) InvalidateRect(tabBar_, nullptr, FALSE);
}

void App::Impl::ComputeTabRects(HDC dc, std::vector<RECT>& tabs, std::vector<RECT>& closes, RECT& plus) {
    tabs.clear();
    closes.clear();
    int x = 0;
    HGDIOBJ old = SelectObject(dc, tabFont_ ? tabFont_ : uiFont_);
    for (int i = 0; i < (int)sessions_.size(); ++i) {
        Session* s = sessions_[(size_t)i].get();
        std::wstring title = std::to_wstring(i + 1) + L". " + s->title;
        if (title.size() > 36) title = title.substr(0, 35) + L"...";
        SIZE sz{};
        GetTextExtentPoint32W(dc, title.c_str(), (int)title.size(), &sz);
        int w = std::min(230, std::max(120, (int)sz.cx + 48));
        RECT r{x, 0, x + w, kTopBarHeight};
        RECT cr{r.right - 20, 7, r.right - 5, 24};
        tabs.push_back(r);
        closes.push_back(cr);
        x += w + 2;
    }
    SelectObject(dc, old);
    plus = {x + 4, 4, x + 28, kTopBarHeight - 4};
}

void App::Impl::PaintTabs(HDC dc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(RGB(242, 242, 242));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    // Bottom separator line
    RECT bot{rc.left, rc.bottom - 1, rc.right, rc.bottom};
    HBRUSH sep = CreateSolidBrush(RGB(190, 190, 190));
    FillRect(dc, &bot, sep);
    DeleteObject(sep);

    if (!tabFont_) return;
    std::vector<RECT> tabs, closes;
    RECT plus;
    ComputeTabRects(dc, tabs, closes, plus);
    HGDIOBJ oldFont = SelectObject(dc, tabFont_);
    SetBkMode(dc, TRANSPARENT);

    for (int i = 0; i < (int)tabs.size(); ++i) {
        Session* s = sessions_[(size_t)i].get();
        bool active = (i == activeIdx_);
        const RECT& r = tabs[(size_t)i];

        HBRUSH tb = CreateSolidBrush(active ? RGB(43, 43, 43) : RGB(228, 228, 228));
        FillRect(dc, &r, tb);
        DeleteObject(tb);
        HPEN pen = CreatePen(PS_SOLID, 1, active ? RGB(32, 32, 32) : RGB(196, 196, 196));
        HGDIOBJ oldPen = SelectObject(dc, pen);
        MoveToEx(dc, r.left, r.top, nullptr);
        LineTo(dc, r.right, r.top);
        MoveToEx(dc, r.left, r.top, nullptr);
        LineTo(dc, r.left, r.bottom);
        MoveToEx(dc, r.right - 1, r.top, nullptr);
        LineTo(dc, r.right - 1, r.bottom);
        if (!active) {
            MoveToEx(dc, r.left, r.bottom - 1, nullptr);
            LineTo(dc, r.right, r.bottom - 1);
        }
        SelectObject(dc, oldPen);
        DeleteObject(pen);

        // Connection status dot
        COLORREF dot = RGB(140, 148, 158);
        if (s->connected) dot = RGB(46, 204, 113);
        else if (s->connecting) dot = RGB(245, 166, 35);
        else if (!s->connected && s->term) dot = RGB(220, 82, 82);
        HBRUSH db = CreateSolidBrush(dot);
        HPEN dp = CreatePen(PS_SOLID, 1, dot);
        oldPen = SelectObject(dc, dp);
        HGDIOBJ oldBr = SelectObject(dc, db);
        Ellipse(dc, r.left + 9, r.top + 11, r.left + 16, r.top + 18);
        SelectObject(dc, oldBr);
        SelectObject(dc, oldPen);
        DeleteObject(db);
        DeleteObject(dp);

        std::wstring title = std::to_wstring(i + 1) + L". " + s->title;
        RECT tr{r.left + 21, r.top, closes[(size_t)i].left - 2, r.bottom};
        SetTextColor(dc, active ? RGB(245, 245, 245) : RGB(45, 45, 45));
        DrawTextW(dc, title.c_str(), (int)title.size(), &tr,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

        const RECT& cr = closes[(size_t)i];
        SetTextColor(dc, active ? RGB(190, 190, 190) : RGB(110, 110, 110));
        RECT crCopy = cr;
        DrawTextW(dc, L"\u00D7", 1, &crCopy, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        if (!active && s->hasActivity) {
            HBRUSH ab = CreateSolidBrush(RGB(53, 132, 228));
            HPEN ap = CreatePen(PS_SOLID, 1, RGB(53, 132, 228));
            HGDIOBJ ob = SelectObject(dc, ab), op = SelectObject(dc, ap);
            Ellipse(dc, cr.left - 10, r.top + 12, cr.left - 3, r.top + 19);
            SelectObject(dc, op); SelectObject(dc, ob);
            DeleteObject(ab); DeleteObject(ap);
        }
    }

    // Plus button (light rounded box)
    HPEN pp = CreatePen(PS_SOLID, 1, RGB(185, 185, 185));
    HBRUSH pb = CreateSolidBrush(RGB(235, 235, 235));
    HGDIOBJ oldPen = SelectObject(dc, pp);
    HGDIOBJ oldBr = SelectObject(dc, pb);
    RoundRect(dc, plus.left, plus.top, plus.right, plus.bottom, 4, 4);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(pb);
    DeleteObject(pp);
    SetTextColor(dc, RGB(60, 60, 60));
    DrawTextW(dc, L"+", 1, &plus, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

void App::Impl::OnTabMouse(int x, int y, bool middle) {
    if (!tabBar_) return;
    HDC dc = GetDC(tabBar_);
    std::vector<RECT> tabs, closes;
    RECT plus;
    ComputeTabRects(dc, tabs, closes, plus);
    ReleaseDC(tabBar_, dc);
    POINT pt{x, y};
    if (!middle) {
        for (int i = 0; i < (int)closes.size(); ++i) {
            if (PtInRect(&closes[(size_t)i], pt)) {
                CloseSession(i);
                return;
            }
        }
    }
    for (int i = 0; i < (int)tabs.size(); ++i) {
        if (PtInRect(&tabs[(size_t)i], pt)) {
            if (middle) CloseSession(i);
            else ActivateSession(i);
            return;
        }
    }
    if (!middle && PtInRect(&plus, pt)) {
        MenuNewSession();
    }
}

void App::Impl::OnTabLButtonDown(int x, int y) {
    if (!tabBar_) return;
    HDC dc = GetDC(tabBar_);
    std::vector<RECT> tabs, closes;
    RECT plus;
    ComputeTabRects(dc, tabs, closes, plus);
    ReleaseDC(tabBar_, dc);
    tabPressIdx_ = -1;
    tabPressClose_ = false;
    tabDragging_ = false;
    tabPressX_ = x;
    tabPressY_ = y;
    POINT pt{x, y};
    for (int i = 0; i < (int)closes.size(); ++i) {
        if (PtInRect(&closes[(size_t)i], pt)) {
            tabPressIdx_ = i;
            tabPressClose_ = true;
            SetCapture(tabBar_);
            return;
        }
    }
    for (int i = 0; i < (int)tabs.size(); ++i) {
        if (PtInRect(&tabs[(size_t)i], pt)) {
            tabPressIdx_ = i;
            SetCapture(tabBar_);
            return;
        }
    }
    if (PtInRect(&plus, pt)) MenuNewSession();
}

void App::Impl::ReorderTab(int from, int to) {
    if (from == to || from < 0 || to < 0 || from >= (int)sessions_.size() || to >= (int)sessions_.size()) return;
    Session* active = ActiveSession();
    auto sp = std::move(sessions_[(size_t)from]);
    sessions_.erase(sessions_.begin() + from);
    sessions_.insert(sessions_.begin() + to, std::move(sp));
    activeIdx_ = -1;
    for (int i = 0; i < (int)sessions_.size(); ++i) {
        if (sessions_[(size_t)i].get() == active) { activeIdx_ = i; break; }
    }
    if (activeIdx_ < 0 && !sessions_.empty()) activeIdx_ = 0;
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
}

void App::Impl::OnTabMouseMove(int x, int y) {
    if (!tabBar_ || tabPressIdx_ < 0 || tabPressClose_) return;
    if (!tabDragging_ && abs(x - tabPressX_) > 6) tabDragging_ = true;
    if (!tabDragging_) return;
    HDC dc = GetDC(tabBar_);
    std::vector<RECT> tabs, closes;
    RECT plus;
    ComputeTabRects(dc, tabs, closes, plus);
    ReleaseDC(tabBar_, dc);
    if (tabs.empty()) return;
    int target = 0;
    for (int i = 0; i < (int)tabs.size(); ++i) {
        int center = (tabs[(size_t)i].left + tabs[(size_t)i].right) / 2;
        if (x >= center) target = i;
    }
    if (target != tabPressIdx_) {
        ReorderTab(tabPressIdx_, target);
        tabPressIdx_ = target;
    }
    UpdateTabBar();
}

void App::Impl::OnTabLButtonUp(int x, int y) {
    if (!tabBar_) return;
    if (GetCapture() == tabBar_) ReleaseCapture();
    int idx = tabPressIdx_;
    bool wasClose = tabPressClose_;
    bool wasDragging = tabDragging_;
    tabPressIdx_ = -1;
    tabPressClose_ = false;
    tabDragging_ = false;
    if (idx < 0) return;
    if (wasClose) {
        HDC dc = GetDC(tabBar_);
        std::vector<RECT> tabs, closes;
        RECT plus;
        ComputeTabRects(dc, tabs, closes, plus);
        ReleaseDC(tabBar_, dc);
        POINT pt{x, y};
        if (idx < (int)closes.size() && PtInRect(&closes[(size_t)idx], pt)) CloseSession(idx);
        return;
    }
    if (!wasDragging) ActivateSession(idx);
    else UpdateTabBar();
}

void App::Impl::OnTabContextMenu(int x, int y) {
    if (!tabBar_) return;
    HDC dc = GetDC(tabBar_);
    std::vector<RECT> tabs, closes;
    RECT plus;
    ComputeTabRects(dc, tabs, closes, plus);
    ReleaseDC(tabBar_, dc);
    POINT pt{x, y};
    int idx = -1;
    for (int i = 0; i < (int)tabs.size(); ++i) {
        if (PtInRect(&tabs[(size_t)i], pt)) { idx = i; break; }
    }
    if (idx < 0) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, 1, Tr(L"重命名标签...", L"Rename tab..."));
    AppendMenuW(menu, MF_STRING, 2, Tr(L"复制会话到新标签", L"Duplicate session in new tab"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 3, Tr(L"关闭标签", L"Close tab"));
    POINT screen = pt;
    ClientToScreen(tabBar_, &screen);
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (idx < 0 || idx >= (int)sessions_.size()) return;
    Session* s = sessions_[(size_t)idx].get();
    if (cmd == 1) {
        std::wstring name = s->title;
        if (InputBox(hwnd_, Tr(L"重命名标签", L"Rename Tab"), Tr(L"标签名称：", L"Tab title:"), name)) {
            name = TrimW(name);
            if (!name.empty()) {
                s->title = name;
                s->customTitle = true;
                UpdateTabBar();
                UpdateWindowTitle();
            }
        }
    } else if (cmd == 2) {
        SessionConfig cfg = s->cfg;
        OpenSession(cfg);
    } else if (cmd == 3) {
        CloseSession(idx);
    }
}

LRESULT CALLBACK App::Impl::TabWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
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
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (dc) self->PaintTabs(dc, rc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            self->OnTabLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSEMOVE:
            self->OnTabMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_LBUTTONUP:
            self->OnTabLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_RBUTTONUP:
            self->OnTabContextMenu(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MBUTTONDOWN:
            self->OnTabMouse(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), true);
            return 0;
        case WM_LBUTTONDBLCLK:
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ===========================================================================
// Sessions / SFTP actions
// ===========================================================================

static std::wstring SanitizeLogName(std::wstring s) {
    for (auto& c : s) {
        if (c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' ||
            c == L'\\' || c == L'|' || c == L'?' || c == L'*' || c < 0x20) {
            c = L'_';
        }
    }
    if (s.empty()) s = L"session";
    return s;
}

void App::Impl::OpenSession(const SessionConfig& cfg) {
    SessionConfig sc = cfg;
    if (sc.port <= 0 || sc.port > 65535) sc.port = 22;
    if (sc.name.empty()) sc.name = sc.username + L"@" + sc.host;
    if (sc.backspace != 0 && sc.backspace != 1) sc.backspace = config.defaultBackspace;

    auto sp = std::make_unique<Session>();
    Session* s = sp.get();
    s->id = nextId_++;
    s->cfg = sc;
    s->title = sc.name;
    s->connecting = true;
    s->wantSftp = sc.showSftp;

    s->term = std::make_unique<Terminal>();
    if (!s->term->create(hwnd_, hwnd_, s->id)) return;
    s->term->applyConfig(config);
    s->term->setBackspaceMode(sc.backspace);
    s->term->setCallbacks(
        [this, s](const std::string& bytes) {
            if (broadcast_) {
                for (auto& sp : sessions_) {
                    if (sp->connected && sp->shell) sp->shell->send(bytes);
                }
            } else if (s->shell) {
                s->shell->send(bytes);
            }
        },
        [this, s](int cols, int rows) {
            if (s->shell) s->shell->resize(cols, rows);
            if (IsActive(s)) UpdateStatusBar();
        },
        [this, s](const std::wstring& title) {
            if (!title.empty() && !s->customTitle) s->title = title;
            UpdateTabBar();
            if (IsActive(s)) UpdateStatusBar();
        });
    s->term->setCwdCallback([this, s](const std::string& cwd) {
        if (IsActive(s) && s->sf.connected && s->sftp) RequestSftpList(s, cwd);
    });
    s->term->appendSystem(L"Connecting to " + sc.username + L"@" + sc.host + L":" +
                          std::to_wstring(sc.port) + L" ...");
    if (sc.logSession || config.autoLogSessions) {
        s->logPath = BuildLogFilePath(sc);
        if (s->term->startLogging(s->logPath)) {
            s->term->appendSystem(std::wstring(Tr(L"正在记录终端日志：", L"Logging terminal output to: ")) + s->logPath);
        }
    }

    sessions_.push_back(std::move(sp));
    activeIdx_ = (int)sessions_.size() - 1;
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
    RefreshSidebar();

    SshParams params = BuildSshParams(sc, s->term->cols(), s->term->rows(), config);
    params.sessionId = s->id;
    s->shell = std::make_unique<ShellConnection>(hwnd_, s->id, params);
    s->shell->start();
    FocusActive();
}


std::wstring App::Impl::BuildLogFilePath(const SessionConfig& sc) const {
    std::wstring folder = config.logFolder.empty() ? JoinPathW(ExeDir(), L"logs") : config.logFolder;
    SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t stamp[64];
    swprintf(stamp, 64, L"%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::wstring base = SanitizeLogName(sc.name.empty() ? sc.host : sc.name) + L"_" + SanitizeLogName(sc.host);
    return JoinPathW(folder, base + L"_" + stamp + L".log");
}

void App::Impl::StartSftp(Session* s) {
    if (!s) return;
    if (s->sftp) {
        s->sftp->stop();
        s->sftp.reset();
    }
    s->sf = SftpUiState{};
    s->sf.connecting = true;
    s->sf.status = L"Connecting SFTP...";
    s->sftpPending = 0;
    SshParams params = BuildSshParams(s->cfg, 80, 24, config);
    params.sessionId = s->id;
    s->sftp = std::make_unique<SftpClient>(hwnd_, s->id, params);
    s->sftp->start();
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::StopSftp(Session* s) {
    if (!s) return;
    if (s->sftp) {
        s->sftp->stop();
        s->sftp.reset();
    }
    s->sf.connected = false;
    s->sf.connecting = false;
    s->sf.busy = false;
    s->sf.error.clear();
    s->sf.status = L"Not connected";
    s->sftpPending = 0;
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::CloseSession(int idx) {
    if (idx < 0 || idx >= (int)sessions_.size()) return;
    Session* s = sessions_[(size_t)idx].get();
    if (s->connected && config.confirmClose) {
        std::wstring msg = L"Close session \"" + s->title + L"\"?";
        if (MessageBoxW(hwnd_, msg.c_str(), L"KubaTerm", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
    }
    if (s->shell) { s->shell->stop(); s->shell.reset(); }
    if (s->sftp) { s->sftp->stop(); s->sftp.reset(); }
    if (s->term) { s->term->destroy(); s->term.reset(); }
    sessions_.erase(sessions_.begin() + idx);
    if (sessions_.empty()) {
        activeIdx_ = -1;
    } else if (activeIdx_ == idx) {
        activeIdx_ = std::min(idx, (int)sessions_.size() - 1);
    } else if (activeIdx_ > idx) {
        --activeIdx_;
    }
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
    if (activeIdx_ >= 0) FocusActive();
    else InvalidateRect(hwnd_, nullptr, TRUE);
}

void App::Impl::DisconnectActive() {
    Session* s = ActiveSession();
    if (!s) return;
    if (s->shell) { s->shell->stop(); s->shell.reset(); }
    if (s->sftp) { s->sftp->stop(); s->sftp.reset(); }
    s->connected = false;
    s->connecting = false;
    s->sftpPending = 0;
    s->sf = SftpUiState{};
    if (s->term) {
        s->term->setConnected(false);
        ShowStoppedForSession(s, Tr(L"已由用户断开连接。", L"Disconnected by user."));
    }
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
}

int App::Impl::FindSessionIndex(Session* s) const {
    if (!s) return -1;
    for (int i = 0; i < (int)sessions_.size(); ++i) {
        if (sessions_[(size_t)i].get() == s) return i;
    }
    return -1;
}

void App::Impl::CycleTab(int delta) {
    int n = (int)sessions_.size();
    if (n <= 1) return;
    int idx = activeIdx_;
    if (idx < 0) idx = 0;
    else idx = (idx + delta + n) % n;
    ActivateSession(idx);
}

void App::Impl::ReconnectActive() {
    ReconnectSession(ActiveSession());
}

void App::Impl::ReconnectSession(Session* s) {
    if (!s) return;
    int idx = FindSessionIndex(s);
    if (idx < 0) return;
    if (activeIdx_ != idx) {
        activeIdx_ = idx;
        Layout();
        UpdateTabBar();
        UpdateStatusBar();
    }
    if (s->shell) { s->shell->stop(); s->shell.reset(); }
    if (s->sftp) { s->sftp->stop(); s->sftp.reset(); }
    s->connected = false;
    s->connecting = true;
    s->sftpPending = 0;
    s->sf = SftpUiState{};
    s->id = nextId_++;
    s->wantSftp = s->cfg.showSftp;
    if (s->term) {
        s->term->resetTerminal();
        s->term->setConnected(false);
        s->term->clearEndedState();
        s->term->setBackspaceMode(s->cfg.backspace);
        s->term->appendSystem(L"Reconnecting to " + s->cfg.username + L"@" + s->cfg.host + L":" +
                              std::to_wstring(s->cfg.port) + L" ...");
    }
    SshParams params = BuildSshParams(s->cfg, s->term ? s->term->cols() : 80,
                                      s->term ? s->term->rows() : 24, config);
    params.sessionId = s->id;
    s->shell = std::make_unique<ShellConnection>(hwnd_, s->id, params);
    s->shell->start();
    UpdateTabBar();
    UpdateStatusBar();
    RefreshSidebar();
    if (IsActive(s)) UpdateSftpPanelForActive();
    FocusActive();
}

void App::Impl::ShowStoppedForSession(Session* s, const std::wstring& reason) {
    if (!s || !s->term) return;
    s->term->showEndedPrompt(reason, true,
        [this, s]() {
            if (FindSessionIndex(s) >= 0) ReconnectSession(s);
        },
        [this, s]() {
            // Defer closing: this callback runs inside the terminal's key handler.
            if (FindSessionIndex(s) >= 0)
                PostMessageW(hwnd_, WM_COMMAND, MAKEWPARAM(IDM_SESSION_CLOSE, 0), 0);
        });
}

void App::Impl::ActivateSession(int idx) {
    if (idx < 0 || idx >= (int)sessions_.size()) return;
    if (sessions_[(size_t)idx]->hasActivity) {
        sessions_[(size_t)idx]->hasActivity = false;
        UpdateTabBar();
    }
    if (idx == activeIdx_) { FocusActive(); return; }
    activeIdx_ = idx;
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
    Session* s = ActiveSession();
    if (s && showSftp_ && s->connected && s->wantSftp && (!s->sftp || !s->sftp->isRunning())) {
        StartSftp(s);
    }
    FocusActive();
}

void App::Impl::MenuNewSession() {
    SessionConfig out;
    if (ShowSessionsDialog(hwnd_, config, out, nullptr)) {
        RefreshSidebar();
        OpenSession(out);
    } else {
        RefreshSidebar();
    }
}

void App::Impl::RequestSftpList(Session* s, const std::string& path) {
    if (!s || !s->sftp || !s->sf.connected) return;
    s->sftpPending++;
    s->sf.busy = true;
    s->sf.status = L"Loading " + Utf8ToWide(path) + L"...";
    s->sftp->list(path.empty() ? "." : path);
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::UpdateSftpPanelForActive() {
    if (!sftpPanel_) return;
    Session* s = ActiveSession();
    if (!s) {
        sftpPanel_->setState(false, false, false, "", "", {}, L"");
        return;
    }
    s->sf.busy = (s->sftpPending > 0);
    sftpPanel_->setState(s->sf.connected, s->sf.connecting, s->sf.busy,
                         s->sf.error, s->sf.path, s->sf.entries, s->sf.status);
    sftpPanel_->setPaused(s->sf.paused);
    UpdateTransfersPanel(s);
}

void App::Impl::AddTransferItem(Session* s, int jobId, int kind, const std::wstring& title,
                                const std::wstring& local, const std::string& remote,
                                const std::string& remote2, bool isDir, int conflictMode) {
    if (!s) return;
    TransferItem t;
    t.jobId = jobId;
    t.kind = kind;
    t.title = title;
    t.local = local;
    t.remote = remote;
    t.remote2 = remote2;
    t.isDir = isDir;
    t.conflictMode = conflictMode;
    t.status = 0;
    s->sf.transfers.push_back(t);
    if (s->sf.transfers.size() > 200) s->sf.transfers.erase(s->sf.transfers.begin());
    UpdateTransfersPanel(s);
}

void App::Impl::UpdateTransfersPanel(Session* s) {
    if (!sftpPanel_ || !s) return;
    if (!IsActive(s)) return;
    std::vector<SftpTransferView> views;
    views.reserve(s->sf.transfers.size());
    for (const auto& t : s->sf.transfers) {
        SftpTransferView v;
        v.jobId = t.jobId;
        v.title = t.title;
        v.percent = t.percent;
        std::wstring st;
        switch (t.status) {
            case 0: st = Tr(L"排队中", L"Queued"); break;
            case 1: st = Tr(L"进行中", L"Running"); break;
            case 2: st = Tr(L"完成", L"Done"); break;
            case 3: st = Tr(L"失败", L"Failed"); break;
            case 4: st = Tr(L"已取消", L"Cancelled"); break;
            default: break;
        }
        if (!t.detail.empty() && (t.status == 3 || t.status == 2)) st += L": " + t.detail;
        v.status = st;
        views.push_back(std::move(v));
    }
    sftpPanel_->setTransfers(views);
}

void App::Impl::RetryTransfer(Session* s, int jobId) {
    if (!s || !s->sftp || !s->sf.connected) return;
    TransferItem* item = nullptr;
    for (auto& t : s->sf.transfers) {
        if (t.jobId == jobId) { item = &t; break; }
    }
    if (!item) return;
    if (item->status == 0 || item->status == 1) return;
    item->status = 0;
    item->percent = 0;
    item->detail.clear();
    int newId = 0;
    switch (item->kind) {
        case 0:
            s->sftpPending++;
            newId = s->sftp->upload(item->local, item->remote, item->conflictMode);
            break;
        case 1:
            s->sftpPending++;
            newId = s->sftp->download(item->remote, item->local);
            break;
        case 2:
            s->sftpPending++;
            newId = s->sftp->downloadDir(item->remote, item->local);
            break;
        case 3:
            s->sftpPending++;
            newId = s->sftp->mkdir(item->remote);
            break;
        case 4:
            s->sftpPending++;
            newId = s->sftp->remove(item->remote, item->isDir);
            break;
        case 5:
            s->sftpPending++;
            newId = s->sftp->rename(item->remote, item->remote2);
            break;
        case 6:
            s->sftpPending++;
            newId = s->sftp->download(item->remote, item->local, 0);
            pendingEdits_[newId] = PendingEdit{s->id, item->remote, item->local, item->title};
            break;
        case 8:
            s->sftpPending++;
            newId = s->sftp->createFile(item->remote);
            break;
        default:
            return;
    }
    item->jobId = newId;
    if (item->kind >= 0 && item->kind <= 2 || item->kind == 6) s->sf.busy = true;
    UpdateTransfersPanel(s);
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::ClearDoneTransfers(Session* s) {
    if (!s) return;
    auto& v = s->sf.transfers;
    v.erase(std::remove_if(v.begin(), v.end(), [](const TransferItem& t) {
        return t.status == 2 || t.status == 3 || t.status == 4;
    }), v.end());
    UpdateTransfersPanel(s);
}

std::wstring App::Impl::BuildEditTempPath(int sessionId, const std::wstring& name) {
    wchar_t tmp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(tmp) : ExeDir();
    std::wstring dir = JoinPathW(JoinPathW(base, L"KubaTerm_edit"), std::to_wstring(sessionId));
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return JoinPathW(dir, name);
}

void App::Impl::OpenRemoteBuiltin(Session* s, const std::string& remote, const std::wstring& name) {
    if (!s || !s->sftp || !s->sf.connected) return;
    std::wstring local = BuildEditTempPath(s->id, name);
    int jobId = s->sftp->download(remote, local, 0);
    s->sftpPending++;
    s->sf.busy = true;
    pendingEdits_[jobId] = PendingEdit{s->id, remote, local, name, L"__internal__"};
    AddTransferItem(s, jobId, 6, std::wstring(Tr(L"打开下载 ", L"Open download ")) + name,
                    local, remote);
    s->sf.status = std::wstring(Tr(L"正在下载 ", L"Downloading ")) + name + L"...";
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::EditRemoteFile(Session* s, const std::string& remote, const std::wstring& name,
                               const std::wstring& programOverride) {
    if (!s || !s->sftp || !s->sf.connected) return;
    std::wstring ext = L"*";
    size_t dot = name.rfind(L'.');
    if (dot != std::wstring::npos && dot + 1 < name.size()) ext = ToLowerW(name.substr(dot));
    std::wstring program = programOverride;
    if (program.empty()) {
        auto it = config.openWith.find(ext);
        if (it != config.openWith.end()) program = it->second;
        if (program.empty()) program = config.externalEditor;
    } else if (program == L"__default__") {
        program = config.externalEditor;
    } else if (program == L"__openwith__") {
        // Handled by the Windows "Open with" chooser after download.
    }
    std::wstring local = BuildEditTempPath(s->id, name);
    int jobId = s->sftp->download(remote, local, 0);
    s->sftpPending++;
    s->sf.busy = true;
    pendingEdits_[jobId] = PendingEdit{s->id, remote, local, name, program};
    AddTransferItem(s, jobId, 6, std::wstring(Tr(L"编辑下载 ", L"Edit download ")) + name,
                    local, remote);
    s->sf.status = std::wstring(Tr(L"准备编辑 ", L"Preparing edit ")) + name + L"...";
    if (IsActive(s)) UpdateSftpPanelForActive();
    UpdateStatusBar();
}

void App::Impl::CheckEditWatches() {
    if (editWatches_.empty()) return;
    for (auto& w : editWatches_) {
        Session* s = FindSession(w.sessionId);
        if (!s || !s->sftp || !s->sf.connected) continue;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(w.local.c_str(), GetFileExInfoStandard, &fad)) continue;
        uint64_t size = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        if (CompareFileTime(&fad.ftLastWriteTime, &w.mtime) != 0 || size != w.size) {
            w.mtime = fad.ftLastWriteTime;
            w.size = size;
            int jobId = s->sftp->upload(w.local, w.remote, 0);
            s->sftpPending++;
            s->sf.busy = true;
            AddTransferItem(s, jobId, 0,
                            std::wstring(Tr(L"上传已编辑文件 ", L"Upload edited ")) +
                                Utf8ToWide(RemoteBaseName(w.remote)),
                            w.local, w.remote, "", false, 0);
            s->sf.status = std::wstring(Tr(L"上传已编辑文件 ", L"Uploading edited ")) +
                           Utf8ToWide(RemoteBaseName(w.remote)) + L"...";
            if (IsActive(s)) UpdateSftpPanelForActive();
            UpdateStatusBar();
        }
    }
}

void App::Impl::SetupSftpCallbacks() {
    if (!sftpPanel_) return;
    sftpPanel_->onNavigate = [this](const std::string& path) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        RequestSftpList(s, path);
    };
    sftpPanel_->onRefreshOrReconnect = [this]() {
        Session* s = ActiveSession();
        if (!s) return;
        if (!s->sf.connected || !s->sftp || !s->sftp->isRunning()) {
            if (s->connected) StartSftp(s);
            else if (s->term) s->term->appendSystem(Tr(L"未连接。", L"Not connected."));
        } else {
            RequestSftpList(s, s->sf.path.empty() ? "." : s->sf.path);
        }
    };
    sftpPanel_->onUpload = [this](const std::wstring& local, const std::string& remote) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        DWORD attr = GetFileAttributesW(local.c_str());
        bool isDir = attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->upload(local, remote);
        AddTransferItem(s, jobId, 0,
                        std::wstring(Tr(isDir ? L"上传文件夹 " : L"上传 ", isDir ? L"Upload folder " : L"Upload ")) +
                            BaseNameW(local),
                        local, remote, "", isDir, -1);
        s->sf.status = std::wstring(Tr(isDir ? L"上传文件夹 " : L"上传 ", isDir ? L"Uploading folder " : L"Uploading ")) +
                       BaseNameW(local) + L"...";
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onDownload = [this](const std::string& remote, const std::wstring& local) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->download(remote, local);
        AddTransferItem(s, jobId, 1,
                        std::wstring(Tr(L"下载 ", L"Download ")) + Utf8ToWide(RemoteBaseName(remote)),
                        local, remote);
        s->sf.status = std::wstring(Tr(L"下载 ", L"Downloading ")) + Utf8ToWide(RemoteBaseName(remote)) + L"...";
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onDownloadDir = [this](const std::string& remoteDir, const std::wstring& localDir) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->downloadDir(remoteDir, localDir);
        AddTransferItem(s, jobId, 2,
                        std::wstring(Tr(L"下载文件夹 ", L"Download folder ")) + Utf8ToWide(RemoteBaseName(remoteDir)),
                        localDir, remoteDir, "", true);
        s->sf.status = std::wstring(Tr(L"下载文件夹 ", L"Downloading folder ")) +
                       Utf8ToWide(RemoteBaseName(remoteDir)) + L"...";
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onCancel = [this]() {
        Session* s = ActiveSession();
        if (!s || !s->sftp) return;
        s->sf.status = Tr(L"正在取消...", L"Cancelling...");
        s->sftp->cancel();
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onMkdir = [this](const std::string& path) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->mkdir(path);
        AddTransferItem(s, jobId, 3,
                        std::wstring(Tr(L"新建文件夹 ", L"New Folder ")) + Utf8ToWide(RemoteBaseName(path)),
                        L"", path);
        s->sf.status = Tr(L"正在创建文件夹...", L"Creating folder...");
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onCreateFile = [this](const std::string& path) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->createFile(path);
        AddTransferItem(s, jobId, 8,
                        std::wstring(Tr(L"新建文件 ", L"New File ")) + Utf8ToWide(RemoteBaseName(path)),
                        L"", path);
        s->sf.status = Tr(L"正在创建文件...", L"Creating file...");
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onDelete = [this](const std::string& path, bool isDir) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->remove(path, isDir);
        AddTransferItem(s, jobId, 4,
                        std::wstring(Tr(L"删除 ", L"Delete ")) + Utf8ToWide(RemoteBaseName(path)),
                        L"", path, "", isDir);
        s->sf.status = Tr(L"正在删除...", L"Deleting...");
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onRename = [this](const std::string& oldPath, const std::string& newPath) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->rename(oldPath, newPath);
        AddTransferItem(s, jobId, 5,
                        std::wstring(Tr(L"重命名 ", L"Rename ")) + Utf8ToWide(RemoteBaseName(oldPath)),
                        L"", oldPath, newPath);
        s->sf.status = Tr(L"正在重命名...", L"Renaming...");
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onOpenRemoteInternal = [this](const std::string& remote, const std::wstring& name) {
        Session* s = ActiveSession();
        OpenRemoteBuiltin(s, remote, name);
    };
    sftpPanel_->onOpenRemoteSystem = [this](const std::string& remote, const std::wstring& name) {
        Session* s = ActiveSession();
        EditRemoteFile(s, remote, name, L"__openwith__");
    };
    sftpPanel_->onEditRemote = [this](const std::string& remote, const std::wstring& name) {
        Session* s = ActiveSession();
        OpenRemoteBuiltin(s, remote, name);
    };
    sftpPanel_->onOpenRemoteDefault = [this](const std::string& remote, const std::wstring& name) {
        Session* s = ActiveSession();
        EditRemoteFile(s, remote, name, L"__default__");
    };
    sftpPanel_->onCopyPathToTerminal = [this](const std::string& remote) {
        Session* s = ActiveSession();
        if (s && s->connected && s->shell) s->shell->send(remote);
    };
    sftpPanel_->onEditRemoteWith = [this](const std::string& remote, const std::wstring& name, const std::wstring& program) {
        Session* s = ActiveSession();
        if (!s) return;
        std::wstring ext = L"*";
        size_t dot = name.rfind(L'.');
        if (dot != std::wstring::npos && dot + 1 < name.size()) ext = ToLowerW(name.substr(dot));
        config.openWith[ext] = program;
        config.save();
        EditRemoteFile(s, remote, name, program);
    };
    sftpPanel_->onQueueVisibilityChanged = [this](bool visible) {
        config.sftpQueueVisible = visible;
        config.save();
    };
    sftpPanel_->onRetryTransfer = [this](int jobId) {
        Session* s = ActiveSession();
        RetryTransfer(s, jobId);
    };
    sftpPanel_->onClearDoneTransfers = [this]() {
        Session* s = ActiveSession();
        ClearDoneTransfers(s);
    };
    sftpPanel_->onPauseToggle = [this]() {
        Session* s = ActiveSession();
        if (!s || !s->sftp) return;
        if (s->sf.paused) {
            s->sf.paused = false;
            s->sftp->resume();
            s->sf.status = Tr(L"已继续传输", L"Transfer resumed");
        } else {
            s->sf.paused = true;
            s->sftp->pause();
            s->sf.status = Tr(L"传输已暂停", L"Transfer paused");
        }
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onSetPermissions = [this](const std::string& path, uint32_t perms) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        int jobId = s->sftp->setPermissions(path, perms);
        AddTransferItem(s, jobId, 7, std::wstring(Tr(L"修改权限 ", L"Permissions ")) + Utf8ToWide(RemoteBaseName(path)), L"", path);
        s->sf.status = Tr(L"正在修改权限...", L"Updating permissions...");
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onCopyFilesToClipboard = [this](const std::vector<std::string>& remotes) {
        Session* s = ActiveSession();
        DownloadFilesToClipboard(s, remotes);
    };
    sftpPanel_->onPrepareDragFiles = [this](const std::vector<std::pair<std::string, bool>>& items, std::vector<std::wstring>& localPaths) {
        Session* s = ActiveSession();
        return PrepareDragFiles(s, items, localPaths);
    };
}

void App::Impl::UpdateAllTerminals() {
    for (auto& sp : sessions_) {
        if (sp->term) sp->term->applyConfig(config);
    }
    UpdateStatusBar();
}

void App::Impl::ParsePrefill() {
    hasPrefill_ = false;
    autoConnect_ = false;
    prefill_ = SessionConfig{};
    prefill_.port = 22;
    prefill_.backspace = config.defaultBackspace;
    prefill_.showSftp = config.autoSftp;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--connect" || arg == L"-c") { autoConnect_ = true; continue; }
        if (arg == L"--host" && i + 1 < argc) { prefill_.host = argv[++i]; hasPrefill_ = true; continue; }
        if (arg == L"--user" && i + 1 < argc) { prefill_.username = argv[++i]; continue; }
        if (arg == L"--password" && i + 1 < argc) { prefill_.password = argv[++i]; continue; }
        if (arg == L"--port" && i + 1 < argc) { int p = _wtoi(argv[++i]); if (p > 0 && p <= 65535) prefill_.port = p; continue; }
        if (arg == L"--key" && i + 1 < argc) { prefill_.keyfile = argv[++i]; continue; }
        if (arg == L"--agent") { prefill_.useAgent = true; continue; }
        if (arg == L"--passphrase" && i + 1 < argc) { prefill_.passphrase = argv[++i]; continue; }
        if (arg == L"--proxy" && i + 1 < argc) {
            std::wstring v = ToLowerW(argv[++i]);
            prefill_.proxyType = (v == L"socks5" || v == L"socks") ? 1 : ((v == L"http" || v == L"https") ? 2 : 0);
            continue;
        }
        if (arg == L"--proxy-host" && i + 1 < argc) { prefill_.proxyHost = argv[++i]; continue; }
        if (arg == L"--proxy-port" && i + 1 < argc) { int p = _wtoi(argv[++i]); if (p > 0 && p <= 65535) prefill_.proxyPort = p; continue; }
        if (arg == L"--proxy-user" && i + 1 < argc) { prefill_.proxyUser = argv[++i]; continue; }
        if (arg == L"--proxy-pass" && i + 1 < argc) { prefill_.proxyPass = argv[++i]; continue; }
        if (arg == L"--jump" && i + 1 < argc) {
            std::wstring rest = argv[++i];
            prefill_.useJump = true;
            prefill_.jumpPort = 22;
            size_t at = rest.find_last_of(L'@');
            if (at != std::wstring::npos) {
                prefill_.jumpUser = rest.substr(0, at);
                rest = rest.substr(at + 1);
            }
            size_t colon = rest.rfind(L':');
            if (colon != std::wstring::npos) {
                int p = _wtoi(rest.substr(colon + 1).c_str());
                if (p > 0 && p <= 65535) { prefill_.jumpPort = p; rest = rest.substr(0, colon); }
            }
            prefill_.jumpHost = rest;
            continue;
        }
        if (arg == L"--jump-port" && i + 1 < argc) { int p = _wtoi(argv[++i]); if (p > 0 && p <= 65535) prefill_.jumpPort = p; continue; }
        if (arg == L"--jump-user" && i + 1 < argc) { prefill_.jumpUser = argv[++i]; continue; }
        if (arg == L"--jump-pass" && i + 1 < argc) { prefill_.jumpPassword = argv[++i]; prefill_.jumpAuth = 0; continue; }
        if (arg == L"--jump-key" && i + 1 < argc) { prefill_.jumpKeyfile = argv[++i]; prefill_.jumpAuth = 1; continue; }
        if (arg == L"--jump-passphrase" && i + 1 < argc) { prefill_.jumpPassphrase = argv[++i]; continue; }
        if (arg == L"--jump-agent") { prefill_.jumpAuth = 2; continue; }
        if (arg == L"--name" && i + 1 < argc) { prefill_.name = argv[++i]; continue; }
        if (arg == L"--bs" && i + 1 < argc) { std::wstring v = ToLowerW(argv[++i]); prefill_.backspace = (v == L"bs" || v == L"^h" || v == L"8") ? 1 : 0; continue; }
        if (arg == L"--no-sftp") { prefill_.showSftp = false; continue; }
        if (arg.empty() || arg[0] == L'-') continue;
        std::wstring s = arg;
        if (s.rfind(L"ssh://", 0) == 0) s = s.substr(6);
        size_t slash = s.find(L'/');
        if (slash != std::wstring::npos) s = s.substr(0, slash);
        std::wstring user;
        std::wstring rest = s;
        size_t at = rest.find_last_of(L'@');
        if (at != std::wstring::npos) {
            user = rest.substr(0, at);
            rest = rest.substr(at + 1);
        }
        std::wstring host = rest;
        int port = 22;
        size_t colon = rest.rfind(L':');
        if (colon != std::wstring::npos && rest.find(L']') == std::wstring::npos) {
            std::wstring ps = rest.substr(colon + 1);
            int p = _wtoi(ps.c_str());
            if (p > 0 && p <= 65535) {
                port = p;
                host = rest.substr(0, colon);
            }
        }
        if (host.empty()) continue;
        prefill_ = SessionConfig{};
        prefill_.host = host;
        prefill_.port = port;
        prefill_.username = user;
        prefill_.password.clear();
        prefill_.backspace = config.defaultBackspace;
        prefill_.showSftp = config.autoSftp;
        if (!user.empty()) prefill_.name = user + L"@" + host;
        hasPrefill_ = true;
        break;
    }
    LocalFree(argv);
}

#include "app_impl.inc"
