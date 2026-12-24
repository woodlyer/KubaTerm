#include "sftp_panel.h"
#include "resource.h"
#include "dialogs.h"
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <ole2.h>

static const wchar_t* kSftpPanelClass = L"KubaSftpPanel";

struct LocalFileEntry {
    std::wstring name;
    std::wstring fullPath;
    bool isDir = false;
    uint64_t size = 0;
    FILETIME mtime{};
    bool hasMtime = false;
};

class SftpEnumFormat : public IEnumFORMATETC {
    LONG ref_ = 1;
    UINT idx_ = 0;
public:
    SftpEnumFormat() = default;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumFORMATETC) { *ppv = static_cast<IEnumFORMATETC*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = InterlockedDecrement(&ref_); if (n == 0) delete this; return n; }
    HRESULT STDMETHODCALLTYPE Next(ULONG celt, FORMATETC* rgelt, ULONG* pceltFetched) override {
        if (!rgelt) return E_INVALIDARG;
        if (idx_ > 0 || celt == 0) { if (pceltFetched) *pceltFetched = 0; return S_FALSE; }
        rgelt[0].cfFormat = CF_HDROP;
        rgelt[0].ptd = nullptr;
        rgelt[0].dwAspect = DVASPECT_CONTENT;
        rgelt[0].lindex = -1;
        rgelt[0].tymed = TYMED_HGLOBAL;
        if (pceltFetched) *pceltFetched = 1;
        idx_ = 1;
        return celt == 1 ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG celt) override { idx_ += celt; return idx_ <= 1 ? S_OK : S_FALSE; }
    HRESULT STDMETHODCALLTYPE Reset() override { idx_ = 0; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(IEnumFORMATETC** ppenum) override {
        if (!ppenum) return E_POINTER;
        auto* e = new SftpEnumFormat(); e->idx_ = idx_; *ppenum = e; return S_OK;
    }
};

