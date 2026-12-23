#pragma once
#include "common.h"
#include "config.h"
#include <libssh2.h>

struct SshParams {
    int sessionId = 0;
    std::string host;
    int port = 22;
    std::string user;
    std::string password;
    std::string keyfile;
    std::string keypub;
    std::string passphrase;
    std::string term = "xterm-256color";
    int cols = 80;
    int rows = 24;
    std::wstring hostKeyId;
    std::string knownFp; // lowercase hex, empty if unknown
    bool useAgent = false;

    // Proxy (SOCKS5 / HTTP CONNECT)
    int proxyType = 0; // 0 none, 1 SOCKS5, 2 HTTP CONNECT
    std::string proxyHost;
    int proxyPort = 0;
    std::string proxyUser;
    std::string proxyPass;

    // SSH jump host
    bool useJump = false;
    std::string jumpHost;
    int jumpPort = 22;
    std::string jumpUser;
    std::string jumpPassword;
    std::string jumpKeyfile;
    std::string jumpKeypub;
    std::string jumpPassphrase;
    bool jumpUseAgent = false;
    std::wstring jumpHostKeyId;
    std::string jumpKnownFp;
};

SshParams BuildSshParams(const SessionConfig& cfg, int cols, int rows, const AppConfig& app);

// Must be called once before worker threads start.
void InitNetwork();

struct ShellStateMsg {
    int sessionId;
    int state; // 1 = connected, 2 = closed, 3 = error
    std::string message;
};
struct ShellDataMsg {
    int sessionId;
    std::string data;
};

void PostShellState(HWND hwnd, int sid, int state, const std::string& message);
void PostShellData(HWND hwnd, int sid, const std::string& data);

// Low level transport shared by shell and SFTP connections.
class SshTransport {
public:
    ~SshTransport();
    bool connect(const SshParams& p, HWND notify, std::string& err);
    void disconnect();

    LIBSSH2_SESSION* sess = nullptr;
    SOCKET sock = INVALID_SOCKET;
    std::string errorMessage() const;

private:
    struct JumpRelay;
    JumpRelay* jumpRelay_ = nullptr;

    bool verifyHostKey(const SshParams& p, HWND notify, std::string& err);
    bool authenticate(const SshParams& p, std::string& err, std::string* methodsOut = nullptr);
    bool connectJump(const SshParams& p, HWND notify, int& localPort, std::string& err);
    std::string lastError() const;
};

class ShellConnection {
public:
    ShellConnection(HWND notify, int sessionId, const SshParams& params);
    ~ShellConnection();

    void start();
    void stop();
    void send(const std::string& data);
    void resize(int cols, int rows);
    bool isConnected() const { return connected_.load(); }

private:
    void run();

    HWND hwnd_;
    int sid_;
    SshParams params_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> connected_{false};
    std::atomic<int> pendingCols_{0};
    std::atomic<int> pendingRows_{0};
    std::mutex inputMutex_;
    std::string inputBuf_;
    HANDLE wakeEvent_ = nullptr;
};
