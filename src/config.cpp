#include "config.h"
#include <fstream>
#include <sstream>
#include <dpapi.h>

static std::string EncodeVal(const std::wstring& w) {
    std::string s = WideToUtf8(w);
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out.push_back(c);
    }
    return out;
}

static std::wstring DecodeVal(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char c = s[i + 1];
            if (c == 'n') { out.push_back('\n'); ++i; }
            else if (c == 'r') { out.push_back('\r'); ++i; }
            else if (c == '\\') { out.push_back('\\'); ++i; }
            else out.push_back(s[i]);
        } else {
            out.push_back(s[i]);
        }
    }
    return Utf8ToWide(out);
}

std::wstring ConfigFilePath() {
    return JoinPathW(ExeDir(), L"KubaTerm.ini");
}

std::wstring AppConfig::HostKeyId(const std::wstring& host, int port) {
    return ToLowerW(host) + L":" + std::to_wstring(port);
}

std::wstring AppConfig::findKnownHost(const std::wstring& host, int port) const {
    auto it = knownHosts.find(HostKeyId(host, port));
    return it == knownHosts.end() ? L"" : it->second;
}

void AppConfig::setKnownHost(const std::wstring& host, int port, const std::wstring& fp) {
    knownHosts[HostKeyId(host, port)] = fp;
}