class SftpDropData : public IDataObject, public IDropSource {
    LONG ref_ = 1;
    std::vector<std::wstring> paths_;
public:
    explicit SftpDropData(const std::vector<std::wstring>& paths) : paths_(paths) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) { *ppv = static_cast<IDataObject*>(this); AddRef(); return S_OK; }
        if (riid == IID_IDropSource) { *ppv = static_cast<IDropSource*>(this); AddRef(); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = InterlockedDecrement(&ref_); if (n == 0) delete this; return n; }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* fmt, STGMEDIUM* med) override {
        if (!fmt || !med) return E_INVALIDARG;
        if (fmt->cfFormat != CF_HDROP || !(fmt->tymed & TYMED_HGLOBAL)) return DV_E_FORMATETC;
        size_t bytes = sizeof(DROPFILES) + sizeof(wchar_t);
        for (const auto& p : paths_) bytes += (p.size() + 1) * sizeof(wchar_t);
        HGLOBAL h = GlobalAlloc(GHND, bytes);
        if (!h) return E_OUTOFMEMORY;
        DROPFILES* df = (DROPFILES*)GlobalLock(h);
        if (!df) { GlobalFree(h); return E_OUTOFMEMORY; }
        df->pFiles = sizeof(DROPFILES);
        df->fWide = TRUE;
        wchar_t* dst = (wchar_t*)((BYTE*)df + sizeof(DROPFILES));
        for (const auto& p : paths_) {
            memcpy(dst, p.c_str(), (p.size() + 1) * sizeof(wchar_t));
            dst += p.size() + 1;
        }
        *dst = 0;
        GlobalUnlock(h);
        med->tymed = TYMED_HGLOBAL;
        med->hGlobal = h;
        med->pUnkForRelease = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* fmt) override {
        if (!fmt) return E_INVALIDARG;
        if (fmt->cfFormat == CF_HDROP && (fmt->tymed & TYMED_HGLOBAL) && fmt->dwAspect == DVASPECT_CONTENT) return S_OK;
        return DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dir, IEnumFORMATETC** ppenum) override {
        if (!ppenum) return E_POINTER;
        if (dir != DATADIR_GET) return E_NOTIMPL;
        *ppenum = new SftpEnumFormat();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escapePressed, DWORD keyState) override {
        if (escapePressed) return DRAGDROP_S_CANCEL;
        if (!(keyState & MK_LBUTTON)) return DRAGDROP_S_DROP;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

struct SftpPanel::Impl {
    HWND hwnd_ = nullptr;
    HWND notify_ = nullptr;
    HWND title_ = nullptr;
    HWND pathCombo_ = nullptr;
    HWND btnUp_ = nullptr;
    HWND btnRefresh_ = nullptr;
    HWND btnUpload_ = nullptr;
    HWND btnDownload_ = nullptr;
    HWND btnMkdir_ = nullptr;
    HWND btnDelete_ = nullptr;
    HWND btnCancel_ = nullptr;
    HWND list_ = nullptr;
    HWND localPathEdit_ = nullptr;
    HWND btnLocalUp_ = nullptr;
    HWND localList_ = nullptr;
    HWND queueHeader_ = nullptr;
    HWND queueList_ = nullptr;
    HWND btnRetry_ = nullptr;
    HWND btnClearDone_ = nullptr;
    HWND btnPause_ = nullptr;
    HWND btnQueueToggle_ = nullptr;
    HWND filterEdit_ = nullptr; // top status banner (click to reconnect)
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
    bool showLocal_ = false;
    std::wstring localPath_;
    std::vector<LocalFileEntry> localEntries_;
    std::vector<SftpTransferView> transfers_;
    int sortCol_ = 0;
    bool sortAsc_ = true;
    bool showHidden_ = false;
    bool pausedUi_ = false;
    COLORREF bannerColor_ = RGB(40, 48, 60);
    int dragStartX_ = -1;
    int dragStartY_ = -1;
    bool dragActive_ = false;
    bool queueVisible_ = true;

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
    void loadLocalDir(const std::wstring& path);
    void refreshLocalList();
    void navigateLocal(const std::wstring& path);
    void localUp();
    void openLocalSelected();
    void showRemoteContextMenu(int screenX, int screenY);
    void showLocalContextMenu(int screenX, int screenY);
    void showQueueContextMenu(int screenX, int screenY);
    void doProperties();
    void doCopyFilesToClipboard();
    void refreshQueueList();
    void updateVisibility();
    std::vector<SftpEntry> selectedEntries() const;
    int selectedQueueJobId() const;
    const wchar_t* selected_entries_open_text() const;
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK PathEditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK ListViewSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK LocalEditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK LocalListSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK QueueListSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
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
    if (impl_->pathCombo_ && (pathChanged || connected)) {
        if (connected && !path.empty()) {
            std::wstring wp = Utf8ToWide(path);
            HWND cb = impl_->pathCombo_;
            int found = (int)SendMessageW(cb, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)wp.c_str());
            if (found == CB_ERR) {
                int count = (int)SendMessageW(cb, CB_GETCOUNT, 0, 0);
                SendMessageW(cb, CB_INSERTSTRING, 0, (LPARAM)wp.c_str());
                while ((int)SendMessageW(cb, CB_GETCOUNT, 0, 0) > 16) {
                    SendMessageW(cb, CB_DELETESTRING, (WPARAM)15, 0);
                }
                (void)count;
            }
        }
        if (pathChanged) SetWindowTextW(impl_->pathCombo_, Utf8ToWide(path).c_str());
    }
    if (entriesChanged || pathChanged) impl_->refreshList();
    impl_->updateControls();
    impl_->updateStatus();
}
void SftpPanel::setStatus(const std::wstring& status) {
    impl_->status_ = status;
    impl_->updateStatus();
}
void SftpPanel::setTransfers(const std::vector<SftpTransferView>& items) {
    impl_->transfers_ = items;
    impl_->refreshQueueList();
}
void SftpPanel::setPaused(bool paused) {
    impl_->pausedUi_ = paused;
    if (impl_->btnPause_) SetWindowTextW(impl_->btnPause_, paused ? Tr(L"继续", L"Resume") : Tr(L"暂停", L"Pause"));
}
void SftpPanel::setQueueVisible(bool visible) {
    impl_->queueVisible_ = visible;
    impl_->updateVisibility();
    impl_->layout();
}
bool SftpPanel::isQueueVisible() const { return impl_->queueVisible_; }
void SftpPanel::setLocalPaneVisible(bool) {
    impl_->showLocal_ = false;
    impl_->updateVisibility();
    impl_->layout();
}
void SftpPanel::refreshLocalization() {
    if (!impl_->hwnd_) return;
    SetWindowTextW(impl_->title_, Tr(L"SFTP", L"SFTP"));
    SetWindowTextW(impl_->queueHeader_, Tr(L"传输队列", L"Transfers"));
    SetWindowTextW(impl_->btnRetry_, Tr(L"重试", L"Retry"));
    SetWindowTextW(impl_->btnClearDone_, Tr(L"清除", L"Clear"));
    SetWindowTextW(impl_->btnPause_, impl_->pausedUi_ ? Tr(L"继续", L"Resume") : Tr(L"暂停", L"Pause"));
    if (impl_->filterEdit_) SetWindowTextW(impl_->filterEdit_, Tr(L"SFTP 状态", L"SFTP status"));
    auto setCol = [&](HWND lv, int i, const wchar_t* text) {
        if (!lv) return;
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_SUBITEM;
        col.iSubItem = i;
        col.pszText = (LPWSTR)text;
        SendMessageW(lv, LVM_SETCOLUMNW, (WPARAM)i, (LPARAM)&col);
    };
    const wchar_t* rcNames[6] = {Tr(L"名称", L"Name"), Tr(L"大小", L"Size"), Tr(L"修改时间", L"Last modified"),
                                 Tr(L"所有者", L"Owner"), Tr(L"所属组", L"Group"), Tr(L"权限", L"Access")};
    for (int i = 0; i < 6; ++i) setCol(impl_->list_, i, rcNames[i]);
    const wchar_t* lcNames[3] = {Tr(L"名称", L"Name"), Tr(L"大小", L"Size"), Tr(L"修改时间", L"Last modified")};
    for (int i = 0; i < 3; ++i) setCol(impl_->localList_, i, lcNames[i]);
    setCol(impl_->queueList_, 0, Tr(L"任务", L"Item"));
    setCol(impl_->queueList_, 1, Tr(L"状态", L"Status"));
    auto tip = [&](HWND ctrl, const wchar_t* zh, const wchar_t* en) {
        if (!impl_->tooltip_ || !ctrl) return;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_IDISHWND;
        ti.hwnd = impl_->hwnd_;
        ti.uId = (UINT_PTR)ctrl;
        ti.lpszText = (LPWSTR)Tr(zh, en);
        SendMessageW(impl_->tooltip_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
    };
    tip(impl_->btnUp_, L"返回上级目录", L"Up to parent folder");
    tip(impl_->btnDownload_, L"下载选中项", L"Download selected");
    tip(impl_->btnUpload_, L"上传文件", L"Upload files");
    tip(impl_->btnRefresh_, L"刷新 / 重新连接", L"Refresh / Reconnect");
    tip(impl_->btnMkdir_, L"新建文件夹", L"New folder");
    tip(impl_->btnDelete_, L"删除选中项", L"Delete selected");
    tip(impl_->btnCancel_, L"取消传输", L"Cancel transfer");
    tip(impl_->btnQueueToggle_, L"显示/隐藏传输队列", L"Show/hide transfer queue");
    impl_->updateStatus();
    impl_->updateControls();
}


// ===========================================================================
// Impl
// ===========================================================================

static COLORREF BlendColor(COLORREF a, COLORREF b, int t) {
    int ra = GetRValue(a), ga = GetGValue(a), ba = GetBValue(a);
    int rb = GetRValue(b), gb = GetGValue(b), bb = GetBValue(b);
    int r = (ra * (100 - t) + rb * t) / 100;
    int g = (ga * (100 - t) + gb * t) / 100;
    int bl = (ba * (100 - t) + bb * t) / 100;
    return RGB(r, g, bl);
}

static void DrawSftpIcon(HDC dc, int id, int cx, int cy, bool disabled) {
    int alpha = disabled ? 55 : 0;
    auto col = [&](int r, int g, int b) -> COLORREF {
        COLORREF c = RGB(r, g, b);
        if (alpha) return BlendColor(c, RGB(240, 240, 240), alpha);
        return c;
    };
    HPEN bluePen = CreatePen(PS_SOLID, 2, col(20, 110, 220));
    HPEN greenPen = CreatePen(PS_SOLID, 2, col(20, 150, 80));
    HPEN redPen = CreatePen(PS_SOLID, 2, col(215, 45, 45));
    HPEN orangePen = CreatePen(PS_SOLID, 2, col(220, 130, 20));
    HPEN grayPen = CreatePen(PS_SOLID, 2, col(95, 105, 120));
    HPEN darkPen = CreatePen(PS_SOLID, 2, col(45, 55, 70));
    HBRUSH folderBrush = CreateSolidBrush(col(255, 190, 45));
    HBRUSH folderLight = CreateSolidBrush(col(255, 216, 102));
    HBRUSH blueBrush = CreateSolidBrush(col(45, 135, 235));
    HBRUSH greenBrush = CreateSolidBrush(col(45, 175, 95));
    HBRUSH redBrush = CreateSolidBrush(col(225, 65, 65));
    HBRUSH whiteBrush = CreateSolidBrush(col(250, 250, 250));
    auto arrowDown = [&](HPEN pen, int x, int y, int len) {
        HGDIOBJ op = SelectObject(dc, pen);
        MoveToEx(dc, x, y - len, nullptr); LineTo(dc, x, y);
        MoveToEx(dc, x - 5, y - 5, nullptr); LineTo(dc, x, y);
        LineTo(dc, x + 5, y - 5);
        SelectObject(dc, op);
    };
    auto arrowUp = [&](HPEN pen, int x, int y, int len) {
        HGDIOBJ op = SelectObject(dc, pen);
        MoveToEx(dc, x, y + len, nullptr); LineTo(dc, x, y);
        MoveToEx(dc, x - 5, y + 5, nullptr); LineTo(dc, x, y);
        LineTo(dc, x + 5, y + 5);
        SelectObject(dc, op);
    };
    auto drawFolder = [&](int x, int y, int w, int h, bool light) {
        HGDIOBJ ob = SelectObject(dc, light ? folderLight : folderBrush);
        HGDIOBJ op = SelectObject(dc, darkPen);
        Rectangle(dc, x, y + 4, x + w, y + h);
        Rectangle(dc, x, y, x + w / 2, y + 5);
        SelectObject(dc, op); SelectObject(dc, ob);
    };
    auto drawTray = [&](HPEN pen) {
        HGDIOBJ op = SelectObject(dc, pen);
        MoveToEx(dc, cx - 8, cy + 4, nullptr);
        LineTo(dc, cx - 8, cy + 8);
        LineTo(dc, cx + 8, cy + 8);
        LineTo(dc, cx + 8, cy + 4);
        SelectObject(dc, op);
    };
    if (id == IDC_SFTP_UP) {
        drawFolder(cx - 9, cy - 8, 18, 15, false);
        arrowUp(bluePen, cx, cy - 2, 5);
    } else if (id == IDC_SFTP_DOWNLOAD) {
        drawTray(grayPen);
        arrowDown(bluePen, cx, cy + 5, 11);
    } else if (id == IDC_SFTP_UPLOAD) {
        drawTray(grayPen);
        arrowUp(greenPen, cx, cy - 7, 13);
    } else if (id == IDC_SFTP_REFRESH) {
        HGDIOBJ op = SelectObject(dc, bluePen);
        Arc(dc, cx - 8, cy - 8, cx + 8, cy + 8, cx + 6, cy - 5, cx - 7, cy + 2);
        Arc(dc, cx - 8, cy - 8, cx + 8, cy + 8, cx - 6, cy + 5, cx + 7, cy - 2);
        SelectObject(dc, op);
    } else if (id == IDC_SFTP_MKDIR) {
        drawFolder(cx - 9, cy - 8, 18, 15, true);
        HGDIOBJ op = SelectObject(dc, greenPen);
        MoveToEx(dc, cx + 3, cy + 1, nullptr); LineTo(dc, cx + 3, cy + 8);
        MoveToEx(dc, cx - 1, cy + 4, nullptr); LineTo(dc, cx + 7, cy + 4);
        SelectObject(dc, op);
    } else if (id == IDC_SFTP_UPLOAD_DIR) {
        drawFolder(cx - 9, cy - 6, 18, 14, true);
        arrowUp(greenPen, cx, cy - 2, 4);
    } else if (id == IDC_SFTP_RENAME) {
        HGDIOBJ op = SelectObject(dc, orangePen);
        MoveToEx(dc, cx - 7, cy + 7, nullptr); LineTo(dc, cx + 6, cy - 6);
        MoveToEx(dc, cx - 9, cy + 9, nullptr); LineTo(dc, cx - 5, cy + 8);
        SelectObject(dc, op);
    } else if (id == IDC_SFTP_DELETE) {
        HGDIOBJ op = SelectObject(dc, redPen);
        MoveToEx(dc, cx - 7, cy - 7, nullptr); LineTo(dc, cx + 7, cy + 7);
        MoveToEx(dc, cx + 7, cy - 7, nullptr); LineTo(dc, cx - 7, cy + 7);
        SelectObject(dc, op);
    } else if (id == IDC_SFTP_CANCEL) {
        HGDIOBJ ob = SelectObject(dc, redBrush);
        HGDIOBJ op = SelectObject(dc, redPen);
        Rectangle(dc, cx - 6, cy - 6, cx + 6, cy + 6);
        SelectObject(dc, op); SelectObject(dc, ob);
    } else if (id == IDC_SFTP_QUEUE_TOGGLE) {
        HGDIOBJ op = SelectObject(dc, grayPen);
        for (int i = 0; i < 3; ++i) {
            int y = cy - 6 + i * 6;
            MoveToEx(dc, cx - 8, y, nullptr); LineTo(dc, cx + 8, y);
        }
        SelectObject(dc, op);
        HGDIOBJ ob = SelectObject(dc, blueBrush);
        Ellipse(dc, cx - 7, cy - 8, cx - 3, cy - 4);
        SelectObject(dc, ob);
    }
    DeleteObject(bluePen); DeleteObject(greenPen); DeleteObject(redPen);
    DeleteObject(orangePen); DeleteObject(grayPen); DeleteObject(darkPen);
    DeleteObject(folderBrush); DeleteObject(folderLight); DeleteObject(blueBrush);
    DeleteObject(greenBrush); DeleteObject(redBrush); DeleteObject(whiteBrush);
}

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

static void RemoveLocalDragPath(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return;
    if (attr & FILE_ATTRIBUTE_DIRECTORY) {
        std::wstring from = path;
        from.push_back(L'\0');
        from.push_back(L'\0');
        SHFILEOPSTRUCTW op{};
        op.wFunc = FO_DELETE;
        op.pFrom = from.c_str();
        op.fFlags = FOF_NO_UI | FOF_NOCONFIRMATION | FOF_SILENT;
        SHFileOperationW(&op);
    } else {
        DeleteFileW(path.c_str());
    }
}

LRESULT CALLBACK SftpPanel::Impl::ListViewSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = (Impl*)ref;
    if (self) {
        if (msg == WM_LBUTTONDOWN) {
            LRESULT r = DefSubclassProc(hwnd, msg, wParam, lParam);
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            LVHITTESTINFO ht{};
            ht.pt = pt;
            int idx = ListView_HitTest(hwnd, &ht);
            self->dragStartX_ = -1;
            self->dragStartY_ = -1;
            if (idx >= 0) {
                LVITEMW it{};
                it.mask = LVIF_PARAM;
                it.iItem = idx;
                if (SendMessageW(hwnd, LVM_GETITEMW, 0, (LPARAM)&it) && it.lParam != (LPARAM)-1) {
                    self->dragStartX_ = pt.x;
                    self->dragStartY_ = pt.y;
                }
            }
            return r;
        }
        if (msg == WM_MOUSEMOVE) {
            if (self->dragStartX_ >= 0 && !self->dragActive_ && (wParam & MK_LBUTTON)) {
                int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
                int dx = abs(x - self->dragStartX_), dy = abs(y - self->dragStartY_);
                if (dx >= GetSystemMetrics(SM_CXDRAG) || dy >= GetSystemMetrics(SM_CYDRAG)) {
                    self->dragStartX_ = -1;
                    self->dragActive_ = true;
                    auto sel = self->selectedEntries();
                    std::vector<std::pair<std::string, bool>> items;
                    for (auto& e : sel) items.push_back({RemoteJoin(self->path_, e.name), e.isDir});
                    std::vector<std::wstring> locals;
                    if (!items.empty() && self->owner_ && self->owner_->onPrepareDragFiles) {
                        if (GetCapture() == hwnd) ReleaseCapture();
                        if (self->owner_->onPrepareDragFiles(items, locals) && !locals.empty()) {
                            SftpDropData* data = new SftpDropData(locals);
                            DWORD effect = DROPEFFECT_NONE;
                            DoDragDrop(static_cast<IDataObject*>(data), static_cast<IDropSource*>(data),
                                       DROPEFFECT_MOVE | DROPEFFECT_COPY, &effect);
                            data->Release();
                            // Temporary downloads exist only for the drag; after the drop
                            // (move to desktop/Explorer or copy) clean them up.
                            for (const auto& p : locals) RemoveLocalDragPath(p);
                        }
                    }
                    self->dragActive_ = false;
                    return 0;
                }
            } else if (!(wParam & MK_LBUTTON)) {
                self->dragStartX_ = -1;
                self->dragStartY_ = -1;
            }
        }
        if (msg == WM_LBUTTONUP) {
            self->dragStartX_ = -1;
            self->dragStartY_ = -1;
        }
        if ((msg == WM_SYSKEYDOWN || msg == WM_KEYDOWN) && self->handleNavKey(msg, wParam)) {
            return 0;
        }
        if (msg == WM_XBUTTONDOWN) {
            WORD btn = GET_XBUTTON_WPARAM(wParam);
            if (btn == XBUTTON1) { self->goBack(); return TRUE; }
            if (btn == XBUTTON2) { self->goForward(); return TRUE; }
        }
        if (msg == WM_CONTEXTMENU) {
            int sx = GET_X_LPARAM(lParam), sy = GET_Y_LPARAM(lParam);
            if (sx == -1 && sy == -1) { POINT pt; GetCursorPos(&pt); sx = pt.x; sy = pt.y; }
            self->showRemoteContextMenu(sx, sy);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, ListViewSubclass, 2);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SftpPanel::Impl::LocalEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = (Impl*)ref;
    if (self && msg == WM_KEYDOWN && wParam == VK_RETURN) {
        wchar_t buf[2048];
        buf[0] = 0;
        GetWindowTextW(hwnd, buf, 2048);
        std::wstring p = TrimW(buf);
        if (!p.empty()) self->navigateLocal(p);
        return 0;
    }
    if (msg == WM_CHAR && (wParam == 0x0D || wParam == 0x0A)) return 0;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, LocalEditSubclass, 11);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SftpPanel::Impl::LocalListSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = (Impl*)ref;
    if (self) {
        if (msg == WM_KEYDOWN && wParam == VK_RETURN) { self->openLocalSelected(); return 0; }
        if (msg == WM_KEYDOWN && wParam == VK_BACK) { self->localUp(); return 0; }
        if (msg == WM_CONTEXTMENU) {
            int sx = GET_X_LPARAM(lParam), sy = GET_Y_LPARAM(lParam);
            if (sx == -1 && sy == -1) { POINT pt; GetCursorPos(&pt); sx = pt.x; sy = pt.y; }
            self->showLocalContextMenu(sx, sy);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, LocalListSubclass, 12);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SftpPanel::Impl::QueueListSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR ref) {
    auto* self = (Impl*)ref;
    if (self) {
        if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
            int jid = self->selectedQueueJobId();
            if (jid > 0 && self->owner_ && self->owner_->onRetryTransfer) self->owner_->onRetryTransfer(jid);
            return 0;
        }
        if (msg == WM_CONTEXTMENU) {
            int sx = GET_X_LPARAM(lParam), sy = GET_Y_LPARAM(lParam);
            if (sx == -1 && sy == -1) { POINT pt; GetCursorPos(&pt); sx = pt.x; sy = pt.y; }
            self->showQueueContextMenu(sx, sy);
            return 0;
        }
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, QueueListSubclass, 13);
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
            iconFont_ = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_SWISS, L"Segoe UI Symbol");
            if (!iconFont_) iconFont_ = font_;
            title_ = MakeControl(L"STATIC", L"SFTP", SS_LEFT | SS_CENTERIMAGE, 0, hwnd, IDC_SFTP_TITLE, font_);
            filterEdit_ = MakeControl(L"STATIC", L"", SS_NOTIFY | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, 0, hwnd, IDC_SFTP_FILTER, font_);
            pathCombo_ = MakeControl(L"COMBOBOX", L"", CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP, 0, hwnd, IDC_SFTP_PATH, font_);
            SendMessageW(pathCombo_, CB_ADDSTRING, 0, (LPARAM)L"/");
            SendMessageW(pathCombo_, CB_ADDSTRING, 0, (LPARAM)L"/tmp");
            SendMessageW(pathCombo_, CB_ADDSTRING, 0, (LPARAM)L"/var/log");
            SendMessageW(pathCombo_, CB_ADDSTRING, 0, (LPARAM)L"/etc");
            HWND comboEdit = GetWindow(pathCombo_, GW_CHILD);
            if (comboEdit) SetWindowSubclass(comboEdit, PathEditSubclass, 1, (DWORD_PTR)this);

            btnUp_ = MakeControl(L"BUTTON", L"\u2191", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_UP, iconFont_);
            btnDownload_ = MakeControl(L"BUTTON", L"\u2193", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_DOWNLOAD, iconFont_);
            btnUpload_ = MakeControl(L"BUTTON", L"\u21A5", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_UPLOAD, iconFont_);
            btnRefresh_ = MakeControl(L"BUTTON", L"\u21BB", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_REFRESH, iconFont_);
            btnMkdir_ = MakeControl(L"BUTTON", L"+", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_MKDIR, iconFont_);
            btnDelete_ = MakeControl(L"BUTTON", L"\u2715", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_DELETE, iconFont_);
            btnCancel_ = MakeControl(L"BUTTON", L"\u25A0", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_CANCEL, iconFont_);
            btnQueueToggle_ = MakeControl(L"BUTTON", L"\u2630", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_QUEUE_TOGGLE, iconFont_);
            for (HWND b : {btnUp_, btnDownload_, btnUpload_, btnRefresh_, btnMkdir_, btnDelete_, btnCancel_, btnQueueToggle_}) {
                LONG_PTR st = GetWindowLongPtrW(b, GWL_STYLE);
                st = (st & ~BS_TYPEMASK) | BS_OWNERDRAW;
                SetWindowLongPtrW(b, GWL_STYLE, st);
            }
            statusLabel_ = MakeControl(L"STATIC", Tr(L"未连接", L"Not connected"), SS_LEFT | SS_CENTERIMAGE | SS_PATHELLIPSIS, 0, hwnd, IDC_SFTP_STATUS, font_);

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
                addTip(btnDelete_, L"Delete selected");
                addTip(btnCancel_, L"Cancel transfer");
                addTip(btnQueueToggle_, L"Show/hide transfer queue");
            }

            list_ = MakeControl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | WS_TABSTOP,
                                WS_EX_CLIENTEDGE, hwnd, IDC_SFTP_LIST, font_);
            SetWindowSubclass(list_, ListViewSubclass, 2, (DWORD_PTR)this);
            SendMessageW(list_, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
            auto addColTo = [&](HWND lv, int idx, const wchar_t* name, int width, int fmt) {
                col.fmt = fmt;
                col.cx = width;
                col.pszText = (LPWSTR)name;
                ListView_InsertColumn(lv, idx, &col);
            };
            addColTo(list_, 0, Tr(L"名称", L"Name"), 136, LVCFMT_LEFT);
            addColTo(list_, 1, Tr(L"大小", L"Size"), 64, LVCFMT_RIGHT);
            addColTo(list_, 2, Tr(L"修改时间", L"Last modified"), 112, LVCFMT_LEFT);
            addColTo(list_, 3, Tr(L"所有者", L"Owner"), 60, LVCFMT_LEFT);
            addColTo(list_, 4, Tr(L"所属组", L"Group"), 60, LVCFMT_LEFT);
            addColTo(list_, 5, Tr(L"权限", L"Access"), 84, LVCFMT_LEFT);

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
            localPathEdit_ = MakeControl(L"EDIT", L"", ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, hwnd, IDC_SFTP_LOCAL_PATH, font_);
            SetWindowSubclass(localPathEdit_, LocalEditSubclass, 11, (DWORD_PTR)this);
            btnLocalUp_ = MakeControl(L"BUTTON", L"\u2191", BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_LOCAL_UP, iconFont_);

            localList_ = MakeControl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS | WS_TABSTOP,
                                     WS_EX_CLIENTEDGE, hwnd, IDC_SFTP_LOCAL_LIST, font_);
            SetWindowSubclass(localList_, LocalListSubclass, 12, (DWORD_PTR)this);
            SendMessageW(localList_, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            if (sysImages_) ListView_SetImageList(localList_, sysImages_, LVSIL_SMALL);
            addColTo(localList_, 0, Tr(L"名称", L"Name"), 136, LVCFMT_LEFT);
            addColTo(localList_, 1, Tr(L"大小", L"Size"), 64, LVCFMT_RIGHT);
            addColTo(localList_, 2, Tr(L"修改时间", L"Last modified"), 112, LVCFMT_LEFT);

            queueHeader_ = MakeControl(L"STATIC", Tr(L"传输队列", L"Transfers"), SS_LEFT | SS_CENTERIMAGE, 0, hwnd, IDC_SFTP_QUEUE_TITLE, font_);
            btnRetry_ = MakeControl(L"BUTTON", Tr(L"重试", L"Retry"), BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_RETRY, font_);
            btnClearDone_ = MakeControl(L"BUTTON", Tr(L"清除", L"Clear"), BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_CLEAR_DONE, font_);
            btnPause_ = MakeControl(L"BUTTON", Tr(L"暂停", L"Pause"), BS_PUSHBUTTON | WS_TABSTOP, 0, hwnd, IDC_SFTP_PAUSE, font_);
            queueList_ = MakeControl(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_TABSTOP,
                                     WS_EX_CLIENTEDGE, hwnd, IDC_SFTP_QUEUE_LIST, font_);
            SetWindowSubclass(queueList_, QueueListSubclass, 13, (DWORD_PTR)this);
            SendMessageW(queueList_, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            addColTo(queueList_, 0, Tr(L"任务", L"Item"), 160, LVCFMT_LEFT);
            addColTo(queueList_, 1, Tr(L"状态", L"Status"), 130, LVCFMT_LEFT);

            updateControls();
            layout();
            updateVisibility();
            return 0;
        }
        case WM_SIZE:
            layout();
            return 0;
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wParam;
            SetBkMode(dc, TRANSPARENT);
            if ((HWND)lParam == filterEdit_) SetTextColor(dc, bannerColor_);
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
            if (id == IDC_SFTP_PATH && code == CBN_SELCHANGE) {
                int sel = (int)SendMessageW(pathCombo_, CB_GETCURSEL, 0, 0);
                if (sel >= 0) {
                    wchar_t buf[2048] = {0};
                    SendMessageW(pathCombo_, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)buf);
                    navigate(WideToUtf8(TrimW(buf)));
                    SetFocus(list_);
                }
                return 0;
            }
            if (id == IDC_SFTP_PATH && code == CBN_EDITCHANGE) return 0;
            if (id == IDC_SFTP_FILTER && code == STN_CLICKED) {
                if (owner_ && owner_->onRefreshOrReconnect) owner_->onRefreshOrReconnect();
                return 0;
            }
            if (id == IDC_SFTP_PAUSE) {
                if (owner_ && owner_->onPauseToggle) owner_->onPauseToggle();
                return 0;
            }
            if (id == IDC_SFTP_QUEUE_TOGGLE) {
                queueVisible_ = !queueVisible_;
                updateVisibility();
                layout();
                if (owner_ && owner_->onQueueVisibilityChanged) owner_->onQueueVisibilityChanged(queueVisible_);
                return 0;
            }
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
            if (id == IDC_SFTP_LOCAL_UP) { localUp(); return 0; }
            if (id == IDC_SFTP_RETRY) {
                int jid = selectedQueueJobId();
                if (jid > 0 && owner_ && owner_->onRetryTransfer) owner_->onRetryTransfer(jid);
                return 0;
            }
            if (id == IDC_SFTP_CLEAR_DONE) {
                if (owner_ && owner_->onClearDoneTransfers) owner_->onClearDoneTransfers();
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
            if (nm && nm->hwndFrom == localList_) {
                if (nm->code == NM_DBLCLK) { openLocalSelected(); return 0; }
            }
            if (nm && nm->hwndFrom == queueList_) {
                if (nm->code == NM_DBLCLK) {
                    int jid = selectedQueueJobId();
                    if (jid > 0 && owner_ && owner_->onRetryTransfer) owner_->onRetryTransfer(jid);
                    return 0;
                }
            }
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
                if (nm->code == LVN_COLUMNCLICK) {
                    auto* cc = (NMLISTVIEW*)lParam;
                    if (cc->iSubItem >= 0 && cc->iSubItem < 6) {
                        if (sortCol_ == cc->iSubItem) sortAsc_ = !sortAsc_;
                        else { sortCol_ = cc->iSubItem; sortAsc_ = true; }
                        refreshList();
                    }
                    return 0;
                }
            }
            break;
        }
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN: {
            if (handleNavKey(msg, wParam)) return 0;
            break;
        }
        case WM_DRAWITEM: {
            auto* di = (DRAWITEMSTRUCT*)lParam;
            if (!di) break;
            HDC dc = di->hDC;
            RECT r = di->rcItem;
            bool pressed = (di->itemState & ODS_SELECTED) != 0;
            bool disabled = (di->itemState & ODS_DISABLED) != 0;
            bool focused = (di->itemState & ODS_FOCUS) != 0;
            COLORREF bg = pressed ? RGB(214, 224, 238) : RGB(242, 244, 247);
            HBRUSH b = CreateSolidBrush(bg);
            FillRect(dc, &r, b);
            DeleteObject(b);
            HPEN border = CreatePen(PS_SOLID, 1, focused ? RGB(70, 130, 200) : RGB(205, 211, 220));
            HGDIOBJ op = SelectObject(dc, border);
            HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, r.left, r.top, r.right, r.bottom, 5, 5);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(border);
            int id = (int)di->CtlID;
            DrawSftpIcon(dc, id, (r.left + r.right) / 2, (r.top + r.bottom) / 2, disabled);
            return TRUE;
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
    MoveWindow(title_, m + 2, y, 38, 18, TRUE);
    MoveWindow(filterEdit_, m + 42, y - 2, std::max(40, W - 2 * m - 42), 22, TRUE);
    y += 22;
    const int bw = 24;
    const int bh = 24;
    const int bgap = 2;
    int perRow = std::max(1, (W - 2 * m + bgap) / (bw + bgap));
    int bx = m, by = y, placed = 0;
    auto placeBtn = [&](HWND b) {
        if (!b) return;
        if (placed > 0 && (placed % perRow) == 0) { bx = m; by += bh + bgap; }
        MoveWindow(b, bx, by, bw, bh, TRUE);
        bx += bw + bgap;
        ++placed;
    };
    placeBtn(btnUp_);
    placeBtn(btnDownload_);
    placeBtn(btnUpload_);
    placeBtn(btnRefresh_);
    placeBtn(btnMkdir_);
    placeBtn(btnDelete_);
    placeBtn(btnCancel_);
    placeBtn(btnQueueToggle_);
    y = by + bh + 5;
    MoveWindow(pathCombo_, m, y, std::max(60, W - 2 * m), 200, TRUE);
    y += 26;

    int statusH = 18;
    int avail = std::max(60, H - y - statusH - 6);
    int queueH = std::min(92, std::max(52, avail / 4));
    int localH = showLocal_ ? std::min(140, std::max(64, avail / 3)) : 0;
    int localBlock = showLocal_ ? (24 + localH + 2) : 0;
    int queueBlock = queueVisible_ ? (20 + queueH + 2) : 0;
    int remoteH = std::max(40, avail - localBlock - queueBlock);
    MoveWindow(list_, m, y, std::max(50, W - 2 * m), remoteH, TRUE);
    y += remoteH + 2;

    if (showLocal_) {
        MoveWindow(btnLocalUp_, m, y, 24, 22, TRUE);
        MoveWindow(localPathEdit_, m + 26, y, std::max(50, W - 2 * m - 26), 22, TRUE);
        y += 24;
        MoveWindow(localList_, m, y, std::max(50, W - 2 * m), localH, TRUE);
        y += localH + 2;
    }
    if (queueVisible_) {
        MoveWindow(queueHeader_, m, y, std::max(30, W - 2 * m - 140), 18, TRUE);
        int right = W - m;
        MoveWindow(btnClearDone_, right - 42, y, 42, 18, TRUE);
        right -= 44;
        MoveWindow(btnRetry_, right - 42, y, 42, 18, TRUE);
        right -= 44;
        MoveWindow(btnPause_, right - 42, y, 42, 18, TRUE);
        y += 20;
        int qListH = std::max(32, H - y - statusH - 4);
        MoveWindow(queueList_, m, y, std::max(50, W - 2 * m), qListH, TRUE);
    }
    MoveWindow(statusLabel_, m, H - statusH - 2, std::max(50, W - 2 * m), statusH, TRUE);
}

