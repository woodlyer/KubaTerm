#include "common.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <KnownFolders.h>
#include <bcrypt.h>

HINSTANCE g_hInst = nullptr;

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w;
    w.resize((size_t)n);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string WideToUtf8(const wchar_t* s, int len) {
    if (!s || len <= 0) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s, len, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out;
    out.resize((size_t)n);
    WideCharToMultiByte(CP_UTF8, 0, s, len, out.data(), n, nullptr, nullptr);
    return out;
}

std::string WideToUtf8(const std::wstring& s) {
    return WideToUtf8(s.data(), (int)s.size());
}

void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back((char)cp);
    } else if (cp <= 0x7FF) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

bool IsCombining(uint32_t cp) {
    return (cp >= 0x0300 && cp <= 0x036F) ||
           (cp >= 0x0483 && cp <= 0x0489) ||
           (cp >= 0x0591 && cp <= 0x05BD) ||
           (cp >= 0x0610 && cp <= 0x061A) ||
           (cp >= 0x064B && cp <= 0x065F) ||
           (cp >= 0x0670 && cp <= 0x0670) ||
           (cp >= 0x06D6 && cp <= 0x06ED) ||
           (cp >= 0x1AB0 && cp <= 0x1AFF) ||
           (cp >= 0x1DC0 && cp <= 0x1DFF) ||
           (cp >= 0x20D0 && cp <= 0x20FF) ||
           (cp >= 0xFE00 && cp <= 0xFE0F) ||
           (cp >= 0xFE20 && cp <= 0xFE2F) ||
           (cp >= 0x1F3FB && cp <= 0x1F3FF);
}

int CodepointWidth(uint32_t cp) {
    if (cp == 0) return 0;
    if (cp < 32 || (cp >= 0x7F && cp < 0xA0)) return 0;
    if (IsCombining(cp)) return 0;
    if (cp < 0x1100) return 1;
    // East Asian wide / fullwidth ranges
    if ((cp >= 0x1100 && cp <= 0x115F) ||
        cp == 0x2329 || cp == 0x232A ||
        (cp >= 0x2E80 && cp <= 0x303E) ||
        (cp >= 0x3041 && cp <= 0x33FF) ||
        (cp >= 0x3400 && cp <= 0x4DBF) ||
        (cp >= 0x4E00 && cp <= 0x9FFF) ||
        (cp >= 0xA000 && cp <= 0xA4CF) ||
        (cp >= 0xA960 && cp <= 0xA97F) ||
        (cp >= 0xAC00 && cp <= 0xD7A3) ||
        (cp >= 0xF900 && cp <= 0xFAFF) ||
        (cp >= 0xFE10 && cp <= 0xFE19) ||
        (cp >= 0xFE30 && cp <= 0xFE6F) ||
        (cp >= 0xFF00 && cp <= 0xFF60) ||
        (cp >= 0xFFE0 && cp <= 0xFFE6) ||
        (cp >= 0x1B000 && cp <= 0x1B001) ||
        (cp >= 0x1F200 && cp <= 0x1F251) ||
        (cp >= 0x1F300 && cp <= 0x1FAFF) ||
        (cp >= 0x20000 && cp <= 0x3FFFD)) {
        return 2;
    }
    return 1;
}

std::wstring ToLowerW(std::wstring s) {
    for (auto& c : s) {
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    }
    return s;
}

std::string ToLowerA(std::string s) {
    for (auto& c : s) {
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return s;
}

std::string TrimA(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::wstring TrimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

std::string HexEncode(const unsigned char* data, size_t len) {
    static const char* hx = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(hx[data[i] >> 4]);
        out.push_back(hx[data[i] & 15]);
    }
    return out;
}

bool HexDecode(const std::string& hex, std::vector<unsigned char>& out) {
    if (hex.size() % 2) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < hex.size(); i += 2) {
        int a = val(hex[i]), b = val(hex[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back((unsigned char)((a << 4) | b));
    }
    return true;
}


std::string Base64Encode(const std::string& data) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i + 2 < data.size()) {
        unsigned v = ((unsigned char)data[i] << 16) | ((unsigned char)data[i + 1] << 8) | (unsigned char)data[i + 2];
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
        out.push_back(tbl[v & 63]);
        i += 3;
    }
    if (i + 1 == data.size()) {
        unsigned v = (unsigned char)data[i] << 16;
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out += "==";
    } else if (i + 2 == data.size()) {
        unsigned v = ((unsigned char)data[i] << 16) | ((unsigned char)data[i + 1] << 8);
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
        out.push_back('=');
    }
    return out;
}

