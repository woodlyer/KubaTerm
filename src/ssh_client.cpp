#include "ssh_client.h"
#include <shlobj.h>
#include <cstdlib>
#include <cstring>

void InitNetwork() {
    static bool done = false;
    if (done) return;
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);
    libssh2_init(0);
    done = true;
}

static void ResolveKeyPair(const std::wstring& keyfileW, std::string& privOut, std::string& pubOut) {
    if (keyfileW.empty()) return;
    std::wstring priv = keyfileW;
    std::wstring pub = priv + L".pub";
    if (priv.size() > 4 && ToLowerW(priv.substr(priv.size() - 4)) == L".pub") {
        std::wstring cand = priv.substr(0, priv.size() - 4);
        if (GetFileAttributesW(cand.c_str()) != INVALID_FILE_ATTRIBUTES) {
            priv = cand;
            pub = cand + L".pub";
        }
    }
    if (GetFileAttributesW(pub.c_str()) == INVALID_FILE_ATTRIBUTES) {
        pub = priv;
    }
    privOut = WideToUtf8(priv);
    pubOut = WideToUtf8(pub);
}

SshParams BuildSshParams(const SessionConfig& cfg, int cols, int rows, const AppConfig& app) {
    SshParams p;
    p.host = WideToUtf8(cfg.host);
    p.port = cfg.port;
    p.user = WideToUtf8(cfg.username);
    p.password = WideToUtf8(cfg.password);
    p.term = "xterm-256color";
    p.cols = cols;
    p.rows = rows;
    p.hostKeyId = AppConfig::HostKeyId(cfg.host, cfg.port);
    p.knownFp = ToLowerA(WideToUtf8(app.findKnownHost(cfg.host, cfg.port)));
    p.useAgent = cfg.useAgent;

    if (!cfg.keyfile.empty() && !cfg.useAgent) {
        ResolveKeyPair(cfg.keyfile, p.keyfile, p.keypub);
        p.passphrase = WideToUtf8(cfg.passphrase);
    }

    p.proxyType = cfg.proxyType;
    p.proxyHost = WideToUtf8(cfg.proxyHost);
    p.proxyPort = cfg.proxyPort;
    p.proxyUser = WideToUtf8(cfg.proxyUser);
    p.proxyPass = WideToUtf8(cfg.proxyPass);

    p.useJump = cfg.useJump && !cfg.jumpHost.empty();
    if (p.useJump) {
        p.jumpHost = WideToUtf8(cfg.jumpHost);
        p.jumpPort = cfg.jumpPort > 0 ? cfg.jumpPort : 22;
        p.jumpUser = WideToUtf8(cfg.jumpUser);
        p.jumpPassword = WideToUtf8(cfg.jumpPassword);
        p.jumpUseAgent = (cfg.jumpAuth == 2);
        if (cfg.jumpAuth == 1 && !cfg.jumpKeyfile.empty()) {
            ResolveKeyPair(cfg.jumpKeyfile, p.jumpKeyfile, p.jumpKeypub);
            p.jumpPassphrase = WideToUtf8(cfg.jumpPassphrase);
        }
        p.jumpHostKeyId = AppConfig::HostKeyId(cfg.jumpHost, p.jumpPort);
        p.jumpKnownFp = ToLowerA(WideToUtf8(app.findKnownHost(cfg.jumpHost, p.jumpPort)));
    }
    return p;
}

void PostShellState(HWND hwnd, int sid, int state, const std::string& message) {
    if (!hwnd) return;
    auto* m = new ShellStateMsg{sid, state, message};
    if (!PostMessageW(hwnd, WM_APP_SHELL_STATE, 0, (LPARAM)m)) delete m;
}

void PostShellData(HWND hwnd, int sid, const std::string& data) {
    if (!hwnd || data.empty()) return;
    auto* m = new ShellDataMsg{sid, data};
    if (!PostMessageW(hwnd, WM_APP_SHELL_DATA, 0, (LPARAM)m)) delete m;
}

static SOCKET TcpConnect(const std::string& host, int port, int timeoutMs, std::string& err) {
    char portStr[16];
    sprintf(portStr, "%d", port);
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    int rc = getaddrinfo(host.c_str(), portStr, &hints, &res);
    if (rc != 0 || !res) {
        err = "Cannot resolve host '" + host + "': " + FormatLastError((unsigned long)rc);
        return INVALID_SOCKET;
    }
    SOCKET result = INVALID_SOCKET;
    std::string lastErr = "Connection failed";
    for (addrinfo* ai = res; ai; ai = ai->ai_next) {
        SOCKET s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == INVALID_SOCKET) {
            lastErr = "socket() failed" + FormatLastError(WSAGetLastError());
            continue;
        }
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        int cr = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
        bool ok = false;
        if (cr == 0) {
            ok = true;
        } else if (WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS) {
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(s, &wfds);
            timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
            int sel = select(0, nullptr, &wfds, nullptr, &tv);
            if (sel > 0) {
                int soErr = 0;
                int len = sizeof(soErr);
                getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&soErr, &len);
                if (soErr == 0) ok = true;
                else lastErr = "connect failed" + FormatLastError((unsigned long)soErr);
            } else if (sel == 0) {
                lastErr = "Connection timed out";
            } else {
                lastErr = "select() failed" + FormatLastError(WSAGetLastError());
            }
        } else {
            lastErr = "connect failed" + FormatLastError(WSAGetLastError());
        }
        if (ok) {
            nb = 0;
            ioctlsocket(s, FIONBIO, &nb);
            DWORD tvMs = 15000;
            setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&tvMs, sizeof(tvMs));
            setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char*)&tvMs, sizeof(tvMs));
            int nodelay = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&nodelay, sizeof(nodelay));
            result = s;
            break;
        }
        closesocket(s);
    }
    freeaddrinfo(res);
    if (result == INVALID_SOCKET) err = lastErr;
    return result;
}

