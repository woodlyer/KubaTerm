#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <memory>
#include <functional>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <cstdint>
#include <cstdio>
#include <cwchar>

extern HINSTANCE g_hInst;

// ---------------------------------------------------------------------------
// UTF-8 / UTF-16 helpers
// ---------------------------------------------------------------------------
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::string WideToUtf8(const wchar_t* s, int len);

inline std::wstring Utf8ToWide(const char* s) { return Utf8ToWide(std::string(s ? s : "")); }

// Terminal/CJK width: 0 = combining, 1 = narrow, 2 = wide
int CodepointWidth(uint32_t cp);
bool IsCombining(uint32_t cp);

// Encode one Unicode scalar as UTF-8 (returns bytes appended)
void AppendUtf8(std::string& out, uint32_t cp);

std::wstring ToLowerW(std::wstring s);
std::string ToLowerA(std::string s);
std::string TrimA(const std::string& s);
std::wstring TrimW(const std::wstring& s);

std::string HexEncode(const unsigned char* data, size_t len);
bool HexDecode(const std::string& hex, std::vector<unsigned char>& out);
std::string Base64Encode(const std::string& data);
bool Base64Decode(const std::string& text, std::string& out);

std::wstring GetAppDataDir();
std::wstring JoinPathW(const std::wstring& a, const std::wstring& b);
std::wstring BaseNameW(const std::wstring& path);
std::wstring ExeDir();
bool EnsureEmbeddedRuntime();
std::wstring GetEmbeddedLicenseText();

// Remote POSIX path helpers (UTF-8)
std::string RemoteJoin(const std::string& base, const std::string& name);
std::string RemoteDirName(const std::string& path);
std::string RemoteBaseName(const std::string& path);

// Formatting helpers
std::wstring FormatSize(uint64_t bytes);
std::wstring FormatTime(uint32_t unixTime);

std::string FormatLastError(unsigned long code);

// Custom window messages
#define WM_APP_SHELL_DATA      (WM_APP + 10)
#define WM_APP_SHELL_STATE     (WM_APP + 11)
#define WM_APP_SFTP_RESULT     (WM_APP + 12)
#define WM_APP_HOSTKEY_PROMPT  (WM_APP + 13)
#define WM_APP_SFTP_CONFLICT   (WM_APP + 14)
#define WM_APP_PASSWORD_PROMPT (WM_APP + 15)
#define WM_APP_PASSWORD_SAVE   (WM_APP + 16)

// Dialog helpers
std::wstring PickOpenFile(HWND owner, bool multi, std::vector<std::wstring>* files);
std::wstring PickSaveFile(HWND owner, const std::wstring& defaultName);
std::wstring PickFolder(HWND owner, const std::wstring& title);
bool InputBox(HWND owner, const std::wstring& title, const std::wstring& prompt,
              std::wstring& value);


// ---------------------------------------------------------------------------
// Lightweight UI localization (1 = Simplified Chinese, 0 = English)
// ---------------------------------------------------------------------------
int GetUiLanguage();
void SetUiLanguage(int lang);
const wchar_t* Tr(const wchar_t* zh, const wchar_t* en);

struct TerminalTheme {
    std::wstring name;
    uint32_t fg;
    uint32_t bg;
    uint32_t cursor;
    uint32_t selection;
    uint32_t palette[16];
};
const std::vector<TerminalTheme>& GetThemes();
const TerminalTheme* FindTheme(const std::wstring& name);

struct SftpConflictPrompt {
    std::wstring fileName;
    bool isUpload = true;
    uint64_t newSize = 0;
    uint64_t existingSize = 0;
    int policy = 0; // 0 overwrite, 1 skip, 2 auto rename
    bool applyAll = false;
    bool cancelled = false;
};

struct HostKeyPrompt {
    std::wstring host;
    int port;
    std::wstring fingerprint;
    std::wstring rawHex;
    bool isNew;
    bool accepted;
};

struct PasswordPrompt {
    int sessionId = 0;
    int kind = 0; // 0 = target password, 1 = jump-host password
    std::wstring prompt;
    std::wstring value;
    bool accepted = false;
};

struct PasswordSavePrompt {
    int sessionId = 0;
    int kind = 0; // 0 = target password, 1 = jump-host password
    std::wstring password;
    bool save = false;
};
