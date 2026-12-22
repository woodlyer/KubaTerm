#pragma once
#include "common.h"
#include "config.h"
#include <libssh2.h>

struct SshParams {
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
    bool verifyHostKey(const SshParams& p, HWND notify, std::string& err);
    bool authenticate(const SshParams& p, std::string& err);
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