static bool SendAllRaw(SOCKET s, const char* data, int len, std::string& err) {
    int off = 0;
    while (off < len) {
        int n = send(s, data + off, len - off, 0);
        if (n <= 0) {
            err = "send failed" + FormatLastError(WSAGetLastError());
            return false;
        }
        off += n;
    }
    return true;
}

static bool RecvExactRaw(SOCKET s, char* buf, int len, std::string& err) {
    int off = 0;
    while (off < len) {
        int n = recv(s, buf + off, len - off, 0);
        if (n <= 0) {
            err = (n == 0) ? "connection closed by proxy" : ("recv failed" + FormatLastError(WSAGetLastError()));
            return false;
        }
        off += n;
    }
    return true;
}

static SOCKET Socks5ProxyConnect(const SshParams& p, const std::string& destHost, int destPort, std::string& err) {
    std::string perr;
    SOCKET s = TcpConnect(p.proxyHost, p.proxyPort, 15000, perr);
    if (s == INVALID_SOCKET) {
        err = "SOCKS5 proxy " + p.proxyHost + ":" + std::to_string(p.proxyPort) + " - " + perr;
        return INVALID_SOCKET;
    }
    auto fail = [&](const std::string& msg) -> SOCKET {
        closesocket(s);
        err = "SOCKS5 proxy: " + msg;
        return INVALID_SOCKET;
    };
    bool hasAuth = !p.proxyUser.empty() || !p.proxyPass.empty();
    unsigned char hello[4];
    int hlen;
    if (hasAuth) {
        hello[0] = 5; hello[1] = 2; hello[2] = 0; hello[3] = 2; hlen = 4;
    } else {
        hello[0] = 5; hello[1] = 1; hello[2] = 0; hlen = 3;
    }
    if (!SendAllRaw(s, (const char*)hello, hlen, perr)) return fail(perr);
    unsigned char resp[2];
    if (!RecvExactRaw(s, (char*)resp, 1, perr)) return fail(perr);
    if (resp[0] != 5) return fail("invalid protocol version");
    if (!RecvExactRaw(s, (char*)&resp[1], 1, perr)) return fail(perr);
    if (resp[1] == 0xFF) return fail("no acceptable authentication method");
    if (resp[1] == 2) {
        if (p.proxyUser.size() > 255 || p.proxyPass.size() > 255) return fail("username or password is too long");
        std::string auth;
        auth.push_back((char)1);
        auth.push_back((char)p.proxyUser.size());
        auth += p.proxyUser;
        auth.push_back((char)p.proxyPass.size());
        auth += p.proxyPass;
        if (!SendAllRaw(s, auth.data(), (int)auth.size(), perr)) return fail(perr);
        unsigned char ar[2];
        if (!RecvExactRaw(s, (char*)ar, 2, perr)) return fail(perr);
        if (ar[0] != 1 || ar[1] != 0) return fail("username/password authentication failed");
    } else if (resp[1] != 0) {
        return fail("unsupported authentication method");
    }

    std::string req;
    req.push_back((char)5);
    req.push_back((char)1);
    req.push_back((char)0);
    in_addr a4{};
    in6_addr a6{};
    if (inet_pton(AF_INET, destHost.c_str(), &a4) == 1) {
        req.push_back((char)1);
        req.append((const char*)&a4, 4);
    } else if (inet_pton(AF_INET6, destHost.c_str(), &a6) == 1) {
        req.push_back((char)4);
        req.append((const char*)&a6, 16);
    } else {
        if (destHost.size() > 255) return fail("destination host name is too long");
        req.push_back((char)3);
        req.push_back((char)destHost.size());
        req += destHost;
    }
    req.push_back((char)((destPort >> 8) & 0xFF));
    req.push_back((char)(destPort & 0xFF));
    if (!SendAllRaw(s, req.data(), (int)req.size(), perr)) return fail(perr);
    unsigned char reply[4];
    if (!RecvExactRaw(s, (char*)reply, 4, perr)) return fail(perr);
    if (reply[0] != 5) return fail("invalid reply version");
    if (reply[1] != 0) {
        static const char* reasons[] = {
            "succeeded", "general SOCKS server failure", "not allowed by ruleset",
            "network unreachable", "host unreachable", "connection refused",
            "TTL expired", "command not supported", "address type not supported"
        };
        int code = reply[1];
        const char* r = (code >= 0 && code <= 8) ? reasons[code] : "unknown error";
        return fail("connect failed: " + std::string(r));
    }
    int skip = 0;
    if (reply[3] == 1) skip = 4 + 2;
    else if (reply[3] == 3) {
        unsigned char l = 0;
        if (!RecvExactRaw(s, (char*)&l, 1, perr)) return fail(perr);
        skip = (int)l + 2;
    } else if (reply[3] == 4) skip = 16 + 2;
    else return fail("invalid address type in reply");
    if (skip > 0) {
        std::string discard((size_t)skip, '\0');
        if (!RecvExactRaw(s, discard.data(), skip, perr)) return fail(perr);
    }
    return s;
}

