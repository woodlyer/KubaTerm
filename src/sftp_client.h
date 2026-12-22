#pragma once
#include "common.h"
#include "ssh_client.h"
#include <deque>

struct SftpEntry {
    std::string name;
    uint64_t size = 0;
    bool isDir = false;
    bool isLink = false;
    uint32_t mtime = 0;
    uint32_t perms = 0;
    std::string owner;
    std::string group;
    std::string access;
};

struct SftpResult {
    enum class Type { List, Operation, Progress, State };
    int sessionId = 0;
    Type type = Type::Operation;
    bool ok = false;
    std::string path;
    std::string message;
    std::string opName;
    std::vector<SftpEntry> entries;
    uint64_t done = 0;
    uint64_t total = 0;
};

class SftpClient {
public:
    SftpClient(HWND notify, int sessionId, const SshParams& params);
    ~SftpClient();

    void start();
    void stop();

    void list(const std::string& path);
    void download(const std::string& remote, const std::wstring& local);
    void downloadDir(const std::string& remoteDir, const std::wstring& localDir);
    void upload(const std::wstring& local, const std::string& remote);
    void mkdir(const std::string& path);
    void remove(const std::string& path, bool isDir);
    void rename(const std::string& oldPath, const std::string& newPath);
    void cancel();

    bool isRunning() const { return running_.load(); }

private:
    struct Job {
        enum Type { List, Download, DownloadDir, Upload, Mkdir, Remove, Rename } type;
        std::string remote;
        std::string remote2;
        std::wstring local;
        bool isDir = false;
    };

    void run();
    void enqueue(const Job& j);
    void postResult(std::unique_ptr<SftpResult> r);

    HWND hwnd_;
    int sid_;
    SshParams params_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> cancelRequested_{false};
    std::mutex qmutex_;
    std::condition_variable qcv_;
    std::deque<Job> queue_;
};