void SftpPanel::Impl::updateControls() {
    bool canOps = connected_ && !busy_;
    EnableWindow(btnUp_, connected_ && path_ != "/");
    EnableWindow(btnRefresh_, TRUE);
    EnableWindow(btnUpload_, canOps);
    EnableWindow(btnDownload_, canOps);
    EnableWindow(btnMkdir_, canOps);
    EnableWindow(btnDelete_, canOps);
    EnableWindow(btnCancel_, connected_ && busy_);
    EnableWindow(pathCombo_, TRUE);
    EnableWindow(list_, TRUE);
    if (localPathEdit_) EnableWindow(localPathEdit_, TRUE);
    if (btnLocalUp_) EnableWindow(btnLocalUp_, TRUE);
    if (localList_) EnableWindow(localList_, TRUE);
    bool hasQueue = !transfers_.empty();
    if (btnRetry_) EnableWindow(btnRetry_, hasQueue);
    if (btnClearDone_) EnableWindow(btnClearDone_, hasQueue);
    if (btnPause_) EnableWindow(btnPause_, connected_ && busy_);
    if (filterEdit_) EnableWindow(filterEdit_, TRUE);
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
    bool showHidden = showHidden_;
    std::vector<size_t> idxs;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (!showHidden && !e.name.empty() && e.name[0] == '.') continue;
        idxs.push_back(i);
    }
    auto strFor = [&](const SftpEntry& e) -> std::string {
        switch (sortCol_) {
            case 3: return ToLowerA(e.owner);
            case 4: return ToLowerA(e.group);
            case 5: return ToLowerA(e.access);
            default: return ToLowerA(e.name);
        }
    };
    std::sort(idxs.begin(), idxs.end(), [&](size_t ia, size_t ib) {
        const auto& a = entries_[ia];
        const auto& b = entries_[ib];
        if (a.isDir != b.isDir) return a.isDir > b.isDir;
        int cmp = 0;
        if (sortCol_ == 1) cmp = (a.size < b.size) ? -1 : (a.size > b.size ? 1 : 0);
        else if (sortCol_ == 2) cmp = (a.mtime < b.mtime) ? -1 : (a.mtime > b.mtime ? 1 : 0);
        else cmp = strFor(a).compare(strFor(b));
        if (cmp == 0) cmp = ToLowerA(a.name).compare(ToLowerA(b.name));
        return sortAsc_ ? cmp < 0 : cmp > 0;
    });
    for (size_t di : idxs) {
        const SftpEntry& e = entries_[di];
        std::wstring name = Utf8ToWide(e.name);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        item.iItem = itemIdx++;
        item.pszText = name.data();
        item.iImage = e.isDir ? folderIcon_ : fileIcon_;
        item.lParam = (LPARAM)di;
        int row = (int)SendMessageW(list_, LVM_INSERTITEMW, 0, (LPARAM)&item);
        if (row >= 0) {
            if (!e.isDir) {
                std::wstring sz = FormatSize(e.size);
                ListView_SetItemText(list_, row, 1, sz.data());
            }
            std::wstring tm = FormatTime(e.mtime);
            ListView_SetItemText(list_, row, 2, tm.data());
            if (!e.owner.empty()) { std::wstring ow = Utf8ToWide(e.owner); ListView_SetItemText(list_, row, 3, ow.data()); }
            if (!e.group.empty()) { std::wstring gr = Utf8ToWide(e.group); ListView_SetItemText(list_, row, 4, gr.data()); }
            if (!e.access.empty()) { std::wstring ac = Utf8ToWide(e.access); ListView_SetItemText(list_, row, 5, ac.data()); }
        }
    }
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list_, nullptr, TRUE);
}

