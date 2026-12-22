#include "sftp_panel.h"
#include "resource.h"
#include "dialogs.h"
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>

static const wchar_t* kSftpPanelClass = L"KubaSftpPanel";

struct SftpPanel::Impl {
    HWND hwnd_ = nullptr;
    HWND notify_ = nullptr;
    HWND title_ = nullptr;
    HWND pathEdit_ = nullptr;
    HWND btnUp_ = nullptr;
    HWND btnRefresh_ = nullptr;
    HWND btnUpload_ = nullptr;
    HWND btnDownload_ = nullptr;
    HWND btnMkdir_ = nullptr;
    HWND btnUploadDir_ = nullptr;
    HWND btnDelete_ = nullptr;
    HWND btnRename_ = nullptr;
    HWND btnCancel_ = nullptr;
    HWND list_ = nullptr;
    HWND statusLabel_ = nullptr;
    HWND tooltip_ = nullptr;
    HFONT font_ = nullptr;
    HFONT iconFont_ = nullptr;

    HIMAGELIST sysImages_ = nullptr;
    int folderIcon_ = 0;
    int fileIcon_ = 0;

    bool connected_ = false;
    bool connecting_ = false;
    bool busy_ = false;
    std::string error_;
    std::string path_;
    std::vector<SftpEntry> entries_;
    std::wstring status_;
    std::vector<std::string> history_;
    int historyIdx_ = -1;
    bool navigatingHistory_ = false;

    SftpPanel* owner_ = nullptr;

    bool create(SftpPanel* owner, HWND parent, HWND notify);
    void destroy();
    void layout();
    void refreshList();
    void updateControls();
    void updateStatus();
    void navigate(const std::string& path);
    void goUp();
    void goBack();
    void goForward();
    bool handleNavKey(UINT msg, WPARAM wParam);
    void doUpload();
    void doUploadDir();
    void doDownloadSelected();
    void downloadEntry(const SftpEntry& e);
    void doMkdir();
    void doDelete();
    void doRename();
    void openSelected();
    std::vector<SftpEntry> selectedEntries() const;
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK PathEditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK ListViewSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT handle(HWND, UINT, WPARAM, LPARAM);
};

SftpPanel::SftpPanel() : impl_(std::make_unique<Impl>()) {}
SftpPanel::~SftpPanel() { if (impl_) impl_->destroy(); }
bool SftpPanel::create(HWND parent, HWND notify) {
    impl_->owner_ = this;
    return impl_->create(this, parent, notify);
}
HWND SftpPanel::hwnd() const { return impl_->hwnd_; }
void SftpPanel::resizeTo(int x, int y, int w, int h) {
    if (impl_->hwnd_) {
        MoveWindow(impl_->hwnd_, x, y, w, h, TRUE);
    }
}
void SftpPanel::setState(bool connected, bool connecting, bool busy, const std::string& error,
                         const std::string& path, const std::vector<SftpEntry>& entries,
                         const std::wstring& status) {
    bool wasConnected = impl_->connected_;
    impl_->connected_ = connected;
    impl_->connecting_ = connecting;
    impl_->busy_ = busy;
    impl_->error_ = error;
    bool pathChanged = (impl_->path_ != path);
    if (!connected && wasConnected) {
        impl_->history_.clear();
        impl_->historyIdx_ = -1;
        impl_->navigatingHistory_ = false;
    }
    if (connected && !path.empty() && pathChanged) {
        if (impl_->navigatingHistory_) {
            impl_->navigatingHistory_ = false;
        } else if (impl_->historyIdx_ < 0 || impl_->history_[(size_t)impl_->historyIdx_] != path) {
            if (impl_->historyIdx_ + 1 < (int)impl_->history_.size()) {
                impl_->history_.resize((size_t)(impl_->historyIdx_ + 1));
            }
            impl_->history_.push_back(path);
            if (impl_->history_.size() > 100) {
                impl_->history_.erase(impl_->history_.begin());
            }
            impl_->historyIdx_ = (int)impl_->history_.size() - 1;
        }
    }
    bool entriesChanged = (impl_->entries_.size() != entries.size());
    if (!entriesChanged) {
        for (size_t i = 0; i < entries.size(); ++i) {
            if (impl_->entries_[i].name != entries[i].name || impl_->entries_[i].size != entries[i].size ||
                impl_->entries_[i].isDir != entries[i].isDir || impl_->entries_[i].mtime != entries[i].mtime) {
                entriesChanged = true;
                break;
            }
        }
    }
    impl_->path_ = path;
    impl_->entries_ = entries;
    impl_->status_ = status;
    if (impl_->pathEdit_ && pathChanged) {
        SetWindowTextW(impl_->pathEdit_, Utf8ToWide(path).c_str());
    }
    if (entriesChanged || pathChanged) impl_->refreshList();
    impl_->updateControls();
    impl_->updateStatus();
}
void SftpPanel::setStatus(const std::wstring& status) {
    impl_->status_ = status;
    impl_->updateStatus();
}

