#include "editor.h"
#include <commctrl.h>
#include <windowsx.h>

static const wchar_t* kEditorClass = L"KubaTermEditorWindow";
static const int IDC_ED_TEXT = 2301;
static const int IDC_ED_SAVE = 2302;
static const int IDC_ED_CLOSE = 2303;
static const int IDC_ED_STATUS = 2304;

struct EditorCtx {
    HWND hwnd = nullptr;
    HWND edit = nullptr;
    HWND saveBtn = nullptr;
    HWND closeBtn = nullptr;
    HWND status = nullptr;
    HFONT font = nullptr;
    HFONT uiFont = nullptr;
    std::wstring path;
    std::wstring name;
    std::function<void(const std::wstring&)> onSaved;
    bool modified = false;
    bool loading = false;
    bool savedOnce = false;
};

static bool ReadFileUtf8(const std::wstring& path, std::wstring& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz)) { CloseHandle(h); return false; }
    std::string data;
    if (sz.QuadPart > 0) {
        if (sz.QuadPart > 64LL * 1024 * 1024) { CloseHandle(h); return false; }
        data.resize((size_t)sz.QuadPart);
        DWORD rd = 0;
        if (!ReadFile(h, data.data(), (DWORD)data.size(), &rd, nullptr)) { CloseHandle(h); return false; }
        data.resize(rd);
    }
    CloseHandle(h);
    if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        data.erase(0, 3);
    }
    out = Utf8ToWide(data);
    return true;
}

static bool WriteFileUtf8(const std::wstring& path, const std::wstring& text) {
    std::string data = WideToUtf8(text);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size());
    CloseHandle(h);
    return ok;
}

static void LayoutEditor(EditorCtx* ctx) {
    if (!ctx || !ctx->hwnd) return;
    RECT rc{};
    GetClientRect(ctx->hwnd, &rc);
    int W = rc.right - rc.left;
    int H = rc.bottom - rc.top;
    const int barH = 36;
    if (ctx->status) MoveWindow(ctx->status, 10, H - barH, std::max(80, W - 190), barH, TRUE);
    if (ctx->saveBtn) MoveWindow(ctx->saveBtn, W - 174, H - barH + 5, 76, 26, TRUE);
    if (ctx->closeBtn) MoveWindow(ctx->closeBtn, W - 92, H - barH + 5, 76, 26, TRUE);
    if (ctx->edit) MoveWindow(ctx->edit, 0, 0, W, std::max(20, H - barH), TRUE);
}

static bool SaveEditor(EditorCtx* ctx, bool closeAfter) {
    if (!ctx || !ctx->edit) return false;
    int len = GetWindowTextLengthW(ctx->edit);
    std::wstring text;
    if (len > 0) {
        text.resize((size_t)len + 1);
        GetWindowTextW(ctx->edit, text.data(), len + 1);
        text.resize((size_t)wcslen(text.c_str()));
    }
    if (!WriteFileUtf8(ctx->path, text)) {
        MessageBoxW(ctx->hwnd, Tr(L"保存本地文件失败。", L"Failed to save the local file."),
                    L"KubaTerm", MB_OK | MB_ICONERROR);
        return false;
    }
    ctx->modified = false;
    ctx->savedOnce = true;
    if (ctx->onSaved) ctx->onSaved(ctx->path);
    if (ctx->status) SetWindowTextW(ctx->status, Tr(L"已保存并上传。", L"Saved and uploaded."));
    if (closeAfter) DestroyWindow(ctx->hwnd);
    return true;
}