void SftpPanel::Impl::updateStatus() {
    if (!statusLabel_) return;
    std::wstring text = status_;
    if (text.empty()) {
        if (connecting_) text = Tr(L"正在连接 SFTP...", L"Connecting SFTP...");
        else if (connected_) text = std::wstring(Tr(L"已连接 - ", L"Connected - ")) + Utf8ToWide(path_);
        else if (!error_.empty()) text = std::wstring(Tr(L"SFTP 错误：", L"SFTP error: ")) + Utf8ToWide(error_);
        else text = Tr(L"未连接", L"Not connected");
    }
    SetWindowTextW(statusLabel_, text.c_str());
    if (filterEdit_) {
        std::wstring banner;
        COLORREF color = RGB(40, 48, 60);
        if (connecting_) {
            banner = Tr(L"正在连接 SFTP...", L"Connecting SFTP...");
            color = RGB(186, 112, 20);
        } else if (!connected_) {
            if (!error_.empty()) {
                banner = std::wstring(Tr(L"SFTP 已断开：", L"SFTP disconnected: ")) + Utf8ToWide(error_) +
                         Tr(L"  （点击重新连接）", L"  (click to reconnect)");
            } else {
                banner = Tr(L"SFTP 未连接  （点击重新连接）", L"SFTP not connected  (click to reconnect)");
            }
            color = RGB(196, 48, 48);
        } else {
            banner = !status_.empty() ? status_ : std::wstring(Tr(L"已连接", L"Connected"));
            color = RGB(28, 130, 70);
        }
        bannerColor_ = color;
        SetWindowTextW(filterEdit_, banner.c_str());
        InvalidateRect(filterEdit_, nullptr, TRUE);
    }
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
    std::wstring folder = PickFolder(hwnd_, Tr(L"选择要上传的文件夹", L"Select folder to upload"));
    if (folder.empty()) return;
    std::string remote = RemoteJoin(path_, WideToUtf8(BaseNameW(folder)));
    if (owner_ && owner_->onUpload) owner_->onUpload(folder, remote);
}