// ===========================================================================
// Impl
// ===========================================================================
bool SftpPanel::Impl::create(SftpPanel* owner, HWND parent, HWND notify) {
    owner_ = owner;
    notify_ = notify;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = WndProc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kSftpPanelClass;
        RegisterClassExW(&wc);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, kSftpPanelClass, L"", WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE,
                            0, 0, 340, 600, parent, nullptr, g_hInst, this);
    if (!hwnd_) return false;
    DragAcceptFiles(hwnd_, TRUE);
    return true;
}

void SftpPanel::Impl::destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
    if (iconFont_) {
        DeleteObject(iconFont_);
        iconFont_ = nullptr;
    }
}

LRESULT CALLBACK SftpPanel::Impl::PathEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = (Impl*)ref;
    if (self && msg == WM_SYSKEYDOWN && self->handleNavKey(msg, wParam)) return 0;
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        wchar_t buf[2048];
        buf[0] = 0;
        GetWindowTextW(hwnd, buf, 2048);
        if (self) self->navigate(WideToUtf8(TrimW(buf)));
        return 0;
    }
    if (msg == WM_CHAR && (wParam == 0x0D || wParam == 0x0A)) return 0;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, PathEditSubclass, 1);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SftpPanel::Impl::ListViewSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = (Impl*)ref;
    if (self) {
        if ((msg == WM_SYSKEYDOWN || msg == WM_KEYDOWN) && self->handleNavKey(msg, wParam)) {
            return 0;
        }
        if (msg == WM_XBUTTONDOWN) {
            WORD btn = GET_XBUTTON_WPARAM(wParam);
            if (btn == XBUTTON1) { self->goBack(); return TRUE; }
            if (btn == XBUTTON2) { self->goForward(); return TRUE; }
        }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, ListViewSubclass, 2);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SftpPanel::Impl::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Impl* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lParam;
        self = (Impl*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        if (self) self->hwnd_ = hwnd;
    } else {
        self = (Impl*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self) return self->handle(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static HFONT CreateUiFont() {
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        return CreateFontIndirectW(&ncm.lfMessageFont);
    }
    return (HFONT)GetStockObject(DEFAULT_GUI_FONT);
}

static HWND MakeControl(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD exStyle,
                        HWND parent, int id, HFONT font) {
    HWND h = CreateWindowExW(exStyle, cls, text, style | WS_CHILD | WS_VISIBLE,
                             0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, g_hInst, nullptr);
    if (h && font) SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE);
    return h;
}

