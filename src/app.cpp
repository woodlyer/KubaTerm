#include "app.h"
#include "config.h"
#include "terminal.h"
#include "ssh_client.h"
#include "sftp_client.h"
#include "sftp_panel.h"
#include "dialogs.h"
#include "resource.h"
#include <shellapi.h>
#include <windowsx.h>

static const wchar_t* kMainClass = L"KubaTermMain";
static const wchar_t* kTabClass = L"KubaTermTabBar";
static const wchar_t* kRailClass = L"KubaTermIconRail";
static const wchar_t* kSessionsClass = L"KubaTermSessionsList";
static const int IDC_QUICK_CONNECT = 29001;
static const int kRailWidth = 34;
static const int kTopBarHeight = 30;

struct SftpUiState {
    bool connected = false;
    bool connecting = false;
    bool busy = false;
    std::string error;
    std::string path;
    std::vector<SftpEntry> entries;
    std::wstring status;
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
    std::unique_ptr<SftpPanel> sftpPanel_;

    HFONT uiFont_ = nullptr;
    HFONT tabFont_ = nullptr;
    HFONT welcomeFont_ = nullptr;

    std::vector<RECT> tabRects_;
    std::vector<RECT> closeRects_;
    RECT plusRect_{};

    bool hasPrefill_ = false;
    bool autoConnect_ = false;
    std::wstring lastFind_;
    SessionConfig prefill_;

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
    void ActivateSession(int idx);
    void FocusActive();
    void MenuNewSession();
    void SetupSftpCallbacks();
    void UpdateSftpPanelForActive();
    void UpdateAllTerminals();
    void RequestSftpList(Session* s, const std::string& path);
    void ParsePrefill();

    void OnShellState(ShellStateMsg* msg);
    void OnShellData(ShellDataMsg* msg);
    void OnSftpResult(SftpResult* r);
    void OnHostKeyPrompt(HostKeyPrompt* p);

    void ExecuteMenuCommand(int id);
    void UpdateSavedMenu();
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
        wc.style = CS_HREDRAW | CS_VREDRAW;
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
    HMENU menu = LoadMenuW(hInst, MAKEINTRESOURCEW(IDR_MAINMENU));
    if (menu) SetMenu(hwnd_, menu);
    accel_ = LoadAcceleratorsW(hInst, MAKEINTRESOURCEW(IDR_ACCEL));
    createChildren();
    centerWindow();
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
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
        SendMessageW(quickEdit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Quick connect...");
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
    std::wstring t = a ? (a->title + L" - KubaTerm") : L"KubaTerm";
    SetWindowTextW(hwnd_, t.c_str());
}

void App::Impl::RefreshSidebar() {
    if (railWnd_) InvalidateRect(railWnd_, nullptr, FALSE);
    if (sessionsWnd_) InvalidateRect(sessionsWnd_, nullptr, FALSE);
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

    int contentY = tabH;
    int contentH = std::max(0, H - tabH - statusH);
    bool showSidebar = showSftp_;
    int sideW = showSidebar ? std::max(180, std::min(W - 240, sftpWidth_)) : 0;
    int gap = showSidebar ? 4 : 0;

    if (quickEdit_) {
        if (showSidebar) {
            MoveWindow(quickEdit_, 4, 3, std::max(40, sideW - 6), tabH - 6, TRUE);
            ShowWindow(quickEdit_, SW_SHOW);
        } else {
            ShowWindow(quickEdit_, SW_HIDE);
        }
    }
    if (railWnd_) {
        if (showSidebar) {
            MoveWindow(railWnd_, 0, contentY, kRailWidth, contentH, TRUE);
            ShowWindow(railWnd_, SW_SHOW);
        } else {
            ShowWindow(railWnd_, SW_HIDE);
        }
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
    if (tabBar_) MoveWindow(tabBar_, rightX, 0, rightW, tabH, TRUE);

    for (int i = 0; i < (int)sessions_.size(); ++i) {
        Session* s = sessions_[(size_t)i].get();
        if (!s->term || !s->term->hwnd()) continue;
        MoveWindow(s->term->hwnd(), rightX, contentY, rightW, std::max(1, contentH), FALSE);
        ShowWindow(s->term->hwnd(), (i == activeIdx_) ? SW_SHOW : SW_HIDE);
    }
    if (showSidebar && sidebarTab_ == 1) UpdateSftpPanelForActive();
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
        setPart(0, L"No session");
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
    if (s->connected) part0 = L"Connected: " + s->cfg.username + L"@" + hostPort + route;
    else if (s->connecting) part0 = L"Connecting: " + s->cfg.username + L"@" + hostPort + route;
    else part0 = L"Disconnected: " + s->cfg.username + L"@" + hostPort + route;
    setPart(0, part0);
    int cols = s->term ? s->term->cols() : 0;
    int rows = s->term ? s->term->rows() : 0;
    setPart(1, std::to_wstring(cols) + L"x" + std::to_wstring(rows) + L"  UTF-8");
    setPart(2, s->cfg.backspace ? L"BS: ^H (0x08)" : L"BS: ^? (DEL)");
    std::wstring sf = s->sf.status;
    if (sf.empty()) sf = s->sf.connected ? L"SFTP connected" : L"SFTP not connected";
    setPart(3, sf);
}

void App::Impl::UpdateTabBar() {
    if (tabBar_) InvalidateRect(tabBar_, nullptr, FALSE);
}

void App::Impl::ComputeTabRects(HDC dc, std::vector<RECT>& tabs, std::vector<RECT>& closes, RECT& plus) {
    tabs.clear();
    closes.clear();
    int x = 4;
    HGDIOBJ old = SelectObject(dc, tabFont_ ? tabFont_ : uiFont_);
    for (int i = 0; i < (int)sessions_.size(); ++i) {
        Session* s = sessions_[(size_t)i].get();
        std::wstring title = std::to_wstring(i + 1) + L". " + s->title;
        if (title.size() > 36) title = title.substr(0, 35) + L"...";
        SIZE sz{};
        GetTextExtentPoint32W(dc, title.c_str(), (int)title.size(), &sz);
        int w = std::min(230, std::max(120, (int)sz.cx + 48));
        RECT r{x, 3, x + w, kTopBarHeight};
        RECT cr{r.right - 20, r.top + 6, r.right - 5, r.bottom - 5};
        tabs.push_back(r);
        closes.push_back(cr);
        x += w + 2;
    }
    SelectObject(dc, old);
    plus = {x + 4, 5, x + 30, kTopBarHeight - 3};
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

        HPEN pen = CreatePen(PS_SOLID, 1, active ? RGB(32, 32, 32) : RGB(196, 196, 196));
        HBRUSH tb = CreateSolidBrush(active ? RGB(43, 43, 43) : RGB(228, 228, 228));
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBr = SelectObject(dc, tb);
        RoundRect(dc, r.left, r.top, r.right, r.bottom + 3, 6, 6);
        SelectObject(dc, oldBr);
        SelectObject(dc, oldPen);
        DeleteObject(tb);
        DeleteObject(pen);

        // Connection status dot
        COLORREF dot = RGB(140, 148, 158);
        if (s->connected) dot = RGB(46, 204, 113);
        else if (s->connecting) dot = RGB(245, 166, 35);
        else if (!s->connected && s->term) dot = RGB(220, 82, 82);
        HBRUSH db = CreateSolidBrush(dot);
        HPEN dp = CreatePen(PS_SOLID, 1, dot);
        oldPen = SelectObject(dc, dp);
        oldBr = SelectObject(dc, db);
        Ellipse(dc, r.left + 9, r.top + 9, r.left + 16, r.top + 16);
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
            self->OnTabMouse(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false);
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
        [s](const std::string& bytes) {
            if (s->shell) s->shell->send(bytes);
        },
        [this, s](int cols, int rows) {
            if (s->shell) s->shell->resize(cols, rows);
            if (IsActive(s)) UpdateStatusBar();
        },
        [this, s](const std::wstring& title) {
            if (!title.empty()) s->title = title;
            UpdateTabBar();
            if (IsActive(s)) UpdateStatusBar();
        });
    s->term->appendSystem(L"Connecting to " + sc.username + L"@" + sc.host + L":" +
                          std::to_wstring(sc.port) + L" ...");

    sessions_.push_back(std::move(sp));
    activeIdx_ = (int)sessions_.size() - 1;
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
    RefreshSidebar();

    SshParams params = BuildSshParams(sc, s->term->cols(), s->term->rows(), config);
    s->shell = std::make_unique<ShellConnection>(hwnd_, s->id, params);
    s->shell->start();
    FocusActive();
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
        s->term->appendSystem(L"Disconnected by user.");
    }
    Layout();
    UpdateTabBar();
    UpdateStatusBar();
}