void SftpPanel::Impl::doDownloadSelected() {
    if (!connected_ || busy_) return;
    auto sel = selectedEntries();
    if (sel.empty()) {
        if (statusLabel_) SetWindowTextW(statusLabel_, Tr(L"请选择要下载的文件。", L"Select a file to download."));
        return;
    }
    if (sel.size() == 1 && !sel[0].isDir) {
        downloadEntry(sel[0]);
        return;
    }
    if (sel.size() == 1 && sel[0].isDir) {
        std::wstring parent = PickFolder(hwnd_, Tr(L"选择下载到的文件夹...", L"Download folder into..."));
        if (parent.empty()) return;
        std::wstring localDir = JoinPathW(parent, Utf8ToWide(sel[0].name));
        std::string remote = RemoteJoin(path_, sel[0].name);
        if (owner_ && owner_->onDownloadDir) owner_->onDownloadDir(remote, localDir);
        return;
    }
    std::wstring folder = PickFolder(hwnd_, Tr(L"选择下载到的文件夹", L"Download selected items to folder"));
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
    if (sel[0].isDir) {
        navigate(RemoteJoin(path_, sel[0].name));
    } else if (owner_ && owner_->onOpenRemoteInternal) {
        std::string remote = RemoteJoin(path_, sel[0].name);
        owner_->onOpenRemoteInternal(remote, Utf8ToWide(sel[0].name));
    } else {
        downloadEntry(sel[0]);
    }
}