static SOCKET HttpProxyConnect(const SshParams& p, const std::string& destHost, int destPort, std::string& err) {
    std::string perr;
    SOCKET s = TcpConnect(p.proxyHost, p.proxyPort, 15000, perr);
    if (s == INVALID_SOCKET) {
        err = "HTTP proxy " + p.proxyHost + ":" + std::to_string(p.proxyPort) + " - " + perr;
        return INVALID_SOCKET;
    }
    auto fail = [&](const std::string& msg) -> SOCKET {
        closesocket(s);
        err = "HTTP proxy: " + msg;
        return INVALID_SOCKET;
    };
    std::string authority = destHost;
    if (authority.find(':') != std::string::npos && authority[0] != '[') authority = "[" + authority + "]";
    authority += ":" + std::to_string(destPort);
    std::string req = "CONNECT " + authority + " HTTP/1.1\r\nHost: " + authority +
                      "\r\nProxy-Connection: keep-alive\r\nUser-Agent: KubaTerm\r\n";
    if (!p.proxyUser.empty() || !p.proxyPass.empty()) {
        req += "Proxy-Authorization: Basic " + Base64Encode(p.proxyUser + ":" + p.proxyPass) + "\r\n";
    }
    req += "\r\n";
    if (!SendAllRaw(s, req.data(), (int)req.size(), perr)) return fail(perr);
    std::string header;
    char ch = 0;
    while (header.size() < 16384) {
        int n = recv(s, &ch, 1, 0);
        if (n <= 0) return fail(n == 0 ? "connection closed" : ("recv failed" + FormatLastError(WSAGetLastError())));
        header.push_back(ch);
        if (header.size() >= 4 && header.compare(header.size() - 4, 4, "\r\n\r\n") == 0) break;
    }
    if (header.size() < 12) return fail("invalid response");
    size_t lineEnd = header.find("\r\n");
    std::string statusLine = header.substr(0, lineEnd == std::string::npos ? header.size() : lineEnd);
    int code = 0;
    if (statusLine.rfind("HTTP/", 0) == 0) {
        size_t sp = statusLine.find(' ');
        if (sp != std::string::npos) code = atoi(statusLine.c_str() + sp + 1);
    }
    if (code < 200 || code >= 300) {
        return fail("CONNECT failed: " + statusLine);
    }
    return s;
}

static SOCKET ConnectThroughProxy(const SshParams& p, const std::string& destHost, int destPort, std::string& err) {
    if (p.proxyType == 1) return Socks5ProxyConnect(p, destHost, destPort, err);
    if (p.proxyType == 2) return HttpProxyConnect(p, destHost, destPort, err);
    return TcpConnect(destHost, destPort, 15000, err);
}

void KbdIntCallback(const char* name, int name_len, const char* instruction, int instruction_len,
                   int num_prompts, const LIBSSH2_USERAUTH_KBDINT_PROMPT* prompts,
                   LIBSSH2_USERAUTH_KBDINT_RESPONSE* responses, void** abstract) {
    const std::string* pwd = (const std::string*)(abstract ? *abstract : nullptr);
    std::string pw = pwd ? *pwd : "";
    // If the server asks for non-password prompts (OTP etc.) leave them empty.
    for (int i = 0; i < num_prompts; ++i) {
        std::string promptTxt;
        if (prompts && prompts[i].text && prompts[i].length)
            promptTxt.assign((const char*)prompts[i].text, prompts[i].length);
        std::string lower = ToLowerA(promptTxt);
        bool isPassword = lower.find("password") != std::string::npos;
        std::string answer = isPassword ? pw : "";
        responses[i].length = (unsigned int)answer.size();
        if (!answer.empty()) {
            responses[i].text = (char*)malloc(answer.size() + 1);
            memcpy(responses[i].text, answer.data(), answer.size());
            responses[i].text[answer.size()] = '\0';
        } else {
            responses[i].text = nullptr;
        }
    }
}

SshTransport::~SshTransport() { disconnect(); }

static std::string SessionError(LIBSSH2_SESSION* session) {
    if (!session) return "SSH error";
    char* msg = nullptr;
    int len = 0;
    int code = libssh2_session_last_error(session, &msg, &len, 0);
    std::string s = (msg && len > 0) ? std::string(msg, (size_t)len) : "SSH error";
    s += " (code " + std::to_string(code) + ")";
    return s;
}

std::string SshTransport::lastError() const {
    return sess ? SessionError(sess) : "SSH error";
}

std::string SshTransport::errorMessage() const { return lastError(); }


