#pragma once
#include "common.h"
#include <functional>

struct SessionConfig {
    std::wstring name;
    std::wstring host;
    int port = 22;
    std::wstring username;
    std::wstring password;
    std::wstring keyfile;
    std::wstring passphrase;
    int backspace = 0;      // 0 = send DEL (0x7F), 1 = send BS (0x08 / ^H)
    bool showSftp = true;
    bool useAgent = false;  // authenticate via SSH agent (Pageant / OpenSSH ssh-agent)
    bool logSession = false;
    bool saveSecrets = true;

    // Proxy (SOCKS5 or HTTP CONNECT) used to reach the jump host, or the target if no jump host
    int proxyType = 0;      // 0 = none, 1 = SOCKS5, 2 = HTTP CONNECT
    std::wstring proxyHost;
    int proxyPort = 0;
    std::wstring proxyUser;
    std::wstring proxyPass;

    // SSH jump host (bastion)
    bool useJump = false;
    std::wstring jumpHost;
    int jumpPort = 22;
    std::wstring jumpUser;
    int jumpAuth = 0;       // 0 = password / keyboard-interactive, 1 = public key, 2 = SSH agent
    std::wstring jumpPassword;
    std::wstring jumpKeyfile;
    std::wstring jumpPassphrase;
};

struct HighlightRule {
    std::wstring pattern;
    uint32_t fg = 0xFFFFFF;
    uint32_t bg = 0;
    bool hasBg = false;
    bool caseSensitive = false;
    bool underline = false;
};

struct AppConfig {
    std::wstring fontName = L"Consolas";
    int fontHeight = 16;        // pixel height
    int scrollback = 2000;
    int defaultBackspace = 0;
    bool autoSftp = true;
    bool copyOnSelect = true;
    bool confirmClose = true;
    bool rightClickPaste = true;
    int sftpWidth = 260;
    bool sftpQueueVisible = true;
    std::wstring themeName = L"Kuba Dark";
    int language = 1; // 1 = Chinese, 0 = English
    bool autoLogSessions = false;
    std::wstring logFolder;
    int logMaxMB = 5;
    bool confirmMultiLinePaste = true;
    std::wstring externalEditor;
    int configVersion = 0;

    // Portable master-password encryption (for using the same config on another PC)
    bool portableSecrets = false;
    std::wstring secretSalt;   // hex
    std::wstring masterCheck;  // MP1:... verification blob

    std::map<std::wstring, std::wstring> knownHosts; // "host:port" -> fingerprint hex
    std::map<std::wstring, std::wstring> openWith;   // extension (lower, ".log", "*") -> program path
    std::vector<HighlightRule> highlightRules;
    bool highlightEnabled = true;
    std::wstring highlightSyntax = L"standard";
    std::vector<SessionConfig> sessions;

    bool load();
    void save();

    std::wstring findKnownHost(const std::wstring& host, int port) const;
    void setKnownHost(const std::wstring& host, int port, const std::wstring& fp);

    // DPAPI- or master-password-protected password storage (hex/MP1 string). Empty input -> empty.
    static std::wstring EncryptPassword(const std::wstring& plain);
    static std::wstring DecryptPassword(const std::wstring& enc);
    static void SetMasterPrompt(std::function<bool(std::wstring&)> cb);
    bool enablePortableSecrets(const std::wstring& master);
    void disablePortableSecrets();
    static bool hasPortableMasterUnlocked();

    static std::wstring HostKeyId(const std::wstring& host, int port);

    static std::vector<HighlightRule> DefaultHighlightRules();
};

std::wstring ConfigFilePath();
