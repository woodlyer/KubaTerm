;
#include "ssh_client.h"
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

    if (!cfg.keyfile.empty()) {
        std::wstring priv = cfg.keyfile;
        std::wstring pub = priv + L".pub";
        // If the user picked a .pub file, try the matching private key too.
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
        p.keyfile = WideToUtf8(priv);
        p.keypub = WideToUtf8(pub);
        p.passphrase = WideToUtf8(cfg.passphrase);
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

std::string SshTransport::lastError() const {
    if (!sess) return "SSH error";
    char* msg = nullptr;
    int len = 0;
    int code = libssh2_session_last_error(sess, &msg, &len, 0);
    std::string s = (msg && len > 0) ? std::string(msg, (size_t)len) : "SSH error";
    s += " (code " + std::to_string(code) + ")";
    return s;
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
    wchar_t tmpDir[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, tmpDir);
    if (n == 0 || n >= MAX_PATH) { err = "GetTempPath failed"; return false; }
    wchar_t tmpFile[MAX_PATH];
    swprintf(tmpFile, MAX_PATH, L"%lsKubaTerm_key_%lu_%llu.pem", tmpDir,
             (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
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

void SshTransport::disconnect() {
    if (sock != INVALID_SOCKET) {
        shutdown(sock, SD_BOTH);
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
    if (sess) {
        libssh2_session_free(sess);
        sess = nullptr;
    }
}

bool SshTransport::verifyHostKey(const SshParams& p, HWND notify, std::string& err) {
    const char* hash = libssh2_hostkey_hash(sess, LIBSSH2_HOSTKEY_HASH_SHA256);
    if (!hash) {
        err = "Unable to compute host key fingerprint";
        return false;
    }
    std::string fp = HexEncode((const unsigned char*)hash, 32);
    std::string known = ToLowerA(p.knownFp);
    if (!known.empty() && known == fp) return true;

    HostKeyPrompt prompt;
    prompt.host = Utf8ToWide(p.host);
    prompt.port = p.port;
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

bool SshTransport::authenticate(const SshParams& p, std::string& err) {
    bool ok = false;
    std::string triedErr;

    char* methodsPtr = libssh2_userauth_list(sess, p.user.c_str(), (unsigned int)p.user.size());
    std::string methods = methodsPtr ? methodsPtr : "";

    if (p.useAgent) {
        std::string agentErr = "SSH agent authentication failed";
        LIBSSH2_AGENT* agent = libssh2_agent_init(sess);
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
                        if (libssh2_agent_userauth(agent, p.user.c_str(), ident) == 0) {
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
        if (!ok && libssh2_userauth_authenticated(sess)) ok = true;
        if (!ok) {
            err = agentErr;
            return false;
        }
        return true;
    }

    if (!p.keyfile.empty()) {
        std::string privPath = p.keyfile;
        std::string passStr = p.passphrase;
        std::string convErr;
        bool convOk = true;
        bool converted = false;
        if (IsOpenSshKeyFile(p.keyfile)) {
            std::string pemPath;
            if (ConvertOpenSshKeyToPem(p.keyfile, p.passphrase, pemPath, convErr)) {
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
                sess, p.user.c_str(), (unsigned int)p.user.size(),
                p.keypub.c_str(), privPath.c_str(), pass);
            if (rc == 0) {
                ok = true;
            } else {
                triedErr = "Public key authentication failed: " + lastError();
            }
            if (converted) DeleteFileW(Utf8ToWide(privPath).c_str());
        } else {
            triedErr = convErr;
        }
    }

    if (!ok && !p.password.empty()) {
        if (methods.empty() || methods.find("password") != std::string::npos) {
            int rc = libssh2_userauth_password_ex(
                sess, p.user.c_str(), (unsigned int)p.user.size(),
                p.password.c_str(), (unsigned int)p.password.size(), nullptr);
            if (rc == 0) {
                ok = true;
            } else {
                triedErr = "Password authentication failed: " + lastError();
            }
        }
        if (!ok && (methods.empty() || methods.find("keyboard-interactive") != std::string::npos)) {
            void** abstract = libssh2_session_abstract(sess);
            if (abstract) *abstract = (void*)&p.password;
            int rc = libssh2_userauth_keyboard_interactive_ex(
                sess, p.user.c_str(), (unsigned int)p.user.size(), KbdIntCallback);
            if (rc == 0) {
                ok = true;
            } else {
                triedErr = "Keyboard-interactive authentication failed: " + lastError();
            }
        }
    }

    if (!ok && libssh2_userauth_authenticated(sess)) ok = true;

    if (!ok) {
        if (triedErr.empty()) {
            if (p.keyfile.empty() && p.password.empty()) {
                triedErr = "No password or private key supplied for user '" + p.user + "'";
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

bool SshTransport::connect(const SshParams& p, HWND notify, std::string& err) {
    disconnect();
    sock = TcpConnect(p.host, p.port, 15000, err);
    if (sock == INVALID_SOCKET) return false;

    sess = libssh2_session_init();
    if (!sess) {
        err = "libssh2_session_init() failed";
        disconnect();
        return false;
    }
    libssh2_session_set_timeout(sess, 30000);
    libssh2_session_set_blocking(sess, 1);
    // Prefer modern KEX algorithms; avoids servers that reject DH group-exchange.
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
    if (!authenticate(p, err)) {
        disconnect();
        return false;
    }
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