static bool IsOpenSshKeyFile(const std::string& path) {
    HANDLE h = CreateFileW(Utf8ToWide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buf[128] = {0};
    DWORD rd = 0;
    ReadFile(h, buf, sizeof(buf) - 1, &rd, nullptr);
    CloseHandle(h);
    return std::string(buf, rd).find("BEGIN OPENSSH PRIVATE KEY") != std::string::npos;
}

static std::wstring QuoteArgW(const std::wstring& s) {
    std::wstring out = L"\"";
    for (wchar_t c : s) {
        if (c == L'"') out += L"\\\"";
        else out += c;
    }
    out += L"\"";
    return out;
}

static bool FindSshKeygen(std::wstring& exe) {
    const wchar_t* cands[] = {
        L"C:\\Windows\\System32\\OpenSSH\\ssh-keygen.exe",
        L"C:\\Program Files\\Git\\usr\\bin\\ssh-keygen.exe",
        L"C:\\Program Files\\Git\\bin\\ssh-keygen.exe",
        L"C:\\Program Files\\Git\\ucrt64\\bin\\ssh-keygen.exe",
    };
    for (auto c : cands) {
        if (GetFileAttributesW(c) != INVALID_FILE_ATTRIBUTES) { exe = c; return true; }
    }
    wchar_t found[MAX_PATH];
    if (SearchPathW(nullptr, L"ssh-keygen.exe", nullptr, MAX_PATH, found, nullptr) > 0) {
        exe = found;
        return true;
    }
    return false;
}

// Convert an OpenSSH-format private key into a temporary unencrypted PEM file
// (libssh2's WinCNG backend cannot read the modern OpenSSH private key format).
static bool ConvertOpenSshKeyToPem(const std::string& keyfile, const std::string& passphrase,
                                   std::string& pemPath, std::string& err) {
    std::wstring sshKeygen;
    if (!FindSshKeygen(sshKeygen)) {
        err = "OpenSSH private key format detected, but ssh-keygen.exe was not found to convert it to PEM";
        return false;
    }
    std::wstring tempDir = JoinPathW(GetAppDataDir(), L"temp");
    SHCreateDirectoryExW(nullptr, tempDir.c_str(), nullptr);
    std::wstring keyTmp = tempDir + L"\\KubaTerm_key_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                          std::to_wstring(GetTickCount64()) + L".pem";
    const wchar_t* tmpFile = keyTmp.c_str();
    std::wstring wkey = Utf8ToWide(keyfile);
    if (!CopyFileW(wkey.c_str(), tmpFile, FALSE)) {
        err = "Cannot copy key file for conversion";
        return false;
    }
    std::wstring wpass = Utf8ToWide(passphrase);
    std::wstring cmd = QuoteArgW(sshKeygen) + L" -p -m PEM -f " + QuoteArgW(tmpFile) +
                       L" -N \"\" -P " + QuoteArgW(wpass);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring cmdMutable = cmd;
    BOOL ok = CreateProcessW(nullptr, cmdMutable.data(), nullptr, nullptr, FALSE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (!ok) {
        DeleteFileW(tmpFile);
        err = "Failed to launch ssh-keygen.exe to convert OpenSSH key";
        return false;
    }
    DWORD wait = WaitForSingleObject(pi.hProcess, 10000);
    DWORD exitCode = 1;
    if (wait == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &exitCode);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (wait != WAIT_OBJECT_0 || exitCode != 0) {
        DeleteFileW(tmpFile);
        err = "Could not convert OpenSSH key to PEM (ssh-keygen exit " + std::to_string(exitCode) +
              "). Ed25519 keys are not supported by the bundled libssh2 WinCNG backend; use an RSA/ECDSA PEM key or password authentication.";
        return false;
    }
    pemPath = WideToUtf8(tmpFile);
    return true;
}

struct SshTransport::JumpRelay {
    LIBSSH2_SESSION* sess = nullptr;
    LIBSSH2_CHANNEL* channel = nullptr;
    SOCKET jumpSock = INVALID_SOCKET;
    SOCKET listenSock = INVALID_SOCKET;
    SOCKET clientSock = INVALID_SOCKET;
    std::thread thread;
    std::atomic<bool> stop{false};
    void run();
};

void SshTransport::disconnect() {
    if (sock != INVALID_SOCKET) {
        shutdown(sock, SD_BOTH);
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
    if (jumpRelay_) {
        jumpRelay_->stop.store(true);
        if (jumpRelay_->thread.joinable()) jumpRelay_->thread.join();
        delete jumpRelay_;
        jumpRelay_ = nullptr;
    }
    if (sess) {
        libssh2_session_free(sess);
        sess = nullptr;
    }
}

static bool VerifyHostKeyFor(LIBSSH2_SESSION* session, const std::wstring& hostW, int port,
                             const std::string& knownFp, HWND notify, std::string& err) {
    const char* hash = libssh2_hostkey_hash(session, LIBSSH2_HOSTKEY_HASH_SHA256);
    if (!hash) {
        err = "Unable to compute host key fingerprint";
        return false;
    }
    std::string fp = HexEncode((const unsigned char*)hash, 32);
    std::string known = ToLowerA(knownFp);
    if (!known.empty() && known == fp) return true;

    HostKeyPrompt prompt;
    prompt.host = hostW;
    prompt.port = port;
    std::wstring disp = L"SHA256:";
    for (int i = 0; i < 32; ++i) {
        if (i) disp += L":";
        wchar_t b[4];
        swprintf(b, 4, L"%02X", (unsigned char)hash[i]);
        disp += b;
    }
    prompt.fingerprint = disp;
    prompt.rawHex = Utf8ToWide(fp);
    prompt.isNew = known.empty();
    prompt.accepted = false;
    if (notify) {
        SendMessageW(notify, WM_APP_HOSTKEY_PROMPT, 0, (LPARAM)&prompt);
    }
    if (!prompt.accepted) {
        err = "Host key verification was cancelled by user";
        return false;
    }
    return true;
}

static bool AskPasswordInTerminal(HWND notify, int sessionId, int kind,
                                  const std::wstring& prompt, std::wstring& value) {
    if (!notify) return false;
    PasswordPrompt p;
    p.sessionId = sessionId;
    p.kind = kind;
    p.prompt = prompt;
    p.accepted = false;
    SendMessageW(notify, WM_APP_PASSWORD_PROMPT, 0, (LPARAM)&p);
    if (!p.accepted) return false;
    value = p.value;
    return true;
}

static void AskSavePassword(HWND notify, int sessionId, int kind, const std::string& password) {
    if (!notify || password.empty()) return;
    PasswordSavePrompt p;
    p.sessionId = sessionId;
    p.kind = kind;
    p.password = Utf8ToWide(password);
    p.save = false;
    SendMessageW(notify, WM_APP_PASSWORD_SAVE, 0, (LPARAM)&p);
}

bool SshTransport::verifyHostKey(const SshParams& p, HWND notify, std::string& err) {
    return VerifyHostKeyFor(sess, Utf8ToWide(p.host), p.port, p.knownFp, notify, err);
}

struct AuthSpec {
    std::string user;
    std::string password;
    std::string keyfile;
    std::string keypub;
    std::string passphrase;
    bool useAgent = false;
};

static bool AuthenticateSession(LIBSSH2_SESSION* session, const AuthSpec& a, std::string& err,
                                std::string* methodsOut = nullptr) {
    bool ok = false;
    std::string triedErr;

    char* methodsPtr = libssh2_userauth_list(session, a.user.c_str(), (unsigned int)a.user.size());
    std::string methods = methodsPtr ? methodsPtr : "";
    if (methodsOut) *methodsOut = methods;
    // "none" authentication may already be accepted by the server (no password required).
    if (libssh2_userauth_authenticated(session)) return true;

    if (a.useAgent) {
        std::string agentErr = "SSH agent authentication failed";
        LIBSSH2_AGENT* agent = libssh2_agent_init(session);
        if (!agent) {
            agentErr = "SSH agent init failed";
        } else {
            if (libssh2_agent_connect(agent) != 0) {
                agentErr = "Cannot connect to SSH agent (start Pageant or OpenSSH ssh-agent)";
            } else {
                if (libssh2_agent_list_identities(agent) != 0) {
                    agentErr = "SSH agent failed to list identities";
                } else {
                    struct libssh2_agent_publickey* ident = nullptr;
                    struct libssh2_agent_publickey* prev = nullptr;
                    int count = 0;
                    while (libssh2_agent_get_identity(agent, &ident, prev) == 0) {
                        if (!ident) break;
                        prev = ident;
                        ++count;
                        if (libssh2_agent_userauth(agent, a.user.c_str(), ident) == 0) {
                            ok = true;
                            break;
                        }
                    }
                    if (!ok) {
                        agentErr = count == 0 ? "SSH agent has no identities loaded"
                                              : "SSH agent authentication failed";
                    }
                }
                libssh2_agent_disconnect(agent);
            }
            libssh2_agent_free(agent);
        }
        if (!ok && libssh2_userauth_authenticated(session)) ok = true;
        if (!ok) {
            err = agentErr;
            return false;
        }
        return true;
    }

    if (!a.keyfile.empty()) {
        std::string privPath = a.keyfile;
        std::string passStr = a.passphrase;
        std::string convErr;
        bool convOk = true;
        bool converted = false;
        if (IsOpenSshKeyFile(a.keyfile)) {
            std::string pemPath;
            if (ConvertOpenSshKeyToPem(a.keyfile, a.passphrase, pemPath, convErr)) {
                privPath = pemPath;
                passStr.clear();
                converted = true;
            } else {
                convOk = false;
            }
        }
        if (convOk) {
            const char* pass = passStr.empty() ? nullptr : passStr.c_str();
            int rc = libssh2_userauth_publickey_fromfile_ex(
                session, a.user.c_str(), (unsigned int)a.user.size(),
                a.keypub.c_str(), privPath.c_str(), pass);
            if (rc == 0) {
                ok = true;
            } else {
                triedErr = "Public key authentication failed: " + SessionError(session);
            }
            if (converted) DeleteFileW(Utf8ToWide(privPath).c_str());
        } else {
            triedErr = convErr;
        }
    }

    if (!ok) {
        if (methods.empty() || methods.find("password") != std::string::npos) {
            int rc = libssh2_userauth_password_ex(
                session, a.user.c_str(), (unsigned int)a.user.size(),
                a.password.c_str(), (unsigned int)a.password.size(), nullptr);
            if (rc == 0) {
                ok = true;
            } else {
                triedErr = "Password authentication failed: " + SessionError(session);
            }
        }
        if (!ok && !a.password.empty() &&
            (methods.empty() || methods.find("keyboard-interactive") != std::string::npos)) {
            void** abstract = libssh2_session_abstract(session);
            if (abstract) *abstract = (void*)&a.password;
            int rc = libssh2_userauth_keyboard_interactive_ex(
                session, a.user.c_str(), (unsigned int)a.user.size(), KbdIntCallback);
            if (rc == 0) {
                ok = true;
            } else {
                triedErr = "Keyboard-interactive authentication failed: " + SessionError(session);
            }
        }
    }

    if (!ok && libssh2_userauth_authenticated(session)) ok = true;

    if (!ok) {
        if (triedErr.empty()) {
            if (a.keyfile.empty() && a.password.empty()) {
                triedErr = "No password or private key supplied for user '" + a.user + "'";
            } else {
                triedErr = "Authentication failed";
                if (!methods.empty()) triedErr += " (server allows: " + methods + ")";
            }
        }
        err = triedErr;
        return false;
    }
    return true;
}

bool SshTransport::authenticate(const SshParams& p, std::string& err, std::string* methodsOut) {
    AuthSpec a;
    a.user = p.user;
    a.password = p.password;
    a.keyfile = p.keyfile;
    a.keypub = p.keypub;
    a.passphrase = p.passphrase;
    a.useAgent = p.useAgent;
    return AuthenticateSession(sess, a, err, methodsOut);
}

void SshTransport::JumpRelay::run() {
    while (!stop.load()) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(listenSock, &rf);
        timeval tv{0, 100000};
        int sel = select(0, &rf, nullptr, nullptr, &tv);
        if (sel > 0 && FD_ISSET(listenSock, &rf)) {
            clientSock = accept(listenSock, nullptr, nullptr);
            break;
        }
    }
    if (clientSock != INVALID_SOCKET) {
        int nodelay = 1;
        setsockopt(clientSock, IPPROTO_TCP, TCP_NODELAY, (char*)&nodelay, sizeof(nodelay));
        std::string toChannel;
        std::vector<char> buf(32768);
        ULONGLONG lastKeep = GetTickCount64();
        while (!stop.load()) {
            bool broken = false;
            while (!toChannel.empty()) {
                ssize_t n = libssh2_channel_write(channel, toChannel.data(), toChannel.size());
                if (n > 0) {
                    toChannel.erase(0, (size_t)n);
                } else if (n == LIBSSH2_ERROR_EAGAIN) {
                    break;
                } else {
                    broken = true;
                    break;
                }
            }
            if (broken) break;
            bool got = false;
            for (int i = 0; i < 8; ++i) {
                ssize_t n = libssh2_channel_read(channel, buf.data(), buf.size());
                if (n > 0) {
                    int off = 0;
                    while (off < n) {
                        int s = send(clientSock, buf.data() + off, (int)(n - off), 0);
                        if (s <= 0) {
                            broken = true;
                            break;
                        }
                        off += s;
                    }
                    if (broken) break;
                    got = true;
                } else if (n == 0) {
                    broken = true;
                    break;
                } else if (n == LIBSSH2_ERROR_EAGAIN) {
                    break;
                } else {
                    broken = true;
                    break;
                }
            }
            if (broken) break;
            if (libssh2_channel_eof(channel) == 1 && !got) break;

            fd_set rfds, wfds;
            FD_ZERO(&rfds);
            FD_ZERO(&wfds);
            FD_SET(clientSock, &rfds);
            int dirs = libssh2_session_block_directions(sess);
            if (dirs & LIBSSH2_SESSION_BLOCK_INBOUND) FD_SET(jumpSock, &rfds);
            if ((dirs & LIBSSH2_SESSION_BLOCK_OUTBOUND) || !toChannel.empty()) FD_SET(jumpSock, &wfds);
            timeval tv2{0, 50000};
            int sel = select(0, &rfds, &wfds, nullptr, &tv2);
            if (sel > 0 && FD_ISSET(clientSock, &rfds)) {
                char tmp[16384];
                int n = recv(clientSock, tmp, sizeof(tmp), 0);
                if (n > 0) {
                    toChannel.append(tmp, (size_t)n);
                } else if (n == 0) {
                    break;
                } else if (WSAGetLastError() != WSAEWOULDBLOCK) {
                    break;
                }
            }
            ULONGLONG now = GetTickCount64();
            if (now - lastKeep >= 15000) {
                int secondsToNext = 0;
                libssh2_keepalive_send(sess, &secondsToNext);
                lastKeep = now;
            }
        }
        if (clientSock != INVALID_SOCKET) {
            closesocket(clientSock);
            clientSock = INVALID_SOCKET;
        }
    }
    stop.store(true);
    if (listenSock != INVALID_SOCKET) {
        closesocket(listenSock);
        listenSock = INVALID_SOCKET;
    }
    if (channel) {
        libssh2_channel_free(channel);
        channel = nullptr;
    }
    if (sess) {
        libssh2_session_free(sess);
        sess = nullptr;
    }
    if (jumpSock != INVALID_SOCKET) {
        closesocket(jumpSock);
        jumpSock = INVALID_SOCKET;
    }
}

bool SshTransport::connectJump(const SshParams& p, HWND notify, int& localPort, std::string& err) {
    std::string jerr;
    SOCKET js = ConnectThroughProxy(p, p.jumpHost, p.jumpPort, jerr);
    if (js == INVALID_SOCKET) {
        err = "Jump host " + p.jumpHost + ":" + std::to_string(p.jumpPort) + " - " + jerr;
        return false;
    }
    LIBSSH2_SESSION* jsess = libssh2_session_init();
    if (!jsess) {
        closesocket(js);
        err = "Jump host: libssh2_session_init failed";
        return false;
    }
    libssh2_session_set_timeout(jsess, 30000);
    libssh2_session_set_blocking(jsess, 1);
    libssh2_session_method_pref(jsess, LIBSSH2_METHOD_KEX,
        "curve25519-sha256,curve25519-sha256@libssh.org,"
        "ecdh-sha2-nistp256,ecdh-sha2-nistp384,ecdh-sha2-nistp521,"
        "diffie-hellman-group14-sha256,diffie-hellman-group14-sha1");
    if (libssh2_session_handshake(jsess, js) != 0) {
        err = "Jump host handshake failed: " + SessionError(jsess);
        libssh2_session_free(jsess);
        closesocket(js);
        return false;
    }
    if (!VerifyHostKeyFor(jsess, Utf8ToWide(p.jumpHost), p.jumpPort, p.jumpKnownFp, notify, err)) {
        libssh2_session_free(jsess);
        closesocket(js);
        return false;
    }
    AuthSpec ja;
    ja.user = p.jumpUser;
    ja.password = p.jumpPassword;
    ja.keyfile = p.jumpKeyfile;
    ja.keypub = p.jumpKeypub;
    ja.passphrase = p.jumpPassphrase;
    ja.useAgent = p.jumpUseAgent;
    std::string aerr;
    std::string jmethods;
    bool jok = AuthenticateSession(jsess, ja, aerr, &jmethods);
    bool jumpPrompted = false;
    bool jumpPasswordOffered = jmethods.find("password") != std::string::npos ||
                               jmethods.find("keyboard-interactive") != std::string::npos;
    if (!jok && jumpPasswordOffered) {
        for (int attempt = 0; attempt < 2 && !jok; ++attempt) {
            std::wstring prompt = Utf8ToWide(p.jumpUser + "@" + p.jumpHost) +
                                  (attempt == 0 ? Tr(L" 的密码：", L"'s password: ")
                                                : Tr(L" 认证失败，请重新输入密码：", L"Authentication failed, password: "));
            std::wstring value;
            if (!AskPasswordInTerminal(notify, p.sessionId, 1, prompt, value)) {
                aerr = "Password input cancelled";
                break;
            }
            jumpPrompted = true;
            ja.password = WideToUtf8(value);
            if (AuthenticateSession(jsess, ja, aerr, &jmethods)) jok = true;
            else if (jmethods.find("password") == std::string::npos &&
                     jmethods.find("keyboard-interactive") == std::string::npos) break;
        }
    }
    if (!jok) {
        err = "Jump host authentication failed: " + aerr;
        libssh2_session_free(jsess);
        closesocket(js);
        return false;
    }
    if (jumpPrompted) AskSavePassword(notify, p.sessionId, 1, ja.password);
    LIBSSH2_CHANNEL* ch = libssh2_channel_direct_tcpip_ex(jsess, p.host.c_str(), p.port, "127.0.0.1", 0);
    if (!ch) {
        err = "Jump host cannot reach " + p.host + ":" + std::to_string(p.port) + ": " + SessionError(jsess);
        libssh2_session_free(jsess);
        closesocket(js);
        return false;
    }
    libssh2_session_set_blocking(jsess, 0);
    libssh2_keepalive_config(jsess, 1, 30);

    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) {
        err = "Cannot create jump tunnel listener: " + FormatLastError(WSAGetLastError());
        libssh2_channel_free(ch);
        libssh2_session_free(jsess);
        closesocket(js);
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(ls, 1) != 0) {
        err = "Cannot bind jump tunnel listener: " + FormatLastError(WSAGetLastError());
        closesocket(ls);
        libssh2_channel_free(ch);
        libssh2_session_free(jsess);
        closesocket(js);
        return false;
    }
    sockaddr_in bound{};
    int blen = sizeof(bound);
    getsockname(ls, (sockaddr*)&bound, &blen);
    localPort = ntohs(bound.sin_port);

    JumpRelay* relay = new JumpRelay();
    relay->sess = jsess;
    relay->channel = ch;
    relay->jumpSock = js;
    relay->listenSock = ls;
    JumpRelay* rp = relay;
    relay->thread = std::thread([rp]() { rp->run(); });

    std::string lerr;
    sock = TcpConnect("127.0.0.1", localPort, 5000, lerr);
    if (sock == INVALID_SOCKET) {
        relay->stop.store(true);
        relay->thread.join();
        delete relay;
        err = "Jump tunnel failed: " + lerr;
        return false;
    }
    jumpRelay_ = relay;
    return true;
}

bool SshTransport::connect(const SshParams& p, HWND notify, std::string& err) {
    disconnect();
    if (p.useJump) {
        int localPort = 0;
        if (!connectJump(p, notify, localPort, err)) {
            disconnect();
            return false;
        }
    } else {
        sock = ConnectThroughProxy(p, p.host, p.port, err);
        if (sock == INVALID_SOCKET) return false;
    }

    sess = libssh2_session_init();
    if (!sess) {
        err = "libssh2_session_init() failed";
        disconnect();
        return false;
    }
    libssh2_session_set_timeout(sess, 30000);
    libssh2_session_set_blocking(sess, 1);
    libssh2_session_method_pref(sess, LIBSSH2_METHOD_KEX,
        "curve25519-sha256,curve25519-sha256@libssh.org,"
        "ecdh-sha2-nistp256,ecdh-sha2-nistp384,ecdh-sha2-nistp521,"
        "diffie-hellman-group14-sha256,diffie-hellman-group14-sha1");

    if (libssh2_session_handshake(sess, sock) != 0) {
        err = "SSH handshake failed: " + lastError();
        disconnect();
        return false;
    }
    if (!verifyHostKey(p, notify, err)) {
        disconnect();
        return false;
    }
    SshParams eff = p;
    std::string methods;
    bool targetPrompted = false;
    if (!authenticate(eff, err, &methods)) {
        bool passwordOffered = methods.find("password") != std::string::npos ||
                               methods.find("keyboard-interactive") != std::string::npos;
        bool ok = false;
        if (passwordOffered) {
            for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
                std::wstring prompt = Utf8ToWide(eff.user + "@" + eff.host) +
                                      (attempt == 0 ? Tr(L" 的密码：", L"'s password: ")
                                                    : Tr(L" 认证失败，请重新输入密码：", L"Authentication failed, password: "));
                std::wstring value;
                if (!AskPasswordInTerminal(notify, eff.sessionId, 0, prompt, value)) {
                    err = "Password input cancelled";
                    break;
                }
                targetPrompted = true;
                eff.password = WideToUtf8(value);
                if (authenticate(eff, err, &methods)) ok = true;
                else if (methods.find("password") == std::string::npos &&
                         methods.find("keyboard-interactive") == std::string::npos) break;
            }
        }
        if (!ok) {
            disconnect();
            return false;
        }
    }
    if (targetPrompted) AskSavePassword(notify, eff.sessionId, 0, eff.password);
    return true;
}