LRESULT SftpPanel::Impl::handle(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            font_ = CreateUiFont();
            iconFont_ = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_SWISS, L"Segoe UI Symbol");
            if (!iconFont_) iconFont_ = font_;
            title_ = MakeControl(L"STATIC", L"SSH browser (SFTP)", SS_LEFT | SS_CENTERIMAGE, 0, hwnd, IDC_SFTP_TITLE, font_);
            pathEdit_ = MakeControl(L"EDIT", L"", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, hwnd, IDC_SFTP_PATH, font_);
            SetWindowSubclass(pathEdit_, PathEditSubclass, 1, (DWORD_PTR)this);

            btnUp_ = MakeControl(L"BUTTON", L"\u2191", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_UP, iconFont_);
            btnDownload_ = MakeControl(L"BUTTON", L"\u2193", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_DOWNLOAD, iconFont_);
            btnUpload_ = MakeControl(L"BUTTON", L"\u21A5", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_UPLOAD, iconFont_);
            btnRefresh_ = MakeControl(L"BUTTON", L"\u21BB", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_REFRESH, iconFont_);
            btnMkdir_ = MakeControl(L"BUTTON", L"+", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_MKDIR, iconFont_);
            btnUploadDir_ = MakeControl(L"BUTTON", L"\u2934", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_UPLOAD_DIR, iconFont_);
            btnRename_ = MakeControl(L"BUTTON", L"\u270E", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_RENAME, iconFont_);
            btnDelete_ = MakeControl(L"BUTTON", L"\u2715", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_DELETE, iconFont_);
            btnCancel_ = MakeControl(L"BUTTON", L"\u25A0", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_CANCEL, iconFont_);
            statusLabel_ = MakeControl(L"STATIC", L"Not connected", SS_LEFT | SS_CENTERIMAGE | SS_PATHELLIPSIS, 0, hwnd, IDC_SFTP_STATUS, font_);

            tooltip_ = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr,
                                       WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                                       CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                                       hwnd, nullptr, g_hInst, nullptr);
            if (tooltip_) {
                auto addTip = [&](HWND ctrl, const wchar_t* text) {
                    if (!ctrl) return;
                    TOOLINFOW ti{};
                    ti.cbSize = sizeof(ti);
                    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                    ti.hwnd = hwnd;
                    ti.uId = (UINT_PTR)ctrl;
                    ti.lpszText = (LPWSTR)text;
                    SendMessageW(tooltip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
                };
                addTip(btnUp_, L"Up to parent folder");
                addTip(btnDownload_, L"Download selected");
                addTip(btnUpload_, L"Upload files");
                addTip(btnRefresh_, L"Refresh / Reconnect");
                addTip(btnMkdir_, L"New folder");
                addTip(btnUploadDir_, L"Upload folder");
                addTip(btnRename_, L"Rename");
                addTip(btnDelete_, L"Delete selected");
                addTip(btnCancel_, L"Cancel transfer");
            }

            list_ = MakeControl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | WS_TABSTOP,
                                WS_EX_CLIENTEDGE, hwnd, IDC_SFTP_LIST, font_);
            SetWindowSubclass(list_, ListViewSubclass, 2, (DWORD_PTR)this);
            SendMessageW(list_, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
            auto addCol = [&](int idx, const wchar_t* name, int width, int fmt) {
                col.fmt = fmt;
                col.cx = width;
                col.pszText = (LPWSTR)name;
                ListView_InsertColumn(list_, idx, &col);
            };
            addCol(0, L"Name", 136, LVCFMT_LEFT);
            addCol(1, L"Size", 64, LVCFMT_RIGHT);
            addCol(2, L"Last modified", 112, LVCFMT_LEFT);
            addCol(3, L"Owner", 60, LVCFMT_LEFT);
            addCol(4, L"Group", 60, LVCFMT_LEFT);
            addCol(5, L"Access", 84, LVCFMT_LEFT);

            SHFILEINFOW sfi{};
            HIMAGELIST himl = (HIMAGELIST)SHGetFileInfoW(L"folder", FILE_ATTRIBUTE_DIRECTORY, &sfi, sizeof(sfi),
                                                         SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES);
            if (himl) {
                sysImages_ = himl;
                ListView_SetImageList(list_, himl, LVSIL_SMALL);
                folderIcon_ = sfi.iIcon;
            }
            SHFILEINFOW sfi2{};
            if (SHGetFileInfoW(L"file.txt", FILE_ATTRIBUTE_NORMAL, &sfi2, sizeof(sfi2),
                               SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES)) {
                fileIcon_ = sfi2.iIcon;
            }
            updateControls();
            layout();
            return 0;
        }
        case WM_SIZE:
            layout();
            return 0;
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wParam;
            SetBkMode(dc, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        case WM_DROPFILES: {
            HDROP drop = (HDROP)wParam;
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                UINT len = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring path(len + 1, L'\0');
                DragQueryFileW(drop, i, path.data(), len + 1);
                path.resize(wcslen(path.c_str()));
                std::string remote = RemoteJoin(path_, WideToUtf8(BaseNameW(path)));
                if (owner_ && owner_->onUpload) owner_->onUpload(path, remote);
            }
            DragFinish(drop);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == IDC_SFTP_PATH && code == EN_CHANGE) return 0;
            if (id == IDC_SFTP_UP) {
                if (!path_.empty()) navigate(RemoteDirName(path_));
                return 0;
            }
            if (id == IDC_SFTP_REFRESH) {
                if (!connected_ || busy_) {
                    if (owner_ && owner_->onRefreshOrReconnect) owner_->onRefreshOrReconnect();
                } else {
                    if (owner_ && owner_->onNavigate) owner_->onNavigate(path_);
                }
                return 0;
            }
            if (id == IDC_SFTP_UPLOAD) { doUpload(); return 0; }
            if (id == IDC_SFTP_UPLOAD_DIR) { doUploadDir(); return 0; }
            if (id == IDC_SFTP_CANCEL) {
                if (owner_ && owner_->onCancel) owner_->onCancel();
                return 0;
            }
            if (id == IDC_SFTP_DOWNLOAD) { doDownloadSelected(); return 0; }
            if (id == IDC_SFTP_MKDIR) { doMkdir(); return 0; }
            if (id == IDC_SFTP_DELETE) { doDelete(); return 0; }
            if (id == IDC_SFTP_RENAME) { doRename(); return 0; }
            break;
        }
        case WM_NOTIFY: {
            auto* nm = (NMHDR*)lParam;
            if (nm && nm->hwndFrom == list_) {
                if (nm->code == NM_DBLCLK) {
                    openSelected();
                    return 0;
                }
                if (nm->code == LVN_KEYDOWN) {
                    auto* kd = (NMLVKEYDOWN*)lParam;
                    if (kd->wVKey == VK_DELETE) { doDelete(); return 0; }
                    if (kd->wVKey == VK_RETURN) { openSelected(); return 0; }
                    if (kd->wVKey == VK_F5) {
                        if (owner_ && owner_->onNavigate) owner_->onNavigate(path_);
                        return 0;
                    }
                }
            }
            break;
        }
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN: {
            if (handleNavKey(msg, wParam)) return 0;
            break;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Handle Enter in path edit via subclass? Simpler: handle WM_KEYDOWN on edit in main loop not possible.
// Use WM_COMMAND EN_CHANGE above won't give Enter. We'll use a small subclass for the edit.

void SftpPanel::Impl::layout() {
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    int m = 4;
    int y = 4;
    MoveWindow(title_, m + 2, y, std::max(60, W - 2 * m - 2), 18, TRUE);
    y += 22;

    // Single compact row of 24x24 icon buttons (like MobaXterm)
    int x = m;
    const int bw = 24;
    const int bh = 24;
    auto placeBtn = [&](HWND b) {
        MoveWindow(b, x, y, bw, bh, TRUE);
        x += bw + 2;
    };
    placeBtn(btnUp_);
    placeBtn(btnDownload_);
    placeBtn(btnUpload_);
    placeBtn(btnRefresh_);
    placeBtn(btnMkdir_);
    placeBtn(btnUploadDir_);
    placeBtn(btnRename_);
    placeBtn(btnDelete_);
    placeBtn(btnCancel_);
    y += bh + 4;

    MoveWindow(pathEdit_, m, y, std::max(60, W - 2 * m), 22, TRUE);
    y += 26;

    int listH = std::max(40, H - y - 22);
    MoveWindow(list_, m, y, std::max(50, W - 2 * m), listH, TRUE);
    MoveWindow(statusLabel_, m, y + listH + 2, std::max(50, W - 2 * m), 18, TRUE);
}

void SftpPanel::Impl::refreshList() {
    if (!list_) return;
    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list_);
    int itemIdx = 0;
    if (connected_ && !path_.empty() && path_ != "/") {
        LVITEMW up{};
        up.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        up.iItem = itemIdx++;
        up.pszText = (LPWSTR)L"..";
        up.iImage = folderIcon_;
        up.lParam = (LPARAM)-1;
        SendMessageW(list_, LVM_INSERTITEMW, 0, (LPARAM)&up);
    }
    for (size_t i = 0; i < entries_.size(); ++i) {
        const SftpEntry& e = entries_[i];
        std::wstring name = Utf8ToWide(e.name);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        item.iItem = itemIdx++;
        item.pszText = name.data();
        item.iImage = e.isDir ? folderIcon_ : fileIcon_;
        item.lParam = (LPARAM)i;
        int row = (int)SendMessageW(list_, LVM_INSERTITEMW, 0, (LPARAM)&item);
        if (row >= 0) {
            if (!e.isDir) {
                std::wstring sz = FormatSize(e.size);
                ListView_SetItemText(list_, row, 1, sz.data());
            }
            std::wstring tm = FormatTime(e.mtime);
            ListView_SetItemText(list_, row, 2, tm.data());
            if (!e.owner.empty()) {
                std::wstring ow = Utf8ToWide(e.owner);
                ListView_SetItemText(list_, row, 3, ow.data());
            }
            if (!e.group.empty()) {
                std::wstring gr = Utf8ToWide(e.group);
                ListView_SetItemText(list_, row, 4, gr.data());
            }
            if (!e.access.empty()) {
                std::wstring ac = Utf8ToWide(e.access);
                ListView_SetItemText(list_, row, 5, ac.data());
            }
        }
    }
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list_, nullptr, TRUE);
}