void App::Impl::ReconnectActive() {
    Session* s = ActiveSession();
    if (!s) return;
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
        s->term->setBackspaceMode(s->cfg.backspace);
        s->term->appendSystem(L"Reconnecting to " + s->cfg.username + L"@" + s->cfg.host + L":" +
                              std::to_wstring(s->cfg.port) + L" ...");
    }
    SshParams params = BuildSshParams(s->cfg, s->term ? s->term->cols() : 80,
                                      s->term ? s->term->rows() : 24, config);
    s->shell = std::make_unique<ShellConnection>(hwnd_, s->id, params);
    s->shell->start();
    UpdateTabBar();
    UpdateStatusBar();
    RefreshSidebar();
    if (IsActive(s)) UpdateSftpPanelForActive();
    FocusActive();
}

void App::Impl::ActivateSession(int idx) {
    if (idx < 0 || idx >= (int)sessions_.size()) return;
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
            else if (s->term) s->term->appendSystem(L"Not connected.");
        } else {
            RequestSftpList(s, s->sf.path.empty() ? "." : s->sf.path);
        }
    };
    sftpPanel_->onUpload = [this](const std::wstring& local, const std::string& remote) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        s->sf.status = L"Uploading " + Utf8ToWide(RemoteBaseName(remote)) + L"...";
        s->sftp->upload(local, remote);
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onDownload = [this](const std::string& remote, const std::wstring& local) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        s->sf.status = L"Downloading " + Utf8ToWide(RemoteBaseName(remote)) + L"...";
        s->sftp->download(remote, local);
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onDownloadDir = [this](const std::string& remoteDir, const std::wstring& localDir) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        s->sf.status = L"Downloading folder " + Utf8ToWide(RemoteBaseName(remoteDir)) + L"...";
        s->sftp->downloadDir(remoteDir, localDir);
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onCancel = [this]() {
        Session* s = ActiveSession();
        if (!s || !s->sftp) return;
        s->sf.status = L"Cancelling...";
        s->sftp->cancel();
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onMkdir = [this](const std::string& path) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        s->sf.status = L"Creating folder...";
        s->sftp->mkdir(path);
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onDelete = [this](const std::string& path, bool isDir) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        s->sf.status = L"Deleting...";
        s->sftp->remove(path, isDir);
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
    };
    sftpPanel_->onRename = [this](const std::string& oldPath, const std::string& newPath) {
        Session* s = ActiveSession();
        if (!s || !s->sf.connected || !s->sftp) return;
        s->sftpPending++;
        s->sf.busy = true;
        s->sf.status = L"Renaming...";
        s->sftp->rename(oldPath, newPath);
        if (IsActive(s)) UpdateSftpPanelForActive();
        UpdateStatusBar();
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