// ---------------------------------------------------------------------------
// ShellConnection
// ---------------------------------------------------------------------------
ShellConnection::ShellConnection(HWND notify, int sessionId, const SshParams& params)
    : hwnd_(notify), sid_(sessionId), params_(params) {
    wakeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

ShellConnection::~ShellConnection() {
    stop();
    if (wakeEvent_) {
        CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
    }
}

void ShellConnection::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread(&ShellConnection::run, this);
}

void ShellConnection::stop() {
    running_.store(false);
    if (wakeEvent_) SetEvent(wakeEvent_);
    if (thread_.joinable()) thread_.join();
}

void ShellConnection::send(const std::string& data) {
    if (data.empty()) return;
    {
        std::lock_guard<std::mutex> lock(inputMutex_);
        if (inputBuf_.size() < 1024 * 1024) inputBuf_ += data;
    }
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void ShellConnection::resize(int cols, int rows) {
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    pendingCols_.store(cols);
    pendingRows_.store(rows);
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void ShellConnection::run() {
    std::string err;
    SshTransport tr;
    if (!tr.connect(params_, hwnd_, err)) {
        PostShellState(hwnd_, sid_, 3, err);
        running_.store(false);
        return;
    }

    LIBSSH2_CHANNEL* channel = libssh2_channel_open_session(tr.sess);
    if (!channel) {
        PostShellState(hwnd_, sid_, 3, "Unable to open SSH channel: " + tr.errorMessage());
        tr.disconnect();
        running_.store(false);
        return;
    }

    int startCols = params_.cols > 0 ? params_.cols : 80;
    int startRows = params_.rows > 0 ? params_.rows : 24;
    // RFC 4254 terminal modes: VERASE (3) = 0x7F, IUTF8 (42) = 1, TTY_OP_END (0)
    static const unsigned char kPtyModes[] = {
        3,  0x00, 0x00, 0x00, 0x7F,
        42, 0x00, 0x00, 0x00, 0x01,
        0
    };
    int rc = libssh2_channel_request_pty_ex(channel,
                                            params_.term.c_str(), (unsigned int)params_.term.size(),
                                            reinterpret_cast<const char*>(kPtyModes), (unsigned int)sizeof(kPtyModes),
                                            startCols, startRows, 0, 0);
    if (rc != 0) {
        PostShellState(hwnd_, sid_, 3, "PTY request failed: " + tr.errorMessage());
        libssh2_channel_free(channel);
        tr.disconnect();
        running_.store(false);
        return;
    }
    libssh2_channel_setenv_ex(channel, "TERM", 4, params_.term.c_str(), (unsigned int)params_.term.size());
    libssh2_channel_setenv_ex(channel, "LANG", 4, "en_US.UTF-8", 11);
    libssh2_channel_handle_extended_data2(channel, LIBSSH2_CHANNEL_EXTENDED_DATA_MERGE);

    rc = libssh2_channel_process_startup(channel, "shell", 5, nullptr, 0);
    if (rc != 0) {
        PostShellState(hwnd_, sid_, 3, "Unable to start shell: " + tr.errorMessage());
        libssh2_channel_free(channel);
        tr.disconnect();
        running_.store(false);
        return;
    }

    libssh2_session_set_blocking(tr.sess, 0);
    libssh2_keepalive_config(tr.sess, 1, 30);

    connected_.store(true);
    PostShellState(hwnd_, sid_, 1, "");

    int curCols = startCols, curRows = startRows;
    std::string writeBuf;
    char readBuf[16384];
    ULONGLONG lastKeepalive = GetTickCount64();
    bool eofSeen = false;
    std::string fatal;

    WSAEVENT sockEvent = WSACreateEvent();
    while (running_.load()) {
        // 1) Gather new input
        {
            std::lock_guard<std::mutex> lock(inputMutex_);
            if (!inputBuf_.empty()) {
                writeBuf += inputBuf_;
                inputBuf_.clear();
            }
        }
        // 2) Flush pending output
        while (!writeBuf.empty()) {
            ssize_t n = libssh2_channel_write(channel, writeBuf.data(), writeBuf.size());
            if (n > 0) {
                writeBuf.erase(0, (size_t)n);
            } else if (n == LIBSSH2_ERROR_EAGAIN) {
                break;
            } else {
                fatal = "write failed: " + tr.errorMessage();
                break;
            }
        }
        if (!fatal.empty()) break;

        // 3) Resize if requested
        int pc = pendingCols_.load();
        int pr = pendingRows_.load();
        if (pc > 0 && pr > 0 && (pc != curCols || pr != curRows)) {
            if (libssh2_channel_request_pty_size(channel, pc, pr) == 0) {
                curCols = pc;
                curRows = pr;
                pendingCols_.store(0);
                pendingRows_.store(0);
            }
        } else if (pc > 0 && pr > 0 && pc == curCols && pr == curRows) {
            pendingCols_.store(0);
            pendingRows_.store(0);
        }

        // 4) Read shell output
        bool gotData = false;
        for (int iter = 0; iter < 16; ++iter) {
            ssize_t n = libssh2_channel_read(channel, readBuf, sizeof(readBuf));
            if (n > 0) {
                PostShellData(hwnd_, sid_, std::string(readBuf, (size_t)n));
                gotData = true;
            } else if (n == 0) {
                break;
            } else if (n == LIBSSH2_ERROR_EAGAIN) {
                break;
            } else {
                fatal = "read failed: " + tr.errorMessage();
                break;
            }
        }
        if (!fatal.empty()) break;

        // 5) Detect remote EOF
        if (libssh2_channel_eof(channel) == 1) {
            if (!gotData) {
                eofSeen = true;
                break;
            }
        }

        // 6) Keepalive
        ULONGLONG now = GetTickCount64();
        if (now - lastKeepalive >= 15000) {
            int secondsToNext = 0;
            libssh2_keepalive_send(tr.sess, &secondsToNext);
            lastKeepalive = now;
        }

        // 7) Event-driven wait on socket + wakeEvent_ (0ms input latency, 0% idle CPU)
        if (gotData) continue;
        ULONGLONG elapsed = GetTickCount64() - lastKeepalive;
        DWORD waitMs = (elapsed >= 15000) ? 100 : (DWORD)(15000 - elapsed);
        if (sockEvent != WSA_INVALID_EVENT && wakeEvent_) {
            int dirs = libssh2_session_block_directions(tr.sess);
            long netEvents = FD_READ | FD_CLOSE;
            if ((dirs & LIBSSH2_SESSION_BLOCK_OUTBOUND) || !writeBuf.empty()) {
                netEvents |= FD_WRITE;
            }
            WSAResetEvent(sockEvent);
            WSAEventSelect(tr.sock, sockEvent, netEvents);
            HANDLE handles[2] = {sockEvent, wakeEvent_};
            WSAWaitForMultipleEvents(2, handles, FALSE, waitMs, FALSE);
        } else {
            Sleep(5);
        }
    }
    if (sockEvent != WSA_INVALID_EVENT) {
        WSAEventSelect(tr.sock, nullptr, 0);
        WSACloseEvent(sockEvent);
    }

    connected_.store(false);

    // Cleanup: skip blocking graceful close if connection already died or user closed tab.
    if (fatal.empty() && running_.load()) {
        libssh2_session_set_blocking(tr.sess, 1);
        libssh2_channel_send_eof(channel);
        libssh2_channel_close(channel);
        libssh2_channel_wait_closed(channel);
        libssh2_channel_free(channel);
        libssh2_session_disconnect_ex(tr.sess, SSH_DISCONNECT_BY_APPLICATION, "bye", "en");
    } else {
        libssh2_channel_free(channel);
    }
    tr.disconnect();

    if (!fatal.empty()) {
        PostShellState(hwnd_, sid_, 3, fatal);
    } else if (eofSeen && running_.load()) {
        PostShellState(hwnd_, sid_, 2, "Connection closed by remote host");
    } else {
        PostShellState(hwnd_, sid_, 2, "");
    }
    running_.store(false);
}