void SftpPanel::Impl::updateControls() {
    bool canOps = connected_ && !busy_;
    EnableWindow(btnUp_, connected_ && path_ != "/");
    EnableWindow(btnRefresh_, TRUE);
    EnableWindow(btnUpload_, canOps);
    EnableWindow(btnUploadDir_, canOps);
    EnableWindow(btnDownload_, canOps);
    EnableWindow(btnMkdir_, canOps);
    EnableWindow(btnDelete_, canOps);
    EnableWindow(btnRename_, canOps);
    EnableWindow(btnCancel_, connected_ && busy_);
    EnableWindow(pathEdit_, TRUE);
    EnableWindow(list_, TRUE);
}

void SftpPanel::Impl::updateStatus() {
    if (!statusLabel_) return;
    std::wstring text = status_;
    if (text.empty()) {
        if (connecting_) text = L"Connecting SFTP...";
        else if (connected_) text = L"Connected - " + Utf8ToWide(path_);
        else if (!error_.empty()) text = L"SFTP error: " + Utf8ToWide(error_);
        else text = L"Not connected";
    }
    SetWindowTextW(statusLabel_, text.c_str());
}

void SftpPanel::Impl::navigate(const std::string& path) {
    std::string p = TrimA(path);
    if (p.empty()) return;
    if (owner_ && owner_->onNavigate) owner_->onNavigate(p);
}

