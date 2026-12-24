#include "config.h"
#include <fstream>
#include <sstream>
#include <dpapi.h>
#include <bcrypt.h>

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

// ===========================================================================
// Portable master-password encryption (AES-256-CBC + HMAC-SHA256, PBKDF2)
// ===========================================================================
static bool gPortableSecrets = false;
static bool gMasterUnlocked = false;
static std::vector<uint8_t> gPortableKey;  // 64 bytes: 32 AES + 32 HMAC
static std::vector<uint8_t> gPortableSalt; // 16 bytes
static std::function<bool(std::wstring&)> gMasterPrompt;

void AppConfig::SetMasterPrompt(std::function<bool(std::wstring&)> cb) {
    gMasterPrompt = std::move(cb);
}

bool AppConfig::hasPortableMasterUnlocked() {
    return gPortableSecrets && gMasterUnlocked;
}

static bool DeriveKeysForPassword(const std::wstring& password, const std::vector<uint8_t>& salt,
                                  std::vector<uint8_t>& keys) {
    std::string pw = WideToUtf8(password);
    keys.assign(64, 0);
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                   BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) return false;
    NTSTATUS st = BCryptDeriveKeyPBKDF2(alg, (PUCHAR)pw.data(), (ULONG)pw.size(),
                                        (PUCHAR)salt.data(), (ULONG)salt.size(),
                                        100000, keys.data(), (ULONG)keys.size(), 0);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (st < 0) {
        keys.clear();
        return false;
    }
    return true;
}