bool Base64Decode(const std::string& text, std::string& out) {
    out.clear();
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        if (c == '=') return -2;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') return -3;
        return -1;
    };
    int buf = 0, bits = 0;
    for (char c : text) {
        int v = val(c);
        if (v == -3) continue;
        if (v == -2) break;
        if (v < 0) return false;
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back((char)((buf >> bits) & 0xFF));
        }
    }
    return true;
}


static int gUiLanguage = 1;
int GetUiLanguage() { return gUiLanguage; }
void SetUiLanguage(int lang) { gUiLanguage = (lang == 0) ? 0 : 1; }
const wchar_t* Tr(const wchar_t* zh, const wchar_t* en) {
    return gUiLanguage == 1 ? zh : en;
}

const std::vector<TerminalTheme>& GetThemes() {
    static const std::vector<TerminalTheme> themes = []() {
        std::vector<TerminalTheme> v;
        auto add = [&](const wchar_t* name, uint32_t fg, uint32_t bg, uint32_t cursor, uint32_t sel,
                       std::initializer_list<uint32_t> pal) {
            TerminalTheme t{};
            t.name = name;
            t.fg = fg; t.bg = bg; t.cursor = cursor; t.selection = sel;
            int i = 0;
            for (uint32_t c : pal) { if (i < 16) t.palette[i++] = c; }
            v.push_back(t);
        };
        // Kuba Dark
        add(L"Kuba Dark", 0xE5E5E5, 0x101010, 0xE5E5E5, 0x264F78, {
            0x000000, 0xCD3131, 0x0DBC79, 0xE5E510, 0x2472C8, 0xBC3FBC, 0x11A8CD, 0xE5E5E5,
            0x666666, 0xF14C4C, 0x23D18B, 0xF5F543, 0x3B8EEA, 0xD670D6, 0x29B8DB, 0xFFFFFF});
        // One Dark
        add(L"One Dark", 0xABB2BF, 0x282C34, 0x528BFF, 0x3E4451, {
            0x282C34, 0xE06C75, 0x98C379, 0xE5C07B, 0x61AFEF, 0xC678DD, 0x56B6C2, 0xABB2BF,
            0x5C6370, 0xE06C75, 0x98C379, 0xE5C07B, 0x61AFEF, 0xC678DD, 0x56B6C2, 0xFFFFFF});
        // Dracula
        add(L"Dracula", 0xF8F8F2, 0x282A36, 0xF8F8F2, 0x44475A, {
            0x21222C, 0xFF5555, 0x50FA7B, 0xF1FA8C, 0xBD93F9, 0xFF79C6, 0x8BE9FD, 0xF8F8F2,
            0x6272A4, 0xFF6E6E, 0x69FF94, 0xFFFFA5, 0xD6ACFF, 0xFF92D0, 0xA4FFFF, 0xFFFFFF});
        // Nord
        add(L"Nord", 0xD8DEE9, 0x2E3440, 0xD8DEE9, 0x434C5E, {
            0x3B4252, 0xBF616A, 0xA3BE8C, 0xEBCB8B, 0x81A1C1, 0xB48EAD, 0x88C0D0, 0xE5E9F0,
            0x4C566A, 0xBF616A, 0xA3BE8C, 0xEBCB8B, 0x81A1C1, 0xB48EAD, 0x8FBCBB, 0xECEFF4});
        // Solarized Dark
        add(L"Solarized Dark", 0x839496, 0x002B36, 0x93A1A1, 0x073642, {
            0x073642, 0xDC322F, 0x859900, 0xB58900, 0x268BD2, 0xD33682, 0x2AA198, 0xEEE8D5,
            0x002B36, 0xCB4B16, 0x586E75, 0x657B83, 0x839496, 0x6C71C4, 0x93A1A1, 0xFDF6E3});
        // Solarized Light
        add(L"Solarized Light", 0x657B83, 0xFDF6E3, 0x586E75, 0xEEE8D5, {
            0x073642, 0xDC322F, 0x859900, 0xB58900, 0x268BD2, 0xD33682, 0x2AA198, 0xEEE8D5,
            0x002B36, 0xCB4B16, 0x586E75, 0x657B83, 0x839496, 0x6C71C4, 0x93A1A1, 0xFDF6E3});
        // Matrix
        add(L"Matrix", 0x33FF66, 0x000000, 0x33FF66, 0x004422, {
            0x001100, 0x00AA33, 0x33FF66, 0x88FF99, 0x00CC44, 0x22FF77, 0x66FF99, 0xBBFFCC,
            0x004411, 0x00CC44, 0x55FF77, 0xAAFFBB, 0x22DD55, 0x44FF88, 0x88FFAA, 0xEEFFEE});
        // Gruvbox Dark
        add(L"Gruvbox Dark", 0xEBDBB2, 0x282828, 0xEBDBB2, 0x504945, {
            0x282828, 0xCC241D, 0x98971A, 0xD79921, 0x458588, 0xB16286, 0x689D6A, 0xA89984,
            0x928374, 0xFB4934, 0xB8BB26, 0xFABD2F, 0x83A598, 0xD3869B, 0x8EC07C, 0xEBDBB2});
        // Tokyo Night
        add(L"Tokyo Night", 0xC0CAF5, 0x1A1B26, 0xC0CAF5, 0x33467C, {
            0x15161E, 0xF7768E, 0x9ECE6A, 0xE0AF68, 0x7AA2F7, 0xBB9AF7, 0x7DCFFF, 0xA9B1D6,
            0x414868, 0xF7768E, 0x9ECE6A, 0xE0AF68, 0x7AA2F7, 0xBB9AF7, 0x7DCFFF, 0xC0CAF5});
        // Catppuccin Mocha
        add(L"Catppuccin Mocha", 0xCDD6F4, 0x1E1E2E, 0xF5E0DC, 0x585B70, {
            0x45475A, 0xF38BA8, 0xA6E3A1, 0xF9E2AF, 0x89B4FA, 0xF5C2E7, 0x94E2D5, 0xBAC2DE,
            0x585B70, 0xF38BA8, 0xA6E3A1, 0xF9E2AF, 0x89B4FA, 0xF5C2E7, 0x94E2D5, 0xA6ADC8});
        // GitHub Dark
        add(L"GitHub Dark", 0xC9D1D9, 0x0D1117, 0xC9D1D9, 0x264F78, {
            0x484F58, 0xFF7B72, 0x3FB950, 0xD29922, 0x58A6FF, 0xBC8CFF, 0x39C5CF, 0xB1BAC4,
            0x6E7681, 0xFFA198, 0x56D364, 0xE3B341, 0x79C0FF, 0xD2A8FF, 0x56D4DD, 0xF0F6FC});

        // Light
        add(L"Light", 0x1E1E1E, 0xFFFFFF, 0x000000, 0xADD6FF, {
            0x000000, 0xC41A16, 0x1B7C22, 0xB58900, 0x1565C0, 0x8E24AA, 0x00838F, 0x666666,
            0x555555, 0xE53935, 0x2E7D32, 0xF9A825, 0x1976D2, 0xAB47BC, 0x0097A7, 0x000000});
        return v;
    }();
    return themes;
}