void SftpPanel::Impl::goUp() {
    if (!connected_ || path_.empty() || path_ == "/") return;
    navigate(RemoteDirName(path_));
}

void SftpPanel::Impl::goBack() {
    if (!connected_ || historyIdx_ <= 0) return;
    --historyIdx_;
    navigatingHistory_ = true;
    navigate(history_[(size_t)historyIdx_]);
}

void SftpPanel::Impl::goForward() {
    if (!connected_ || historyIdx_ + 1 >= (int)history_.size()) return;
    ++historyIdx_;
    navigatingHistory_ = true;
    navigate(history_[(size_t)historyIdx_]);
}

bool SftpPanel::Impl::handleNavKey(UINT msg, WPARAM wParam) {
    bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    if (msg == WM_SYSKEYDOWN && alt) {
        if (wParam == VK_LEFT) { goBack(); return true; }
        if (wParam == VK_RIGHT) { goForward(); return true; }
        if (wParam == VK_UP) { goUp(); return true; }
    }
    if (msg == WM_KEYDOWN && !alt && wParam == VK_BACK) {
        goUp();
        return true;
    }
    return false;
}

void SftpPanel::Impl::doUpload() {
    if (!connected_ || busy_) return;
    std::vector<std::wstring> files;
    PickOpenFile(hwnd_, true, &files);
    for (auto& f : files) {
        std::string remote = RemoteJoin(path_, WideToUtf8(BaseNameW(f)));
        if (owner_ && owner_->onUpload) owner_->onUpload(f, remote);
    }
}

void SftpPanel::Impl::downloadEntry(const SftpEntry& e) {
    if (e.isDir) {
        navigate(RemoteJoin(path_, e.name));
        return;
    }
    std::wstring defName = Utf8ToWide(e.name);
    std::wstring local = PickSaveFile(hwnd_, defName);
    if (local.empty()) return;
    std::string remote = RemoteJoin(path_, e.name);
    if (owner_ && owner_->onDownload) owner_->onDownload(remote, local);
}

void SftpPanel::Impl::doUploadDir() {
    if (!connected_ || busy_) return;
    std::wstring folder = PickFolder(hwnd_, L"Select folder to upload");
    if (folder.empty()) return;
    std::string remote = RemoteJoin(path_, WideToUtf8(BaseNameW(folder)));
    if (owner_ && owner_->onUpload) owner_->onUpload(folder, remote);
}