std::wstring AppConfig::EncryptPassword(const std::wstring& plain) {
    if (plain.empty()) return L"";
    std::string bytes = WideToUtf8(plain);
    DATA_BLOB in{};
    in.pbData = (BYTE*)bytes.data();
    in.cbData = (DWORD)bytes.size();
    DATA_BLOB out{};
    static const wchar_t* entropyText = L"KubaTerm.Password.v1";
    std::string ent = WideToUtf8(entropyText);
    DATA_BLOB entBlob{};
    entBlob.pbData = (BYTE*)ent.data();
    entBlob.cbData = (DWORD)ent.size();
    if (!CryptProtectData(&in, L"KubaTerm", &entBlob, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return L"";
    }
    std::string hex = HexEncode(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return Utf8ToWide(hex);
}

std::wstring AppConfig::DecryptPassword(const std::wstring& enc) {
    if (enc.empty()) return L"";
    std::string hex = WideToUtf8(enc);
    std::vector<unsigned char> data;
    if (!HexDecode(hex, data) || data.empty()) return L"";
    DATA_BLOB in{};
    in.pbData = data.data();
    in.cbData = (DWORD)data.size();
    std::string ent = WideToUtf8(L"KubaTerm.Password.v1");
    DATA_BLOB entBlob{};
    entBlob.pbData = (BYTE*)ent.data();
    entBlob.cbData = (DWORD)ent.size();
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, &entBlob, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        return L"";
    }
    std::wstring w = Utf8ToWide(std::string((const char*)out.pbData, out.cbData));
    LocalFree(out.pbData);
    return w;
}

void AppConfig::load() {
    std::wstring path = ConfigFilePath();
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        save();
        return;
    }

    std::string section;
    std::vector<std::pair<std::wstring, std::wstring>> knownEntries;
    std::map<std::wstring, std::wstring> khTemp;
    struct TempSession {
        std::map<std::string, std::wstring> kv;
    };
    std::map<int, TempSession> tempSessions;

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            section = line.substr(1, line.size() - 2);
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);

        if (section == "General") {
            if (key == "FontName") fontName = DecodeVal(val);
            else if (key == "FontHeight") fontHeight = atoi(val.c_str());
            else if (key == "Scrollback") scrollback = atoi(val.c_str());
            else if (key == "DefaultBackspace") defaultBackspace = atoi(val.c_str());
            else if (key == "AutoSftp") autoSftp = atoi(val.c_str()) != 0;
            else if (key == "CopyOnSelect") copyOnSelect = atoi(val.c_str()) != 0;
            else if (key == "ConfirmClose") confirmClose = atoi(val.c_str()) != 0;
            else if (key == "RightClickPaste") rightClickPaste = atoi(val.c_str()) != 0;
            else if (key == "SftpWidth") sftpWidth = atoi(val.c_str());
            else if (key == "ThemeName") themeName = DecodeVal(val);
            else if (key == "Language") language = atoi(val.c_str());
            else if (key == "AutoLogSessions") autoLogSessions = atoi(val.c_str()) != 0;
            else if (key == "LogFolder") logFolder = DecodeVal(val);
            else if (key == "LogMaxMB") logMaxMB = atoi(val.c_str());
            else if (key == "ConfirmMultiLinePaste") confirmMultiLinePaste = atoi(val.c_str()) != 0;
            else if (key == "ExternalEditor") externalEditor = DecodeVal(val);
            else if (key == "ConfigVersion") configVersion = atoi(val.c_str());
        } else if (section == "KnownHosts") {
            size_t dot = key.find('.');
            if (dot != std::string::npos) {
                int idx = atoi(key.substr(0, dot).c_str());
                std::string field = key.substr(dot + 1);
                // store in temporary vector keyed by index
                if (knownEntries.size() <= (size_t)idx) knownEntries.resize((size_t)idx + 1);
                if (field == "host") knownEntries[(size_t)idx].first = DecodeVal(val);
                else if (field == "fp") knownEntries[(size_t)idx].second = DecodeVal(val);
            }
        } else if (section.rfind("Session.", 0) == 0) {
            int idx = atoi(section.c_str() + 8);
            auto& kv = tempSessions[idx].kv;
            if (key == "password") {
                // stored DPAPI hex, keep raw (already ascii)
                kv[key] = DecodeVal(val);
            } else {
                kv[key] = DecodeVal(val);
            }
        }
    }

    // KnownHosts: entries pair host + fp where host stored as "host:port"
    for (auto& e : knownEntries) {
        if (!e.first.empty() && !e.second.empty()) {
            knownHosts[e.first] = e.second;
        }
    }

    if (fontHeight < 8) fontHeight = 8;
    if (fontHeight > 48) fontHeight = 48;
    if (scrollback < 100) scrollback = 100;
    if (scrollback > 100000) scrollback = 100000;
    if (sftpWidth < 220) sftpWidth = 220;
    if (sftpWidth > 700) sftpWidth = 700;
    if (fontName.empty()) fontName = L"Consolas";
    if (defaultBackspace != 0 && defaultBackspace != 1) defaultBackspace = 0;
    if (language != 0 && language != 1) language = 1;
    if (themeName.empty()) themeName = L"Kuba Dark";
    if (configVersion < 2) {
        copyOnSelect = true;
        rightClickPaste = true;
        configVersion = 2;
    }
    if (logMaxMB < 1) logMaxMB = 1;
    if (logMaxMB > 1024) logMaxMB = 1024;

    sessions.clear();
    for (auto& kvp : tempSessions) {
        SessionConfig sc;
        auto& kv = kvp.second.kv;
        auto get = [&](const char* k) -> std::wstring {
            auto it = kv.find(k);
            return it == kv.end() ? L"" : it->second;
        };
        sc.name = get("name");
        sc.host = get("host");
        sc.username = get("user");
        sc.port = atoi(WideToUtf8(get("port")).c_str());
        if (sc.port <= 0 || sc.port > 65535) sc.port = 22;
        sc.password = DecryptPassword(get("password"));
        sc.keyfile = get("keyfile");
        sc.passphrase = DecryptPassword(get("passphrase"));
        sc.backspace = atoi(WideToUtf8(get("backspace")).c_str());
        if (sc.backspace != 0 && sc.backspace != 1) sc.backspace = defaultBackspace;
        sc.showSftp = get("showsftp") != L"0";
        sc.useAgent = get("useagent") == L"1";
        sc.logSession = get("logsession") == L"1";
        sc.saveSecrets = get("savesecrets") != L"0";
        sc.proxyType = atoi(WideToUtf8(get("proxytype")).c_str());
        if (sc.proxyType < 0 || sc.proxyType > 2) sc.proxyType = 0;
        sc.proxyHost = get("proxyhost");
        sc.proxyPort = atoi(WideToUtf8(get("proxyport")).c_str());
        if (sc.proxyPort < 0 || sc.proxyPort > 65535) sc.proxyPort = 0;
        sc.proxyUser = get("proxyuser");
        sc.proxyPass = DecryptPassword(get("proxypass"));
        sc.useJump = get("usejump") == L"1";
        sc.jumpHost = get("jumphost");
        sc.jumpPort = atoi(WideToUtf8(get("jumpport")).c_str());
        if (sc.jumpPort <= 0 || sc.jumpPort > 65535) sc.jumpPort = 22;
        sc.jumpUser = get("jumpuser");
        sc.jumpAuth = atoi(WideToUtf8(get("jumpauth")).c_str());
        if (sc.jumpAuth < 0 || sc.jumpAuth > 2) sc.jumpAuth = 0;
        sc.jumpPassword = DecryptPassword(get("jumppass"));
        sc.jumpKeyfile = get("jumpkeyfile");
        sc.jumpPassphrase = DecryptPassword(get("jumppassphrase"));
        if (!sc.host.empty()) sessions.push_back(sc);
    }
}