const TerminalTheme* FindTheme(const std::wstring& name) {
    const auto& themes = GetThemes();
    for (const auto& t : themes) {
        if (t.name == name) return &t;
    }
    return themes.empty() ? nullptr : &themes[0];
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s(buf);
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"." : s.substr(0, p);
}

std::wstring GetAppDataDir() {
    wchar_t* p = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p)) && p) {
        dir = p;
        CoTaskMemFree(p);
    } else {
        wchar_t buf[MAX_PATH];
        DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
        dir = n > 0 ? std::wstring(buf, n) : ExeDir();
    }
    dir += L"\\KubaTerm";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring JoinPathW(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    wchar_t last = a.back();
    if (last == L'\\' || last == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring BaseNameW(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::string RemoteJoin(const std::string& base, const std::string& name) {
    if (name.empty()) return base;
    if (name[0] == '/') return name;
    if (base.empty()) return "/" + name;
    if (base == "/") return "/" + name;
    if (base.back() == '/') return base + name;
    return base + "/" + name;
}

std::string RemoteDirName(const std::string& path) {
    if (path.empty() || path == "/") return "/";
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    size_t pos = p.find_last_of('/');
    if (pos == std::string::npos) return ".";
    if (pos == 0) return "/";
    return p.substr(0, pos);
}

std::string RemoteBaseName(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    size_t pos = p.find_last_of('/');
    return pos == std::string::npos ? p : p.substr(pos + 1);
}

std::wstring FormatSize(uint64_t bytes) {
    wchar_t buf[64];
    if (bytes < 1024) {
        swprintf(buf, 64, L"%llu B", (unsigned long long)bytes);
    } else if (bytes < 1024ull * 1024) {
        swprintf(buf, 64, L"%.1f KB", bytes / 1024.0);
    } else if (bytes < 1024ull * 1024 * 1024) {
        swprintf(buf, 64, L"%.2f MB", bytes / (1024.0 * 1024.0));
    } else {
        swprintf(buf, 64, L"%.2f GB", bytes / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

std::wstring FormatTime(uint32_t unixTime) {
    if (unixTime == 0) return L"";
    FILETIME ft;
    ULONGLONG t = (ULONGLONG)unixTime * 10000000ULL + 116444736000000000ULL;
    ft.dwLowDateTime = (DWORD)(t & 0xFFFFFFFF);
    ft.dwHighDateTime = (DWORD)(t >> 32);
    SYSTEMTIME st;
    FileTimeToSystemTime(&ft, &st);
    wchar_t buf[64];
    swprintf(buf, 64, L"%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    return buf;
}

std::string FormatLastError(unsigned long code) {
    wchar_t* p = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, (LPWSTR)&p, 0, nullptr);
    std::wstring w = p ? p : L"";
    if (p) LocalFree(p);
    while (!w.empty() && (w.back() == L'\r' || w.back() == L'\n' || w.back() == L' ')) w.pop_back();
    char buf[64];
    sprintf(buf, " (error %lu)", code);
    return WideToUtf8(w) + buf;
}

static std::wstring ShellItemPath(IShellItem* item) {
    if (!item) return L"";
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

std::wstring PickOpenFile(HWND owner, bool multi, std::vector<std::wstring>* files) {
    if (files) files->clear();
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return L"";
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST;
    if (multi) opts |= FOS_ALLOWMULTISELECT;
    dlg->SetOptions(opts);
    std::wstring first;
    if (SUCCEEDED(dlg->Show(owner))) {
        if (multi && files) {
            IShellItemArray* arr = nullptr;
            if (SUCCEEDED(dlg->GetResults(&arr)) && arr) {
                DWORD count = 0;
                arr->GetCount(&count);
                for (DWORD i = 0; i < count; ++i) {
                    IShellItem* it = nullptr;
                    if (SUCCEEDED(arr->GetItemAt(i, &it)) && it) {
                        std::wstring p = ShellItemPath(it);
                        if (!p.empty()) {
                            if (first.empty()) first = p;
                            files->push_back(p);
                        }
                        it->Release();
                    }
                }
                arr->Release();
            }
        } else {
            IShellItem* it = nullptr;
            if (SUCCEEDED(dlg->GetResult(&it)) && it) {
                first = ShellItemPath(it);
                it->Release();
            }
        }
    }
    dlg->Release();
    return first;
}

std::wstring PickSaveFile(HWND owner, const std::wstring& defaultName) {
    IFileSaveDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return L"";
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST;
    dlg->SetOptions(opts);
    if (!defaultName.empty()) dlg->SetFileName(defaultName.c_str());
    std::wstring out;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it)) && it) {
            out = ShellItemPath(it);
            it->Release();
        }
    }
    dlg->Release();
    return out;
}

std::wstring PickFolder(HWND owner, const std::wstring& title) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return L"";
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST;
    dlg->SetOptions(opts);
    if (!title.empty()) dlg->SetTitle(title.c_str());
    std::wstring out;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it)) && it) {
            out = ShellItemPath(it);
            it->Release();
        }
    }
    dlg->Release();
    return out;
}