static bool AesCbcCrypt(bool encrypt, const std::vector<uint8_t>& key, const uint8_t iv[16],
                        const uint8_t* in, size_t inLen, std::vector<uint8_t>& out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return false;
    bool ok = false;
    BCRYPT_KEY_HANDLE hkey = nullptr;
    std::vector<uint8_t> keyObj;
    do {
        if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                              (ULONG)sizeof(BCRYPT_CHAIN_MODE_CBC), 0) < 0) break;
        DWORD objLen = 0, got = 0;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &got, 0) < 0) break;
        keyObj.resize(objLen);
        if (BCryptGenerateSymmetricKey(alg, &hkey, keyObj.data(), (ULONG)keyObj.size(),
                                       (PUCHAR)key.data(), (ULONG)key.size(), 0) < 0) break;
        uint8_t ivCopy[16];
        memcpy(ivCopy, iv, 16);
        ULONG outLen = 0;
        ULONG flags = encrypt ? BCRYPT_BLOCK_PADDING : 0;
        if (BCryptEncrypt(hkey, (PUCHAR)in, (ULONG)inLen, nullptr, ivCopy, 16, nullptr, 0, &outLen, flags) < 0) break;
        out.resize(outLen);
        memcpy(ivCopy, iv, 16);
        if (BCryptEncrypt(hkey, (PUCHAR)in, (ULONG)inLen, nullptr, ivCopy, 16,
                          out.data(), (ULONG)out.size(), &outLen, flags) < 0) break;
        out.resize(outLen);
        ok = true;
    } while (false);
    if (hkey) BCryptDestroyKey(hkey);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static bool AesCbcDecrypt(const std::vector<uint8_t>& key, const uint8_t iv[16],
                          const uint8_t* in, size_t inLen, std::vector<uint8_t>& out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) return false;
    bool ok = false;
    BCRYPT_KEY_HANDLE hkey = nullptr;
    std::vector<uint8_t> keyObj;
    do {
        if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                              (ULONG)sizeof(BCRYPT_CHAIN_MODE_CBC), 0) < 0) break;
        DWORD objLen = 0, got = 0;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &got, 0) < 0) break;
        keyObj.resize(objLen);
        if (BCryptGenerateSymmetricKey(alg, &hkey, keyObj.data(), (ULONG)keyObj.size(),
                                       (PUCHAR)key.data(), (ULONG)key.size(), 0) < 0) break;
        uint8_t ivCopy[16];
        memcpy(ivCopy, iv, 16);
        ULONG outLen = 0;
        if (BCryptDecrypt(hkey, (PUCHAR)in, (ULONG)inLen, nullptr, ivCopy, 16, nullptr, 0,
                          &outLen, BCRYPT_BLOCK_PADDING) < 0) break;
        out.resize(outLen);
        memcpy(ivCopy, iv, 16);
        if (BCryptDecrypt(hkey, (PUCHAR)in, (ULONG)inLen, nullptr, ivCopy, 16,
                          out.data(), (ULONG)out.size(), &outLen, BCRYPT_BLOCK_PADDING) < 0) break;
        out.resize(outLen);
        ok = true;
    } while (false);
    if (hkey) BCryptDestroyKey(hkey);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static bool HmacSha256(const std::vector<uint8_t>& key, const uint8_t* data, size_t len, uint8_t mac[32]) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                   BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) return false;
    BCRYPT_HASH_HANDLE hh = nullptr;
    bool ok = false;
    do {
        if (BCryptCreateHash(alg, &hh, nullptr, 0, (PUCHAR)key.data(), (ULONG)key.size(), 0) < 0) break;
        if (BCryptHashData(hh, (PUCHAR)data, (ULONG)len, 0) < 0) break;
        if (BCryptFinishHash(hh, mac, 32, 0) < 0) break;
        ok = true;
    } while (false);
    if (hh) BCryptDestroyHash(hh);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static std::wstring PortableEncryptWithKey(const std::wstring& plain, const std::vector<uint8_t>& keys) {
    if (plain.empty() || keys.size() < 64) return L"";
    std::string bytes = WideToUtf8(plain);
    std::vector<uint8_t> aesKey(keys.begin(), keys.begin() + 32);
    std::vector<uint8_t> hmacKey(keys.begin() + 32, keys.begin() + 64);
    uint8_t iv[16];
    if (BCryptGenRandom(nullptr, iv, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return L"";
    std::vector<uint8_t> cipher;
    if (!AesCbcCrypt(true, aesKey, iv, (const uint8_t*)bytes.data(), bytes.size(), cipher)) return L"";
    std::vector<uint8_t> packet;
    packet.insert(packet.end(), iv, iv + 16);
    packet.insert(packet.end(), cipher.begin(), cipher.end());
    uint8_t mac[32];
    if (!HmacSha256(hmacKey, packet.data(), packet.size(), mac)) return L"";
    packet.insert(packet.end(), mac, mac + 32);
    return L"MP1:" + Utf8ToWide(HexEncode(packet.data(), packet.size()));
}

static std::wstring PortableDecryptWithKey(const std::wstring& enc, const std::vector<uint8_t>& keys) {
    if (enc.rfind(L"MP1:", 0) != 0 || keys.size() < 64) return L"";
    std::string hex = WideToUtf8(enc.substr(4));
    std::vector<uint8_t> packet;
    if (!HexDecode(hex, packet) || packet.size() < 16 + 16 + 32) return L"";
    size_t cipherLen = packet.size() - 16 - 32;
    if (cipherLen == 0 || (cipherLen % 16) != 0) return L"";
    const uint8_t* iv = packet.data();
    const uint8_t* cipher = packet.data() + 16;
    const uint8_t* mac = packet.data() + 16 + cipherLen;
    std::vector<uint8_t> hmacKey(keys.begin() + 32, keys.begin() + 64);
    uint8_t calc[32];
    if (!HmacSha256(hmacKey, packet.data(), 16 + cipherLen, calc)) return L"";
    unsigned diff = 0;
    for (int i = 0; i < 32; ++i) diff |= (unsigned)(mac[i] ^ calc[i]);
    if (diff != 0) return L"";
    std::vector<uint8_t> aesKey(keys.begin(), keys.begin() + 32);
    std::vector<uint8_t> plain;
    if (!AesCbcDecrypt(aesKey, iv, cipher, cipherLen, plain)) return L"";
    return Utf8ToWide(std::string((const char*)plain.data(), plain.size()));
}

static bool VerifyMasterCheck(const std::wstring& check, const std::vector<uint8_t>& keys) {
    return PortableDecryptWithKey(check, keys) == L"KubaTermMasterCheck_v1";
}

std::wstring AppConfig::EncryptPassword(const std::wstring& plain) {
    if (plain.empty()) return L"";
    if (gPortableSecrets && gMasterUnlocked) {
        std::wstring out = PortableEncryptWithKey(plain, gPortableKey);
        if (!out.empty()) return out;
    }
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
    if (enc.rfind(L"MP1:", 0) == 0) {
        if (!gPortableSecrets || !gMasterUnlocked) return L"";
        return PortableDecryptWithKey(enc, gPortableKey);
    }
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

bool AppConfig::enablePortableSecrets(const std::wstring& master) {
    if (master.empty()) return false;
    std::vector<uint8_t> salt(16, 0);
    if (BCryptGenRandom(nullptr, salt.data(), (ULONG)salt.size(), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        return false;
    std::vector<uint8_t> keys;
    if (!DeriveKeysForPassword(master, salt, keys)) return false;
    std::wstring check = PortableEncryptWithKey(L"KubaTermMasterCheck_v1", keys);
    if (check.empty()) return false;
    gPortableSecrets = true;
    gMasterUnlocked = true;
    gPortableKey = keys;
    gPortableSalt = salt;
    portableSecrets = true;
    secretSalt = Utf8ToWide(HexEncode(salt.data(), salt.size()));
    masterCheck = check;
    return true;
}

void AppConfig::disablePortableSecrets() {
    gPortableSecrets = false;
    gMasterUnlocked = false;
    gPortableKey.clear();
    gPortableSalt.clear();
    portableSecrets = false;
    secretSalt.clear();
    masterCheck.clear();
}

std::vector<HighlightRule> AppConfig::DefaultHighlightRules() {
    std::vector<HighlightRule> rules;
    auto add = [&](const wchar_t* pat, uint32_t fg, uint32_t bg, bool hasBg, bool underline = false) {
        HighlightRule r;
        r.pattern = pat;
        r.fg = fg;
        r.bg = bg;
        r.hasBg = hasBg;
        r.underline = underline;
        rules.push_back(r);
    };
    add(L"\\b(error|errors|failed|failure|fatal|denied|refused|panic|exception)\\b", 0xFF6060, 0x3A1515, true);
    add(L"\\b(warn|warning|warnings|caution|deprecated)\\b", 0xFFC857, 0, false);
    add(L"\\b(success|succeeded|successful|ok|passed|enabled|active)\\b", 0x45E08A, 0, false);
    add(L"\\b(info|notice|information|debug)\\b", 0x6FC3FF, 0, false);
    add(L"\\b(?:\\d{1,3}\\.){3}\\d{1,3}\\b", 0xD58CFF, 0, false);
    add(L"https?://[^\\s]+", 0x6FB7FF, 0, false, true);
    return rules;
}

static bool ParseColorText(const std::wstring& text, uint32_t& out) {
    std::wstring t = TrimW(text);
    if (!t.empty() && t[0] == L'#') t = t.substr(1);
    if (t.size() != 6) return false;
    uint32_t v = 0;
    for (wchar_t c : t) {
        int d = -1;
        if (c >= L'0' && c <= L'9') d = c - L'0';
        else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
        if (d < 0) return false;
        v = (v << 4) | (uint32_t)d;
    }
    out = v;
    return true;
}

bool AppConfig::load() {
    gPortableSecrets = false;
    gMasterUnlocked = false;
    gPortableKey.clear();
    gPortableSalt.clear();
    portableSecrets = false;
    secretSalt.clear();
    masterCheck.clear();
    openWith.clear();
    highlightRules.clear();
    highlightEnabled = true;
    highlightSyntax = L"standard";

    std::wstring path = ConfigFilePath();
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        highlightRules.clear();
        highlightSyntax = L"standard";
        configVersion = 4;
        save();
        return true;
    }

    std::string section;
    std::vector<std::pair<std::wstring, std::wstring>> knownEntries;
    std::map<int, std::map<std::string, std::wstring>> tempRules;
    bool hasHighlightSection = false;
    int ruleCount = -1;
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
            else if (key == "SftpQueueVisible") sftpQueueVisible = atoi(val.c_str()) != 0;
            else if (key == "ThemeName") themeName = DecodeVal(val);
            else if (key == "Language") language = atoi(val.c_str());
            else if (key == "AutoLogSessions") autoLogSessions = atoi(val.c_str()) != 0;
            else if (key == "LogFolder") logFolder = DecodeVal(val);
            else if (key == "LogMaxMB") logMaxMB = atoi(val.c_str());
            else if (key == "ConfirmMultiLinePaste") confirmMultiLinePaste = atoi(val.c_str()) != 0;
            else if (key == "ExternalEditor") externalEditor = DecodeVal(val);
            else if (key == "PortableSecrets") portableSecrets = atoi(val.c_str()) != 0;
            else if (key == "SecretSalt") secretSalt = DecodeVal(val);
            else if (key == "MasterCheck") masterCheck = DecodeVal(val);
            else if (key == "ConfigVersion") configVersion = atoi(val.c_str());
        } else if (section == "KnownHosts") {
            size_t dot = key.find('.');
            if (dot != std::string::npos) {
                int idx = atoi(key.substr(0, dot).c_str());
                std::string field = key.substr(dot + 1);
                if (knownEntries.size() <= (size_t)idx) knownEntries.resize((size_t)idx + 1);
                if (field == "host") knownEntries[(size_t)idx].first = DecodeVal(val);
                else if (field == "fp") knownEntries[(size_t)idx].second = DecodeVal(val);
            }
        } else if (section == "OpenWith") {
            openWith[DecodeVal(key)] = DecodeVal(val);
        } else if (section == "HighlightRules") {
            hasHighlightSection = true;
            if (key == "Enabled") highlightEnabled = atoi(val.c_str()) != 0;
            else if (key == "Syntax") highlightSyntax = DecodeVal(val);
            else if (key == "Count") ruleCount = atoi(val.c_str());
            else {
                size_t dot = key.find('.');
                if (dot != std::string::npos) {
                    int idx = atoi(key.substr(0, dot).c_str());
                    std::string field = key.substr(dot + 1);
                    tempRules[idx][field] = DecodeVal(val);
                }
            }
        } else if (section.rfind("Session.", 0) == 0) {
            int idx = atoi(section.c_str() + 8);
            tempSessions[idx].kv[key] = DecodeVal(val);
        }
    }

    for (auto& e : knownEntries) {
        if (!e.first.empty() && !e.second.empty()) knownHosts[e.first] = e.second;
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

    for (int i = 0; i < (ruleCount < 0 ? 0 : ruleCount); ++i) {
        auto it = tempRules.find(i);
        if (it == tempRules.end()) continue;
        auto& kv = it->second;
        HighlightRule r;
        auto get = [&](const char* k) -> std::wstring {
            auto f = kv.find(k);
            return f == kv.end() ? L"" : f->second;
        };
        r.pattern = get("Pattern");
        if (r.pattern.empty()) continue;
        uint32_t col = 0;
        if (ParseColorText(get("FG"), col)) r.fg = col;
        if (ParseColorText(get("BG"), col)) { r.bg = col; r.hasBg = true; }
        r.caseSensitive = get("CaseSensitive") == L"1";
        r.underline = get("Underline") == L"1";
        highlightRules.push_back(std::move(r));
    }
    if (!hasHighlightSection || ruleCount < 0) {
        highlightRules.clear();
        if (highlightSyntax.empty()) highlightSyntax = L"standard";
    }

    if (portableSecrets) {
        std::vector<uint8_t> salt;
        if (!HexDecode(WideToUtf8(secretSalt), salt) || salt.size() < 8 || masterCheck.empty()) {
            portableSecrets = false;
            secretSalt.clear();
            masterCheck.clear();
        } else {
            bool unlocked = false;
            for (;;) {
                std::wstring master;
                if (!gMasterPrompt || !gMasterPrompt(master)) {
                    return false;
                }
                std::vector<uint8_t> keys;
                if (DeriveKeysForPassword(master, salt, keys) && VerifyMasterCheck(masterCheck, keys)) {
                    gPortableSecrets = true;
                    gMasterUnlocked = true;
                    gPortableKey = keys;
                    gPortableSalt = salt;
                    unlocked = true;
                    break;
                }
                MessageBoxW(nullptr, Tr(L"主密码不正确，请重试。", L"Incorrect master password, please try again."),
                            L"KubaTerm", MB_OK | MB_ICONWARNING);
            }
            if (!unlocked) return false;
        }
    }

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
    return true;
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
    addLine(L"SftpQueueVisible=" + std::to_wstring(sftpQueueVisible ? 1 : 0));
    addLine(L"ThemeName=" + Utf8ToWide(EncodeVal(themeName)));
    addLine(L"Language=" + std::to_wstring(language));
    addLine(L"AutoLogSessions=" + std::wstring(autoLogSessions ? L"1" : L"0"));
    addLine(L"LogFolder=" + Utf8ToWide(EncodeVal(logFolder)));
    addLine(L"LogMaxMB=" + std::to_wstring(logMaxMB));
    addLine(L"ConfirmMultiLinePaste=" + std::wstring(confirmMultiLinePaste ? L"1" : L"0"));
    addLine(L"ExternalEditor=" + Utf8ToWide(EncodeVal(externalEditor)));
    addLine(L"PortableSecrets=" + std::wstring(portableSecrets ? L"1" : L"0"));
    addLine(L"SecretSalt=" + Utf8ToWide(EncodeVal(secretSalt)));
    addLine(L"MasterCheck=" + Utf8ToWide(EncodeVal(masterCheck)));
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

    addLine(L"");
    addLine(L"[OpenWith]");
    for (auto& kv : openWith) {
        addLine(Utf8ToWide(EncodeVal(kv.first)) + L"=" + Utf8ToWide(EncodeVal(kv.second)));
    }

    addLine(L"");
    addLine(L"[HighlightRules]");
    addLine(L"Enabled=" + std::wstring(highlightEnabled ? L"1" : L"0"));
    addLine(L"Syntax=" + Utf8ToWide(EncodeVal(highlightSyntax)));
    addLine(L"Count=" + std::to_wstring(highlightRules.size()));
    for (size_t i = 0; i < highlightRules.size(); ++i) {
        const auto& r = highlightRules[i];
        std::wstring p = std::to_wstring(i) + L".";
        addLine(p + L"Pattern=" + Utf8ToWide(EncodeVal(r.pattern)));
        wchar_t buf[16];
        swprintf(buf, 16, L"%06X", r.fg & 0xFFFFFF);
        addLine(p + L"FG=" + buf);
        if (r.hasBg) {
            swprintf(buf, 16, L"%06X", r.bg & 0xFFFFFF);
            addLine(p + L"BG=" + buf);
        }
        addLine(p + L"CaseSensitive=" + std::wstring(r.caseSensitive ? L"1" : L"0"));
        addLine(p + L"Underline=" + std::wstring(r.underline ? L"1" : L"0"));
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