void AppConfig::save() {
    std::wstring path = ConfigFilePath();
    std::string text;
    auto addLine = [&](const std::wstring& s) { text += WideToUtf8(s) + "\n"; };

    addLine(L"# KubaTerm configuration v1");
    addLine(L"[General]");
    addLine(L"FontName=" + Utf8ToWide(EncodeVal(fontName)));
    addLine(L"FontHeight=" + std::to_wstring(fontHeight));
    addLine(L"Scrollback=" + std::to_wstring(scrollback));
    addLine(L"DefaultBackspace=" + std::to_wstring(defaultBackspace));
    addLine(L"AutoSftp=" + std::to_wstring(autoSftp ? 1 : 0));
    addLine(L"CopyOnSelect=" + std::to_wstring(copyOnSelect ? 1 : 0));
    addLine(L"ConfirmClose=" + std::to_wstring(confirmClose ? 1 : 0));
    addLine(L"RightClickPaste=" + std::to_wstring(rightClickPaste ? 1 : 0));
    addLine(L"SftpWidth=" + std::to_wstring(sftpWidth));
    addLine(L"ThemeName=" + Utf8ToWide(EncodeVal(themeName)));
    addLine(L"Language=" + std::to_wstring(language));
    addLine(L"AutoLogSessions=" + std::wstring(autoLogSessions ? L"1" : L"0"));
    addLine(L"LogFolder=" + Utf8ToWide(EncodeVal(logFolder)));
    addLine(L"LogMaxMB=" + std::to_wstring(logMaxMB));
    addLine(L"ConfirmMultiLinePaste=" + std::wstring(confirmMultiLinePaste ? L"1" : L"0"));
    addLine(L"ExternalEditor=" + Utf8ToWide(EncodeVal(externalEditor)));
    addLine(L"ConfigVersion=" + std::to_wstring(configVersion));

    addLine(L"");
    addLine(L"[KnownHosts]");
    int idx = 0;
    for (auto& kv : knownHosts) {
        std::wstring key = std::to_wstring(idx);
        addLine(key + L".host=" + Utf8ToWide(EncodeVal(kv.first)));
        addLine(key + L".fp=" + Utf8ToWide(EncodeVal(kv.second)));
        ++idx;
    }

    idx = 0;
    for (auto& s : sessions) {
        addLine(L"");
        addLine(L"[Session." + std::to_wstring(idx) + L"]");
        addLine(L"name=" + Utf8ToWide(EncodeVal(s.name)));
        addLine(L"host=" + Utf8ToWide(EncodeVal(s.host)));
        addLine(L"port=" + std::to_wstring(s.port));
        addLine(L"user=" + Utf8ToWide(EncodeVal(s.username)));
        addLine(L"password=" + Utf8ToWide(EncodeVal(s.saveSecrets ? EncryptPassword(s.password) : L"")));
        addLine(L"keyfile=" + Utf8ToWide(EncodeVal(s.keyfile)));
        addLine(L"passphrase=" + Utf8ToWide(EncodeVal(s.saveSecrets ? EncryptPassword(s.passphrase) : L"")));
        addLine(L"backspace=" + std::to_wstring(s.backspace));
        addLine(L"showsftp=" + std::wstring(s.showSftp ? L"1" : L"0"));
        addLine(L"useagent=" + std::wstring(s.useAgent ? L"1" : L"0"));
        addLine(L"logsession=" + std::wstring(s.logSession ? L"1" : L"0"));
        addLine(L"savesecrets=" + std::wstring(s.saveSecrets ? L"1" : L"0"));
        addLine(L"proxytype=" + std::to_wstring(s.proxyType));
        addLine(L"proxyhost=" + Utf8ToWide(EncodeVal(s.proxyHost)));
        addLine(L"proxyport=" + std::to_wstring(s.proxyPort));
        addLine(L"proxyuser=" + Utf8ToWide(EncodeVal(s.proxyUser)));
        addLine(L"proxypass=" + Utf8ToWide(EncodeVal(s.saveSecrets ? EncryptPassword(s.proxyPass) : L"")));
        addLine(L"usejump=" + std::wstring(s.useJump ? L"1" : L"0"));
        addLine(L"jumphost=" + Utf8ToWide(EncodeVal(s.jumpHost)));
        addLine(L"jumpport=" + std::to_wstring(s.jumpPort));
        addLine(L"jumpuser=" + Utf8ToWide(EncodeVal(s.jumpUser)));
        addLine(L"jumpauth=" + std::to_wstring(s.jumpAuth));
        addLine(L"jumppass=" + Utf8ToWide(EncodeVal(s.saveSecrets ? EncryptPassword(s.jumpPassword) : L"")));
        addLine(L"jumpkeyfile=" + Utf8ToWide(EncodeVal(s.jumpKeyfile)));
        addLine(L"jumppassphrase=" + Utf8ToWide(EncodeVal(s.saveSecrets ? EncryptPassword(s.jumpPassphrase) : L"")));
        ++idx;
    }

    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(h, text.data(), (DWORD)text.size(), &written, nullptr);
        CloseHandle(h);
    }
}
