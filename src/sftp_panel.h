#pragma once
#include "common.h"
#include "sftp_client.h"

class SftpPanel {
public:
    SftpPanel();
    ~SftpPanel();

    bool create(HWND parent, HWND notify);
    HWND hwnd() const;
    void resizeTo(int x, int y, int w, int h);

    void setState(bool connected, bool connecting, bool busy, const std::string& error,
                  const std::string& path, const std::vector<SftpEntry>& entries,
                  const std::wstring& status);
    void setStatus(const std::wstring& status);

    // Bound to the active session by the main window
    std::function<void(const std::string& path)> onNavigate;
    std::function<void()> onRefreshOrReconnect;
    std::function<void(const std::wstring& local, const std::string& remote)> onUpload;
    std::function<void(const std::string& remote, const std::wstring& local)> onDownload;
    std::function<void(const std::string& remoteDir, const std::wstring& localDir)> onDownloadDir;
    std::function<void()> onCancel;
    std::function<void(const std::string& path)> onMkdir;
    std::function<void(const std::string& path, bool isDir)> onDelete;
    std::function<void(const std::string& oldPath, const std::string& newPath)> onRename;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