// ===========================================================================
// Single-file runtime: embedded DLLs extracted to a local cache
// ===========================================================================
static bool LoadResourceBytes(int resId, const void*& data, DWORD& size) {
    data = nullptr;
    size = 0;
    HRSRC res = FindResourceW(g_hInst, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!res) return false;
    DWORD sz = SizeofResource(g_hInst, res);
    if (sz == 0) return false;
    HGLOBAL hg = LoadResource(g_hInst, res);
    if (!hg) return false;
    void* p = LockResource(hg);
    if (!p) return false;
    data = p;
    size = sz;
    return true;
}

static bool ExistingFileEquals(const std::wstring& path, const void* data, DWORD size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(h, &li) || li.QuadPart != (LONGLONG)size) {
        CloseHandle(h);
        return false;
    }
    const BYTE* src = reinterpret_cast<const BYTE*>(data);
    std::vector<BYTE> buf(64 * 1024);
    DWORD total = 0;
    bool same = true;
    while (total < size) {
        DWORD want = std::min<DWORD>((DWORD)buf.size(), size - total);
        DWORD rd = 0;
        if (!ReadFile(h, buf.data(), want, &rd, nullptr) || rd != want) {
            same = false;
            break;
        }
        if (memcmp(buf.data(), src + total, want) != 0) {
            same = false;
            break;
        }
        total += rd;
    }
    CloseHandle(h);
    return same;
}

