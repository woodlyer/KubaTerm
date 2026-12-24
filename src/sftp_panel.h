#pragma once
#include "common.h"
#include "sftp_client.h"

struct SftpTransferView {
    int jobId = 0;
    std::wstring title;
    std::wstring status;
    int percent = 0;
};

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
    void setTransfers(const std::vector<SftpTransferView>& items);
    void setLocalPaneVisible(bool visible);
    void refreshLocalization();
    void setPaused(bool paused);
    void setQueueVisible(bool visible);
    bool isQueueVisible() const;

    // Bound to the active session by the main window
    std::function<void(const std::string& path)> onNavigate;
    std::function<void()> onRefreshOrReconnect;
    std::function<void(const std::wstring& local, const std::string& remote)> onUpload;
    std::function<void(const std::string& remote, const std::wstring& local)> onDownload;
    std::function<void(const std::string& remoteDir, const std::wstring& localDir)> onDownloadDir;
    std::function<void()> onCancel;
    std::function<void(const std::string& path)> onMkdir;
    std::function<void(const std::string& path)> onCreateFile;
    std::function<void(const std::string& path, bool isDir)> onDelete;
    std::function<void(const std::string& oldPath, const std::string& newPath)> onRename;
    std::function<void(const std::string& remote, const std::wstring& name)> onOpenRemoteInternal;
    std::function<void(const std::string& remote, const std::wstring& name)> onOpenRemoteSystem;
    std::function<void(const std::string& remote, const std::wstring& name)> onEditRemote;
    std::function<void(const std::string& remote, const std::wstring& name)> onOpenRemoteDefault;
    std::function<void(const std::string& remote, const std::wstring& name, const std::wstring& program)> onEditRemoteWith;
    std::function<void(const std::string& remote)> onCopyPathToTerminal;
    std::function<void(bool visible)> onQueueVisibilityChanged;
    std::function<void(int jobId)> onRetryTransfer;
    std::function<void()> onClearDoneTransfers;
    std::function<void()> onPauseToggle;
    std::function<void(const std::string& path, uint32_t perms)> onSetPermissions;
    std::function<void(const std::vector<std::string>& remotes)> onCopyFilesToClipboard;
    std::function<bool(const std::vector<std::pair<std::string, bool>>& items, std::vector<std::wstring>& localPaths)> onPrepareDragFiles;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