void SftpPanel::Impl::doDownloadSelected() {
    if (!connected_ || busy_) return;
    auto sel = selectedEntries();
    if (sel.empty()) {
        if (statusLabel_) SetWindowTextW(statusLabel_, L"Select a file to download.");
        return;
    }
    if (sel.size() == 1 && !sel[0].isDir) {
        downloadEntry(sel[0]);
        return;
    }
    if (sel.size() == 1 && sel[0].isDir) {
        std::wstring parent = PickFolder(hwnd_, L"Download folder into...");
        if (parent.empty()) return;
        std::wstring localDir = JoinPathW(parent, Utf8ToWide(sel[0].name));
        std::string remote = RemoteJoin(path_, sel[0].name);
        if (owner_ && owner_->onDownloadDir) owner_->onDownloadDir(remote, localDir);
        return;
    }
    std::wstring folder = PickFolder(hwnd_, L"Download selected items to folder");
    if (folder.empty()) return;
    for (auto& e : sel) {
        std::wstring local = JoinPathW(folder, Utf8ToWide(e.name));
        std::string remote = RemoteJoin(path_, e.name);
        if (e.isDir) {
            if (owner_ && owner_->onDownloadDir) owner_->onDownloadDir(remote, local);
        } else if (owner_ && owner_->onDownload) {
            owner_->onDownload(remote, local);
        }
    }
}

void SftpPanel::Impl::openSelected() {
    if (!list_) return;
    int idx = (int)SendMessageW(list_, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    if (idx >= 0) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = idx;
        if (SendMessageW(list_, LVM_GETITEMW, 0, (LPARAM)&item) && item.lParam == (LPARAM)-1) {
            if (!path_.empty()) navigate(RemoteDirName(path_));
            return;
        }
    }
    auto sel = selectedEntries();
    if (sel.empty()) return;
    if (sel[0].isDir) navigate(RemoteJoin(path_, sel[0].name));
    else downloadEntry(sel[0]);
}

void SftpPanel::Impl::doMkdir() {
    if (!connected_ || busy_) return;
    std::wstring name;
    if (!InputBox(hwnd_, L"New Folder", L"New folder name:", name)) return;
    name = TrimW(name);
    if (name.empty()) return;
    std::string remote = RemoteJoin(path_, WideToUtf8(name));
    if (owner_ && owner_->onMkdir) owner_->onMkdir(remote);
}

void SftpPanel::Impl::doDelete() {
    if (!connected_ || busy_) return;
    auto sel = selectedEntries();
    if (sel.empty()) return;
    std::wstring msg = sel.size() == 1
        ? L"Delete \"" + Utf8ToWide(sel[0].name) + L"\"?"
        : L"Delete " + std::to_wstring(sel.size()) + L" selected items?";
    if (MessageBoxW(hwnd_, msg.c_str(), L"KubaTerm SFTP", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    for (auto& e : sel) {
        std::string remote = RemoteJoin(path_, e.name);
        if (owner_ && owner_->onDelete) owner_->onDelete(remote, e.isDir);
    }
}

void SftpPanel::Impl::doRename() {
    if (!connected_ || busy_) return;
    auto sel = selectedEntries();
    if (sel.size() != 1) {
        if (statusLabel_) SetWindowTextW(statusLabel_, L"Select exactly one item to rename.");
        return;
    }
    std::wstring name = Utf8ToWide(sel[0].name);
    if (!InputBox(hwnd_, L"Rename", L"New name:", name)) return;
    name = TrimW(name);
    if (name.empty()) return;
    std::string oldPath = RemoteJoin(path_, sel[0].name);
    std::string newPath = RemoteJoin(RemoteDirName(oldPath), WideToUtf8(name));
    if (oldPath == newPath) return;
    if (owner_ && owner_->onRename) owner_->onRename(oldPath, newPath);
}

std::vector<SftpEntry> SftpPanel::Impl::selectedEntries() const {
    std::vector<SftpEntry> out;
    if (!list_) return out;
    int idx = -1;
    while ((idx = (int)SendMessageW(list_, LVM_GETNEXTITEM, (WPARAM)idx, LVNI_SELECTED)) != -1) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = idx;
        if (SendMessageW(list_, LVM_GETITEMW, 0, (LPARAM)&item)) {
            if (item.lParam == (LPARAM)-1) continue;
            size_t di = (size_t)item.lParam;
            if (di < entries_.size()) out.push_back(entries_[di]);
        }
    }
    return out;
}