static LRESULT CALLBACK EditorEditSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                           UINT_PTR, DWORD_PTR ref) {
    auto* ctx = reinterpret_cast<EditorCtx*>(ref);
    if (ctx && msg == WM_KEYDOWN && wParam == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) {
        SaveEditor(ctx, false);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, EditorEditSubclass, 1);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

static void CloseEditor(EditorCtx* ctx) {
    if (!ctx) return;
    if (ctx->modified) {
        int r = MessageBoxW(ctx->hwnd, Tr(L"文件已修改，是否保存？", L"The file has been modified. Save changes?"),
                            L"KubaTerm", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return;
        if (r == IDYES) {
            if (!SaveEditor(ctx, true)) return;
            return;
        }
    }
    DestroyWindow(ctx->hwnd);
}

static LRESULT CALLBACK EditorWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_CREATE: {
            ctx = reinterpret_cast<EditorCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (!ctx) return -1;
            ctx->hwnd = hwnd;
            ctx->uiFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            ctx->font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    FIXED_PITCH | FF_MODERN, L"Consolas");
            ctx->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                        WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL |
                                        ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_NOHIDESEL,
                                        0, 0, 100, 100, hwnd, (HMENU)(INT_PTR)IDC_ED_TEXT, g_hInst, nullptr);
            if (ctx->edit) {
                SendMessageW(ctx->edit, WM_SETFONT, (WPARAM)(ctx->font ? ctx->font : ctx->uiFont), TRUE);
                SetWindowSubclass(ctx->edit, EditorEditSubclass, 1, (DWORD_PTR)ctx);
                SendMessageW(ctx->edit, EM_SETLIMITTEXT, 0, 0);
            }
            ctx->status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
                                          0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_STATUS, g_hInst, nullptr);
            ctx->saveBtn = CreateWindowExW(0, L"BUTTON", Tr(L"保存", L"Save"),
                                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                           0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_SAVE, g_hInst, nullptr);
            ctx->closeBtn = CreateWindowExW(0, L"BUTTON", Tr(L"关闭", L"Close"),
                                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                            0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)IDC_ED_CLOSE, g_hInst, nullptr);
            for (HWND c : {ctx->status, ctx->saveBtn, ctx->closeBtn}) {
                if (c && ctx->uiFont) SendMessageW(c, WM_SETFONT, (WPARAM)ctx->uiFont, TRUE);
            }
            std::wstring text;
            bool ok = ReadFileUtf8(ctx->path, text);
            ctx->loading = true;
            if (ctx->edit) SetWindowTextW(ctx->edit, text.c_str());
            ctx->loading = false;
            ctx->modified = false;
            if (!ok && ctx->status)
                SetWindowTextW(ctx->status, Tr(L"无法读取文件内容。", L"Cannot read file contents."));
            std::wstring title = ctx->name + L" - KubaTerm";
            SetWindowTextW(hwnd, title.c_str());
            LayoutEditor(ctx);
            return 0;
        }
        case WM_SIZE:
            LayoutEditor(ctx);
            return 0;
        case WM_SETFOCUS:
            if (ctx && ctx->edit) SetFocus(ctx->edit);
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (!ctx) break;
            if (id == IDC_ED_TEXT && code == EN_CHANGE && !ctx->loading) {
                ctx->modified = true;
                if (ctx->status) SetWindowTextW(ctx->status, Tr(L"已修改（未保存）", L"Modified (unsaved)"));
                return 0;
            }
            if (id == IDC_ED_SAVE) { SaveEditor(ctx, false); return 0; }
            if (id == IDC_ED_CLOSE) { CloseEditor(ctx); return 0; }
            break;
        }
        case WM_KEYDOWN:
            if (wParam == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SaveEditor(ctx, false);
                return 0;
            }
            break;
        case WM_CLOSE:
            CloseEditor(ctx);
            return 0;
        case WM_DESTROY: {
            if (ctx) {
                if (ctx->font) { DeleteObject(ctx->font); ctx->font = nullptr; }
                auto cb = ctx->onSaved;
                delete ctx;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowInternalEditor(HWND owner, const std::wstring& localPath, const std::wstring& displayName,
                        std::function<void(const std::wstring&)> onSaved) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = EditorWndProc;
        wc.hInstance = g_hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kEditorClass;
        wc.hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(101));
        RegisterClassExW(&wc);
        registered = true;
    }
    auto* ctx = new EditorCtx();
    ctx->path = localPath;
    ctx->name = displayName;
    ctx->onSaved = std::move(onSaved);
    HWND h = CreateWindowExW(0, kEditorClass, displayName.c_str(),
                             WS_OVERLAPPEDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 860, 620,
                             owner, nullptr, g_hInst, ctx);
    if (!h) {
        delete ctx;
        return;
    }
    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);
    if (ctx->edit) SetFocus(ctx->edit);
}