static bool ExtractResourceFile(int resId, const std::wstring& dir, const wchar_t* name) {
    const void* data = nullptr;
    DWORD size = 0;
    if (!LoadResourceBytes(resId, data, size)) return false;
    std::wstring dest = JoinPathW(dir, name);
    if (ExistingFileEquals(dest, data, size)) return true;
    std::wstring tmp = dest + L".tmp-" + std::to_wstring(GetCurrentProcessId());
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const BYTE* src = reinterpret_cast<const BYTE*>(data);
    DWORD total = 0;
    bool ok = true;
    while (total < size) {
        DWORD wr = 0;
        DWORD chunk = std::min<DWORD>(1024 * 1024, size - total);
        if (!WriteFile(h, src + total, chunk, &wr, nullptr) || wr != chunk) {
            ok = false;
            break;
        }
        total += wr;
    }
    FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return ExistingFileEquals(dest, data, size);
    }
    return true;
}

bool EnsureEmbeddedRuntime() {
    static int state = 0; // 0 = not tried, 1 = ready, -1 = failed
    if (state == 1) return true;
    if (state == -1) return false;

    struct Item { int resId; const wchar_t* name; };
    static const Item kItems[] = {
        {3001, L"ghostty-vt.dll"},
        {3002, L"libssh2-1.dll"},
        {3003, L"zlib1.dll"},
    };

    wchar_t baseBuf[MAX_PATH] = {0};
    std::wstring base;
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", baseBuf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        base = std::wstring(baseBuf, n);
    } else {
        wchar_t tmp[MAX_PATH] = {0};
        DWORD tn = GetTempPathW(MAX_PATH, tmp);
        base = (tn > 0 && tn < MAX_PATH) ? std::wstring(tmp, tn) : ExeDir();
    }
    std::wstring dir = JoinPathW(JoinPathW(base, L"KubaTerm"), L"runtime\\1.0.0");

    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    bool ok = true;
    for (const auto& it : kItems) {
        if (!ExtractResourceFile(it.resId, dir, it.name)) {
            ok = false;
            break;
        }
    }
    if (!ok) {
        wchar_t tmp[MAX_PATH] = {0};
        DWORD tn = GetTempPathW(MAX_PATH, tmp);
        std::wstring alt = JoinPathW((tn > 0 && tn < MAX_PATH) ? std::wstring(tmp, tn) : ExeDir(),
                                     L"KubaTerm-runtime-" + std::to_wstring(GetCurrentProcessId()));
        SHCreateDirectoryExW(nullptr, alt.c_str(), nullptr);
        ok = true;
        for (const auto& it : kItems) {
            if (!ExtractResourceFile(it.resId, alt, it.name)) {
                ok = false;
                break;
            }
        }
        if (ok) dir = alt;
    }
    if (!ok) {
        state = -1;
        return false;
    }
    SetDllDirectoryW(dir.c_str());
    state = 1;
    return true;
}

std::wstring GetEmbeddedLicenseText() {
    std::wstring out;
    const int ids[] = {3004, 3005, 3006};
    const wchar_t* titles[] = {
        L"libssh2 license\n================\n",
        L"\nzlib license\n============\n",
        L"\nScintilla license\n=================\n",
    };
    for (int i = 0; i < 3; ++i) {
        const void* data = nullptr;
        DWORD size = 0;
        if (!LoadResourceBytes(ids[i], data, size)) continue;
        out += titles[i];
        out += Utf8ToWide(std::string(reinterpret_cast<const char*>(data), size));
        out += L"\n";
    }
    return out;
}