void SftpPanel::Impl::doMkdir() {
    if (!connected_ || busy_) return;
    std::wstring name;
    if (!InputBox(hwnd_, Tr(L"新建文件夹", L"New Folder"), Tr(L"文件夹名称：", L"New folder name:"), name)) return;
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
        if (statusLabel_) SetWindowTextW(statusLabel_, Tr(L"请选择一项进行重命名。", L"Select exactly one item to rename."));
        return;
    }
    std::wstring name = Utf8ToWide(sel[0].name);
    if (!InputBox(hwnd_, Tr(L"重命名", L"Rename"), Tr(L"新名称：", L"New name:"), name)) return;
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

// ===========================================================================
// Local file pane / transfer queue / context menus
// ===========================================================================
static void CopyToClipboardText(HWND owner, const std::wstring& text) {
    if (text.empty()) return;
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        void* p = GlobalLock(h);
        if (p) {
            memcpy(p, text.c_str(), bytes);
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
}

static std::wstring FileTimeToString(const FILETIME& ft) {
    SYSTEMTIME st{};
    if (!FileTimeToSystemTime(&ft, &st)) return L"";
    wchar_t buf[64];
    swprintf(buf, 64, L"%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

void SftpPanel::Impl::loadLocalDir(const std::wstring& path) {
    if (!hwnd_ || path.empty()) return;
    wchar_t full[MAX_PATH * 2];
    DWORD n = GetFullPathNameW(path.c_str(), MAX_PATH * 2, full, nullptr);
    if (n == 0 || n >= MAX_PATH * 2) return;
    std::wstring norm(full);
    while (norm.size() > 3 && (norm.back() == L'\\' || norm.back() == L'/')) norm.pop_back();
    DWORD attr = GetFileAttributesW(norm.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return;
    localPath_ = norm;
    if (localPathEdit_) SetWindowTextW(localPathEdit_, localPath_.c_str());
    localEntries_.clear();
    std::wstring pattern = JoinPathW(localPath_, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            LocalFileEntry e;
            e.name = fd.cFileName;
            e.fullPath = JoinPathW(localPath_, e.name);
            e.isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            e.size = ((uint64_t)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            e.mtime = fd.ftLastWriteTime;
            e.hasMtime = true;
            localEntries_.push_back(std::move(e));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(localEntries_.begin(), localEntries_.end(), [](const LocalFileEntry& a, const LocalFileEntry& b) {
        if (a.isDir != b.isDir) return a.isDir > b.isDir;
        return ToLowerW(a.name) < ToLowerW(b.name);
    });
    refreshLocalList();
    updateControls();
}

void SftpPanel::Impl::refreshLocalList() {
    if (!localList_) return;
    SendMessageW(localList_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(localList_);
    for (size_t i = 0; i < localEntries_.size(); ++i) {
        const auto& e = localEntries_[i];
        LVITEMW it{};
        it.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
        it.iItem = (int)i;
        it.pszText = (LPWSTR)e.name.c_str();
        it.iImage = e.isDir ? folderIcon_ : fileIcon_;
        it.lParam = (LPARAM)i;
        int row = (int)SendMessageW(localList_, LVM_INSERTITEMW, 0, (LPARAM)&it);
        if (row >= 0) {
            if (!e.isDir) {
                std::wstring sz = FormatSize(e.size);
                ListView_SetItemText(localList_, row, 1, sz.data());
            }
            if (e.hasMtime) {
                std::wstring tm = FileTimeToString(e.mtime);
                ListView_SetItemText(localList_, row, 2, tm.data());
            }
        }
    }
    SendMessageW(localList_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(localList_, nullptr, TRUE);
}

void SftpPanel::Impl::navigateLocal(const std::wstring& path) {
    loadLocalDir(path);
}

void SftpPanel::Impl::localUp() {
    if (localPath_.empty()) return;
    std::wstring p = localPath_;
    if (p.size() <= 3 && (p.size() == 2 && p[1] == L':' || p[0] == L'\\')) return;
    size_t slash = p.find_last_of(L'\\');
    if (slash == std::wstring::npos) return;
    std::wstring parent = p.substr(0, slash);
    if (parent.empty()) return;
    if (parent.size() == 2 && parent[1] == L':') parent += L'\\';
    if (parent == p) return;
    loadLocalDir(parent);
}

void SftpPanel::Impl::openLocalSelected() {
    if (!localList_) return;
    int idx = (int)SendMessageW(localList_, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    if (idx < 0) return;
    LVITEMW it{};
    it.mask = LVIF_PARAM;
    it.iItem = idx;
    if (!SendMessageW(localList_, LVM_GETITEMW, 0, (LPARAM)&it)) return;
    size_t di = (size_t)it.lParam;
    if (di >= localEntries_.size()) return;
    const auto& e = localEntries_[di];
    if (e.isDir) {
        navigateLocal(e.fullPath);
    } else if (owner_ && owner_->onUpload) {
        std::string remote = RemoteJoin(path_, WideToUtf8(e.name));
        owner_->onUpload(e.fullPath, remote);
    }
}

void SftpPanel::Impl::showRemoteContextMenu(int screenX, int screenY) {
    auto sel = selectedEntries();
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    bool canEdit = (sel.size() == 1 && !sel[0].isDir);
    bool hasFiles = false;
    for (auto& e : sel) if (!e.isDir) hasFiles = true;
    AppendMenuW(menu, MF_STRING | (canEdit ? MF_ENABLED : MF_GRAYED), 20, Tr(L"打开", L"Open"));
    AppendMenuW(menu, MF_STRING | (canEdit ? MF_ENABLED : MF_GRAYED), 21, Tr(L"用默认编辑器打开", L"Open with default editor"));
    AppendMenuW(menu, MF_STRING | (hasFiles ? MF_ENABLED : MF_GRAYED), 7, Tr(L"下载", L"Download"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (sel.empty() ? MF_GRAYED : MF_ENABLED), 4, Tr(L"删除", L"Delete"));
    AppendMenuW(menu, MF_STRING | (sel.size() == 1 ? MF_ENABLED : MF_GRAYED), 3, Tr(L"重命名", L"Rename"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (connected_ ? MF_ENABLED : MF_GRAYED), 12, Tr(L"新建文件...", L"New File..."));
    AppendMenuW(menu, MF_STRING | (connected_ ? MF_ENABLED : MF_GRAYED), 13, Tr(L"新建文件夹...", L"New Folder..."));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (sel.empty() ? MF_GRAYED : MF_ENABLED), 6, Tr(L"复制文件路径", L"Copy file path"));
    AppendMenuW(menu, MF_STRING | (sel.empty() ? MF_GRAYED : MF_ENABLED), 11, Tr(L"复制文件路径到终端", L"Copy file path to terminal"));
    AppendMenuW(menu, MF_STRING | (hasFiles ? MF_ENABLED : MF_GRAYED), 14, Tr(L"下载并复制到剪贴板", L"Download && copy to clipboard"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (sel.size() == 1 ? MF_ENABLED : MF_GRAYED), 5, Tr(L"属性/权限...", L"Properties / Permissions..."));
    AppendMenuW(menu, MF_STRING | (showHidden_ ? MF_CHECKED : MF_UNCHECKED), 8, Tr(L"显示隐藏文件", L"Show hidden files"));
    AppendMenuW(menu, MF_STRING, 9, Tr(L"刷新", L"Refresh"));
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (cmd == 12) {
        if (!connected_ || busy_) return;
        std::wstring name;
        if (!InputBox(hwnd_, Tr(L"新建文件", L"New File"), Tr(L"文件名：", L"File name:"), name)) return;
        name = TrimW(name);
        if (name.empty()) return;
        std::string remote = RemoteJoin(path_, WideToUtf8(name));
        if (owner_ && owner_->onCreateFile) owner_->onCreateFile(remote);
    } else if (cmd == 13) {
        doMkdir();
    } else if (cmd == 20 && sel.size() == 1 && !sel[0].isDir) {
        std::string remote = RemoteJoin(path_, sel[0].name);
        if (owner_ && owner_->onOpenRemoteSystem) owner_->onOpenRemoteSystem(remote, Utf8ToWide(sel[0].name));
    } else if (cmd == 21 && sel.size() == 1 && !sel[0].isDir) {
        std::string remote = RemoteJoin(path_, sel[0].name);
        if (owner_ && owner_->onOpenRemoteInternal) owner_->onOpenRemoteInternal(remote, Utf8ToWide(sel[0].name));
    } else if (cmd == 3) {
        doRename();
    } else if (cmd == 4) {
        doDelete();
    } else if (cmd == 5) {
        doProperties();
    } else if (cmd == 6) {
        std::wstring paths;
        for (auto& e : sel) {
            if (!paths.empty()) paths += L"\r\n";
            paths += Utf8ToWide(RemoteJoin(path_, e.name));
        }
        CopyToClipboardText(hwnd_, paths);
    } else if (cmd == 11) {
        if (sel.size() == 1) {
            std::string remote = RemoteJoin(path_, sel[0].name);
            if (owner_ && owner_->onCopyPathToTerminal) owner_->onCopyPathToTerminal(remote);
        }
    } else if (cmd == 7) {
        doDownloadSelected();
    } else if (cmd == 14) {
        doCopyFilesToClipboard();
    } else if (cmd == 8) {
        showHidden_ = !showHidden_;
        refreshList();
    } else if (cmd == 9) {
        if (owner_ && owner_->onNavigate) owner_->onNavigate(path_);
    }
}

void SftpPanel::Impl::doProperties() {
    auto sel = selectedEntries();
    if (sel.size() != 1) {
        if (statusLabel_) SetWindowTextW(statusLabel_, Tr(L"请选择一个文件或文件夹。", L"Select one file or folder."));
        return;
    }
    uint32_t mode = 0;
    if (ShowSftpPropertiesDialog(hwnd_, sel[0], mode)) {
        std::string remote = RemoteJoin(path_, sel[0].name);
        if (owner_ && owner_->onSetPermissions) owner_->onSetPermissions(remote, mode);
    }
}

void SftpPanel::Impl::doCopyFilesToClipboard() {
    auto sel = selectedEntries();
    std::vector<std::string> remotes;
    for (auto& e : sel) {
        if (!e.isDir) remotes.push_back(RemoteJoin(path_, e.name));
    }
    if (remotes.empty()) {
        if (statusLabel_) SetWindowTextW(statusLabel_, Tr(L"请选择要下载的文件。", L"Select files to download."));
        return;
    }
    if (owner_ && owner_->onCopyFilesToClipboard) owner_->onCopyFilesToClipboard(remotes);
}

const wchar_t* SftpPanel::Impl::selected_entries_open_text() const {
    return Tr(L"打开 / 下载", L"Open / Download");
}

void SftpPanel::Impl::showLocalContextMenu(int screenX, int screenY) {
    if (!localList_) return;
    int idx = (int)SendMessageW(localList_, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING | (idx >= 0 ? MF_ENABLED : MF_GRAYED), 1, Tr(L"上传到远程目录", L"Upload to remote folder"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2, Tr(L"打开文件夹", L"Open folder"));
    AppendMenuW(menu, MF_STRING, 3, Tr(L"刷新", L"Refresh"));
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (cmd == 1 && idx >= 0) {
        LVITEMW it{};
        it.mask = LVIF_PARAM;
        it.iItem = idx;
        if (SendMessageW(localList_, LVM_GETITEMW, 0, (LPARAM)&it)) {
            size_t di = (size_t)it.lParam;
            if (di < localEntries_.size() && owner_ && owner_->onUpload) {
                const auto& e = localEntries_[di];
                owner_->onUpload(e.fullPath, RemoteJoin(path_, WideToUtf8(e.name)));
            }
        }
    } else if (cmd == 2) {
        if (idx >= 0) {
            LVITEMW it{};
            it.mask = LVIF_PARAM;
            it.iItem = idx;
            if (SendMessageW(localList_, LVM_GETITEMW, 0, (LPARAM)&it)) {
                size_t di = (size_t)it.lParam;
                if (di < localEntries_.size() && localEntries_[di].isDir) navigateLocal(localEntries_[di].fullPath);
            }
        }
    } else if (cmd == 3) {
        loadLocalDir(localPath_);
    }
}

int SftpPanel::Impl::selectedQueueJobId() const {
    if (!queueList_) return 0;
    int idx = (int)SendMessageW(queueList_, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    if (idx < 0) return 0;
    LVITEMW it{};
    it.mask = LVIF_PARAM;
    it.iItem = idx;
    if (!SendMessageW(queueList_, LVM_GETITEMW, 0, (LPARAM)&it)) return 0;
    return (int)it.lParam;
}

void SftpPanel::Impl::showQueueContextMenu(int screenX, int screenY) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    int jid = selectedQueueJobId();
    AppendMenuW(menu, MF_STRING | (jid > 0 ? MF_ENABLED : MF_GRAYED), 1, Tr(L"重试选中任务", L"Retry selected"));
    AppendMenuW(menu, MF_STRING, 2, Tr(L"清除已完成任务", L"Clear completed"));
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (cmd == 1 && jid > 0 && owner_ && owner_->onRetryTransfer) owner_->onRetryTransfer(jid);
    else if (cmd == 2 && owner_ && owner_->onClearDoneTransfers) owner_->onClearDoneTransfers();
}

void SftpPanel::Impl::refreshQueueList() {
    if (!queueList_) return;
    SendMessageW(queueList_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(queueList_);
    for (size_t i = 0; i < transfers_.size(); ++i) {
        const auto& t = transfers_[i];
        LVITEMW it{};
        it.mask = LVIF_TEXT | LVIF_PARAM;
        it.iItem = (int)i;
        it.pszText = (LPWSTR)t.title.c_str();
        it.lParam = t.jobId;
        int row = (int)SendMessageW(queueList_, LVM_INSERTITEMW, 0, (LPARAM)&it);
        if (row >= 0) {
            std::wstring st = t.status;
            if (t.percent > 0 && t.percent < 100) st += L"  " + std::to_wstring(t.percent) + L"%";
            ListView_SetItemText(queueList_, row, 1, st.data());
        }
    }
    SendMessageW(queueList_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(queueList_, nullptr, TRUE);
    updateControls();
}

void SftpPanel::Impl::updateVisibility() {
    int cmd = showLocal_ ? SW_SHOW : SW_HIDE;
    if (localPathEdit_) ShowWindow(localPathEdit_, cmd);
    if (btnLocalUp_) ShowWindow(btnLocalUp_, cmd);
    if (localList_) ShowWindow(localList_, cmd);
    int qcmd = queueVisible_ ? SW_SHOW : SW_HIDE;
    if (queueHeader_) ShowWindow(queueHeader_, qcmd);
    if (queueList_) ShowWindow(queueList_, qcmd);
    if (btnRetry_) ShowWindow(btnRetry_, qcmd);
    if (btnClearDone_) ShowWindow(btnClearDone_, qcmd);
    if (btnPause_) ShowWindow(btnPause_, qcmd);
}

