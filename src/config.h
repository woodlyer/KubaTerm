#pragma once
#include "common.h"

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
};

struct AppConfig {
    std::wstring fontName = L"Consolas";
    int fontHeight = 16;        // pixel height
    int scrollback = 2000;
    int defaultBackspace = 0;
    bool autoSftp = true;
    bool copyOnSelect = false;
    bool confirmClose = true;
    bool rightClickPaste = false;
    int sftpWidth = 260;

    std::map<std::wstring, std::wstring> knownHosts; // "host:port" -> fingerprint hex
    std::vector<SessionConfig> sessions;

    void load();
    void save();

    std::wstring findKnownHost(const std::wstring& host, int port) const;
    void setKnownHost(const std::wstring& host, int port, const std::wstring& fp);

    // DPAPI-protected password storage (hex string). Empty input -> empty.
    static std::wstring EncryptPassword(const std::wstring& plain);
    static std::wstring DecryptPassword(const std::wstring& enc);

    static std::wstring HostKeyId(const std::wstring& host, int port);
};

std::wstring ConfigFilePath();
