#include "sftp_client.h"
#include <libssh2_sftp.h>
#include <cstring>

static const char* SftpStatusText(unsigned long code) {
    switch (code) {
        case 0: return "OK";
        case 1: return "End of file";
        case 2: return "No such file";
        case 3: return "Permission denied";
        case 4: return "Failure";
        case 5: return "Bad message";
        case 6: return "No connection";
        case 7: return "Connection lost";
        case 8: return "Operation unsupported";
        default: return "SFTP error";
    }
}

static std::string SftpErr(LIBSSH2_SFTP* sftp, const char* what) {
    unsigned long code = sftp ? libssh2_sftp_last_error(sftp) : 0;
    char buf[64];
    sprintf(buf, " (status %lu)", code);
    return std::string(what) + ": " + SftpStatusText(code) + buf;
}

SftpClient::SftpClient(HWND notify, int sessionId, const SshParams& params)
    : hwnd_(notify), sid_(sessionId), params_(params) {}

SftpClient::~SftpClient() { stop(); }

void SftpClient::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread(&SftpClient::run, this);
}

void SftpClient::stop() {
    running_.store(false);
    {
        std::lock_guard<std::mutex> lock(qmutex_);
        qcv_.notify_all();
    }
    if (thread_.joinable()) thread_.join();
}

int SftpClient::enqueue(Job j) {
    std::lock_guard<std::mutex> lock(qmutex_);
    j.id = nextJobId_++;
    queue_.push_back(j);
    qcv_.notify_one();
    return j.id;
}

void SftpClient::postResult(std::unique_ptr<SftpResult> r) {
    r->sessionId = sid_;
    if (!PostMessageW(hwnd_, WM_APP_SFTP_RESULT, 0, (LPARAM)r.get())) return;
    r.release();
}

int SftpClient::list(const std::string& path) {
    Job j; j.type = Job::List; j.remote = path; return enqueue(j);
}
int SftpClient::download(const std::string& remote, const std::wstring& local, int conflictMode) {
    Job j; j.type = Job::Download; j.remote = remote; j.local = local; j.conflictMode = conflictMode; return enqueue(j);
}
int SftpClient::downloadDir(const std::string& remoteDir, const std::wstring& localDir) {
    Job j; j.type = Job::DownloadDir; j.remote = remoteDir; j.local = localDir; return enqueue(j);
}
int SftpClient::upload(const std::wstring& local, const std::string& remote, int conflictMode) {
    Job j; j.type = Job::Upload; j.local = local; j.remote = remote; j.conflictMode = conflictMode; return enqueue(j);
}
void SftpClient::cancel() { cancelRequested_.store(true); }
int SftpClient::mkdir(const std::string& path) {
    Job j; j.type = Job::Mkdir; j.remote = path; return enqueue(j);
}
int SftpClient::createFile(const std::string& path) {
    Job j; j.type = Job::CreateFile; j.remote = path; return enqueue(j);
}
int SftpClient::remove(const std::string& path, bool isDir) {
    Job j; j.type = Job::Remove; j.remote = path; j.isDir = isDir; return enqueue(j);
}
int SftpClient::rename(const std::string& oldPath, const std::string& newPath) {
    Job j; j.type = Job::Rename; j.remote = oldPath; j.remote2 = newPath; return enqueue(j);
}
int SftpClient::setPermissions(const std::string& path, uint32_t perms) {
    Job j; j.type = Job::SetPerm; j.remote = path; j.mode = perms; return enqueue(j);
}
void SftpClient::pause() { paused_.store(true); }
void SftpClient::resume() { paused_.store(false); }

static bool ListDirectory(LIBSSH2_SFTP* sftp, const std::string& path,
                          std::vector<SftpEntry>& out, std::string& err) {
    out.clear();
    std::string dirPath = path.empty() ? "/" : path;
    LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_open_ex(
        sftp, dirPath.c_str(), (unsigned int)dirPath.size(), 0, 0, LIBSSH2_SFTP_OPENDIR);
    if (!h) {
        err = SftpErr(sftp, ("Cannot open directory '" + dirPath + "'").c_str());
        return false;
    }
    char name[4096];
    char longEntry[4096];
    for (;;) {
        LIBSSH2_SFTP_ATTRIBUTES attrs{};
        int n = libssh2_sftp_readdir_ex(h, name, sizeof(name), longEntry, sizeof(longEntry), &attrs);
        if (n == 0) break;
        if (n < 0) {
            err = SftpErr(sftp, "Error reading directory");
            libssh2_sftp_close_handle(h);
            return false;
        }
        if (n >= (int)sizeof(name)) n = (int)sizeof(name) - 1;
        std::string nm(name, (size_t)n);
        if (nm == "." || nm == ".." || nm.empty()) continue;

        SftpEntry e;
        e.name = nm;
        e.size = attrs.filesize;
        e.mtime = attrs.mtime;
        e.perms = attrs.permissions;
        if (attrs.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) {
            e.isDir = LIBSSH2_SFTP_S_ISDIR(attrs.permissions);
            e.isLink = LIBSSH2_SFTP_S_ISLNK(attrs.permissions);
        }
        // Parse access, owner, group from longEntry ("drwxrwxr-x 2 pcl pcl ...")
        if (longEntry[0] != '\0') {
            std::string le(longEntry);
            std::vector<std::string> toks;
            size_t pos = 0;
            while (pos < le.size() && toks.size() < 4) {
                while (pos < le.size() && (le[pos] == ' ' || le[pos] == '\t')) ++pos;
                if (pos >= le.size()) break;
                size_t end = pos;
                while (end < le.size() && le[end] != ' ' && le[end] != '\t') ++end;
                toks.push_back(le.substr(pos, end - pos));
                pos = end;
            }
            if (toks.size() >= 1 && toks[0].size() >= 10) e.access = toks[0];
            if (toks.size() >= 3) e.owner = toks[2];
            if (toks.size() >= 4) e.group = toks[3];
        }
        if (e.access.empty() && (attrs.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)) {
            uint32_t p = attrs.permissions;
            char m[11] = "----------";
            if (e.isDir) m[0] = 'd';
            else if (e.isLink) m[0] = 'l';
            if (p & 0400) m[1] = 'r';
            if (p & 0200) m[2] = 'w';
            if (p & 0100) m[3] = 'x';
            if (p & 0040) m[4] = 'r';
            if (p & 0020) m[5] = 'w';
            if (p & 0010) m[6] = 'x';
            if (p & 0004) m[7] = 'r';
            if (p & 0002) m[8] = 'w';
            if (p & 0001) m[9] = 'x';
            e.access = m;
        }
        if (e.isLink) {
            std::string full = RemoteJoin(dirPath, nm);
            LIBSSH2_SFTP_ATTRIBUTES tgt{};
            if (libssh2_sftp_stat_ex(sftp, full.c_str(), (unsigned int)full.size(),
                                     LIBSSH2_SFTP_STAT, &tgt) == 0 &&
                (tgt.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS)) {
                e.isDir = LIBSSH2_SFTP_S_ISDIR(tgt.permissions);
                e.size = tgt.filesize;
            }
        }
        out.push_back(std::move(e));
    }
    libssh2_sftp_close_handle(h);

    std::sort(out.begin(), out.end(), [](const SftpEntry& a, const SftpEntry& b) {
        if (a.isDir != b.isDir) return a.isDir > b.isDir;
        return ToLowerA(a.name) < ToLowerA(b.name);
    });
    return true;
}

struct TransferCtx {
    HWND hwnd = nullptr;
    int conflictMode = -1; // -1 ask, 0 overwrite, 1 skip, 2 auto rename
    bool applyAll = false;
    int skipped = 0;
};

static std::wstring AutoRenameLocal(const std::wstring& path) {
    std::wstring dir = RemoteDirName(WideToUtf8(path)).empty() ? L"." : L"";
    size_t slash = path.find_last_of(L"\\/");
    std::wstring folder = (slash == std::wstring::npos) ? L"" : path.substr(0, slash);
    std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    size_t dot = name.find_last_of(L'.');
    std::wstring base = (dot == std::wstring::npos || dot == 0) ? name : name.substr(0, dot);
    std::wstring ext = (dot == std::wstring::npos || dot == 0) ? L"" : name.substr(dot);
    for (int i = 1; i < 10000; ++i) {
        std::wstring candName = base + L" (" + std::to_wstring(i) + L")" + ext;
        std::wstring cand = folder.empty() ? candName : JoinPathW(folder, candName);
        if (GetFileAttributesW(cand.c_str()) == INVALID_FILE_ATTRIBUTES) return cand;
    }
    (void)dir;
    return path;
}

static std::string AutoRenameRemote(LIBSSH2_SFTP* sftp, const std::string& path) {
    size_t slash = path.find_last_of('/');
    std::string folder = (slash == std::string::npos) ? "" : path.substr(0, slash + 1);
    std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
    size_t dot = name.find_last_of('.');
    std::string base = (dot == std::string::npos || dot == 0) ? name : name.substr(0, dot);
    std::string ext = (dot == std::string::npos || dot == 0) ? "" : name.substr(dot);
    for (int i = 1; i < 10000; ++i) {
        std::string cand = folder + base + " (" + std::to_string(i) + ")" + ext;
        LIBSSH2_SFTP_ATTRIBUTES a{};
        if (libssh2_sftp_stat_ex(sftp, cand.c_str(), (unsigned int)cand.size(),
                                 LIBSSH2_SFTP_STAT, &a) != 0) {
            return cand;
        }
    }
    return path;
}

static int ResolveConflict(TransferCtx& ctx, bool isUpload, const std::wstring& name,
                           uint64_t newSize, uint64_t existingSize, std::string& err) {
    if (ctx.conflictMode >= 0 && ctx.applyAll) return ctx.conflictMode;
    SftpConflictPrompt p;
    p.fileName = name;
    p.isUpload = isUpload;
    p.newSize = newSize;
    p.existingSize = existingSize;
    p.policy = ctx.conflictMode >= 0 ? ctx.conflictMode : 0;
    p.applyAll = false;
    p.cancelled = false;
    if (ctx.hwnd) SendMessageW(ctx.hwnd, WM_APP_SFTP_CONFLICT, 0, (LPARAM)&p);
    else { p.policy = 0; p.applyAll = true; }
    if (p.cancelled) {
        err = "Transfer cancelled";
        return -1;
    }
    ctx.conflictMode = p.policy;
    ctx.applyAll = p.applyAll;
    return p.policy;
}

static bool WaitIfPaused(std::atomic<bool>& running, std::atomic<bool>& cancel, std::atomic<bool>& paused) {
    while (paused.load()) {
        if (!running.load() || cancel.load()) return false;
        Sleep(50);
    }
    return running.load() && !cancel.load();
}

static bool DoDownload(LIBSSH2_SFTP* sftp, const std::string& remote, const std::wstring& local,
                       SftpResult& prog, std::function<void(const SftpResult&)> onProgress,
                       std::atomic<bool>& running, std::atomic<bool>& cancel,
                       std::atomic<bool>& paused, TransferCtx& ctx, std::string& err) {
    LIBSSH2_SFTP_HANDLE* rh = libssh2_sftp_open_ex(
        sftp, remote.c_str(), (unsigned int)remote.size(),
        LIBSSH2_FXF_READ, 0, LIBSSH2_SFTP_OPENFILE);
    if (!rh) {
        err = SftpErr(sftp, ("Cannot open remote file '" + remote + "'").c_str());
        return false;
    }
    LIBSSH2_SFTP_ATTRIBUTES attrs{};
    uint64_t total = 0;
    if (libssh2_sftp_fstat_ex(rh, &attrs, 0) == 0 && (attrs.flags & LIBSSH2_SFTP_ATTR_SIZE))
        total = attrs.filesize;

    std::wstring effLocal = local;
    DWORD ea = GetFileAttributesW(effLocal.c_str());
    if (ea != INVALID_FILE_ATTRIBUTES) {
        uint64_t existing = 0;
        if (!(ea & FILE_ATTRIBUTE_DIRECTORY)) {
            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (GetFileAttributesExW(effLocal.c_str(), GetFileExInfoStandard, &fad))
                existing = ((uint64_t)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
        }
        int pol = ResolveConflict(ctx, false, Utf8ToWide(RemoteBaseName(remote)), total, existing, err);
        if (pol < 0) { libssh2_sftp_close_handle(rh); return false; }
        if (pol == 1) { ctx.skipped++; libssh2_sftp_close_handle(rh); return true; }
        if (pol == 2) effLocal = AutoRenameLocal(effLocal);
    }

    std::wstring partPath = effLocal + L".kuba.part";
    HANDLE hf = CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        err = "Cannot create local file: " + FormatLastError(GetLastError());
        libssh2_sftp_close_handle(rh);
        return false;
    }
    LARGE_INTEGER li{};
    uint64_t resumeOff = 0;
    if (GetFileSizeEx(hf, &li)) resumeOff = (uint64_t)li.QuadPart;
    if (resumeOff > total) {
        resumeOff = 0;
        SetEndOfFile(hf);
    }
    LARGE_INTEGER zero{};
    LARGE_INTEGER pos{};
    pos.QuadPart = (LONGLONG)resumeOff;
    SetFilePointerEx(hf, pos, nullptr, FILE_BEGIN);
    if (resumeOff > 0) libssh2_sftp_seek64(rh, resumeOff);

    std::vector<char> buf(512 * 1024);
    uint64_t done = resumeOff;
    ULONGLONG lastProg = 0;
    bool ok = true;
    for (;;) {
        if (!WaitIfPaused(running, cancel, paused)) { err = "Transfer cancelled"; ok = false; break; }
        ssize_t n = libssh2_sftp_read(rh, buf.data(), buf.size());
        if (n > 0) {
            DWORD written = 0;
            if (!WriteFile(hf, buf.data(), (DWORD)n, &written, nullptr) || written != (DWORD)n) {
                err = "Write failed: " + FormatLastError(GetLastError());
                ok = false;
                break;
            }
            done += (uint64_t)n;
            ULONGLONG now = GetTickCount64();
            if (now - lastProg >= 100) {
                prog.done = done;
                prog.total = total;
                onProgress(prog);
                lastProg = now;
            }
        } else if (n == 0) {
            break;
        } else {
            err = SftpErr(sftp, "Read failed");
            ok = false;
            break;
        }
    }
    libssh2_sftp_close_handle(rh);
    CloseHandle(hf);
    if (!ok) return false;
    if (!MoveFileExW(partPath.c_str(), effLocal.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        err = "Cannot finalize downloaded file: " + FormatLastError(GetLastError());
        return false;
    }
    if (attrs.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) {
        ULONGLONG t = (ULONGLONG)attrs.mtime * 10000000ULL + 116444736000000000ULL;
        FILETIME ft{(DWORD)t, (DWORD)(t >> 32)};
        HANDLE hw = CreateFileW(effLocal.c_str(), FILE_WRITE_ATTRIBUTES,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hw != INVALID_HANDLE_VALUE) {
            SetFileTime(hw, nullptr, nullptr, &ft);
            CloseHandle(hw);
        }
    }
    return true;
}

static bool DoUpload(LIBSSH2_SFTP* sftp, const std::wstring& local, const std::string& remote,
                     SftpResult& prog, std::function<void(const SftpResult&)> onProgress,
                     std::atomic<bool>& running, std::atomic<bool>& cancel,
                     std::atomic<bool>& paused, TransferCtx& ctx, std::string& err) {
    HANDLE hf = CreateFileW(local.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        err = "Cannot open local file: " + FormatLastError(GetLastError());
        return false;
    }
    LARGE_INTEGER li{};
    uint64_t total = 0;
    if (GetFileSizeEx(hf, &li)) total = (uint64_t)li.QuadPart;

    std::string effRemote = remote;
    LIBSSH2_SFTP_ATTRIBUTES ra{};
    if (libssh2_sftp_stat_ex(sftp, effRemote.c_str(), (unsigned int)effRemote.size(),
                             LIBSSH2_SFTP_STAT, &ra) == 0) {
        int pol = ResolveConflict(ctx, true, Utf8ToWide(RemoteBaseName(effRemote)), total,
                                  (ra.flags & LIBSSH2_SFTP_ATTR_SIZE) ? ra.filesize : 0, err);
        if (pol < 0) { CloseHandle(hf); return false; }
        if (pol == 1) { ctx.skipped++; CloseHandle(hf); return true; }
        if (pol == 2) effRemote = AutoRenameRemote(sftp, effRemote);
    }

    std::string partRemote = effRemote + ".kuba.part";
    LIBSSH2_SFTP_ATTRIBUTES pa{};
    uint64_t resumeOff = 0;
    if (libssh2_sftp_stat_ex(sftp, partRemote.c_str(), (unsigned int)partRemote.size(),
                             LIBSSH2_SFTP_STAT, &pa) == 0 &&
        (pa.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISREG(pa.permissions) &&
        (pa.flags & LIBSSH2_SFTP_ATTR_SIZE)) {
        resumeOff = pa.filesize;
    }
    if (resumeOff > total) resumeOff = 0;
    unsigned long openFlags = LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT;
    if (resumeOff == 0) openFlags |= LIBSSH2_FXF_TRUNC;
    LIBSSH2_SFTP_HANDLE* rh = libssh2_sftp_open_ex(
        sftp, partRemote.c_str(), (unsigned int)partRemote.size(), openFlags, 0644, LIBSSH2_SFTP_OPENFILE);
    if (!rh) {
        err = SftpErr(sftp, ("Cannot create remote file '" + effRemote + "'").c_str());
        CloseHandle(hf);
        return false;
    }
    if (resumeOff > 0) {
        libssh2_sftp_seek64(rh, resumeOff);
        LARGE_INTEGER pos{};
        pos.QuadPart = (LONGLONG)resumeOff;
        SetFilePointerEx(hf, pos, nullptr, FILE_BEGIN);
    }

    std::vector<char> buf(512 * 1024);
    uint64_t done = resumeOff;
    ULONGLONG lastProg = 0;
    bool ok = true;
    for (;;) {
        if (!WaitIfPaused(running, cancel, paused)) { err = "Transfer cancelled"; ok = false; break; }
        DWORD nr = 0;
        if (!ReadFile(hf, buf.data(), (DWORD)buf.size(), &nr, nullptr)) {
            err = "Read failed: " + FormatLastError(GetLastError());
            ok = false;
            break;
        }
        if (nr == 0) break;
        size_t off = 0;
        while (off < nr) {
            ssize_t w = libssh2_sftp_write(rh, buf.data() + off, nr - off);
            if (w < 0) {
                err = SftpErr(sftp, "Write failed");
                ok = false;
                break;
            }
            if (w == 0) continue;
            off += (size_t)w;
        }
        if (!ok) break;
        done += nr;
        ULONGLONG now = GetTickCount64();
        if (now - lastProg >= 100) {
            prog.done = done;
            prog.total = total;
            onProgress(prog);
            lastProg = now;
        }
    }
    libssh2_sftp_close_handle(rh);
    CloseHandle(hf);
    if (!ok) return false;
    int rrc = libssh2_sftp_rename_ex(
        sftp, partRemote.c_str(), (unsigned int)partRemote.size(),
        effRemote.c_str(), (unsigned int)effRemote.size(),
        LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE);
    if (rrc != 0) {
        err = SftpErr(sftp, "Cannot finalize uploaded file");
        return false;
    }
    return true;
}

static bool EnsureRemoteDir(LIBSSH2_SFTP* sftp, const std::string& path, std::string& err) {
    if (path.empty() || path == "/" || path == ".") return true;
    LIBSSH2_SFTP_ATTRIBUTES a{};
    if (libssh2_sftp_stat_ex(sftp, path.c_str(), (unsigned int)path.size(), LIBSSH2_SFTP_STAT, &a) == 0 &&
        (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISDIR(a.permissions)) {
        return true;
    }
    if (libssh2_sftp_mkdir(sftp, path.c_str(), 0755) == 0) return true;
    if (libssh2_sftp_stat_ex(sftp, path.c_str(), (unsigned int)path.size(), LIBSSH2_SFTP_STAT, &a) == 0 &&
        (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) && LIBSSH2_SFTP_S_ISDIR(a.permissions)) {
        return true;
    }
    err = SftpErr(sftp, ("Cannot create remote folder '" + path + "'").c_str());
    return false;
}

static bool UploadTree(LIBSSH2_SFTP* sftp, const std::wstring& localDir, const std::string& remoteDir,
                       SftpResult& prog, std::function<void(const SftpResult&)> onProgress,
                       std::atomic<bool>& running, std::atomic<bool>& cancel,
                       std::atomic<bool>& paused,
                       TransferCtx& ctx, std::string& err, int depth) {
    if (depth > 32) { err = "Folder nesting is too deep"; return false; }
    if (!running.load() || cancel.load()) { err = "Transfer cancelled"; return false; }
    if (!EnsureRemoteDir(sftp, remoteDir, err)) return false;
    std::wstring pattern = JoinPathW(localDir, L"*");
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        err = "Cannot read local folder: " + FormatLastError(GetLastError());
        return false;
    }
    bool ok = true;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!running.load() || cancel.load()) { err = "Transfer cancelled"; ok = false; break; }
        std::wstring localChild = JoinPathW(localDir, fd.cFileName);
        std::string remoteChild = RemoteJoin(remoteDir, WideToUtf8(fd.cFileName));
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!UploadTree(sftp, localChild, remoteChild, prog, onProgress, running, cancel, paused, ctx, err, depth + 1)) {
                ok = false;
                break;
            }
        } else {
            prog.message = WideToUtf8(fd.cFileName);
            prog.done = 0;
            prog.total = 0;
            onProgress(prog);
            if (!DoUpload(sftp, localChild, remoteChild, prog, onProgress, running, cancel, paused, ctx, err)) {
                ok = false;
                break;
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

static bool DownloadTree(LIBSSH2_SFTP* sftp, const std::string& remoteDir, const std::wstring& localDir,
                         SftpResult& prog, std::function<void(const SftpResult&)> onProgress,
                         std::atomic<bool>& running, std::atomic<bool>& cancel,
                         std::atomic<bool>& paused,
                         TransferCtx& ctx, std::string& err, int depth) {
    if (depth > 32) { err = "Folder nesting is too deep"; return false; }
    if (!running.load() || cancel.load()) { err = "Transfer cancelled"; return false; }
    if (!CreateDirectoryW(localDir.c_str(), nullptr)) {
        DWORD e = GetLastError();
        if (e != ERROR_ALREADY_EXISTS) {
            err = "Cannot create local folder: " + FormatLastError(e);
            return false;
        }
    }
    std::vector<SftpEntry> entries;
    if (!ListDirectory(sftp, remoteDir, entries, err)) return false;
    for (auto& e : entries) {
        if (!running.load() || cancel.load()) { err = "Transfer cancelled"; return false; }
        std::string remoteChild = RemoteJoin(remoteDir, e.name);
        std::wstring localChild = JoinPathW(localDir, Utf8ToWide(e.name));
        if (e.isDir) {
            if (!DownloadTree(sftp, remoteChild, localChild, prog, onProgress, running, cancel, paused, ctx, err, depth + 1))
                return false;
        } else {
            prog.message = e.name;
            prog.done = 0;
            prog.total = e.size;
            onProgress(prog);
            if (!DoDownload(sftp, remoteChild, localChild, prog, onProgress, running, cancel, paused, ctx, err))
                return false;
        }
    }
    return true;
}

static bool DeleteTree(LIBSSH2_SFTP* sftp, const std::string& path, std::string& err, int depth) {
    if (depth > 32) { err = "Folder nesting is too deep"; return false; }
    if (path.empty() || path == "/" || path == ".") {
        err = "Refusing to delete root folder";
        return false;
    }
    std::vector<SftpEntry> entries;
    if (!ListDirectory(sftp, path, entries, err)) return false;
    for (auto& e : entries) {
        std::string child = RemoteJoin(path, e.name);
        if (e.isDir) {
            if (!DeleteTree(sftp, child, err, depth + 1)) return false;
        } else {
            if (libssh2_sftp_unlink(sftp, child.c_str()) != 0) {
                err = SftpErr(sftp, ("Cannot delete '" + child + "'").c_str());
                return false;
            }
        }
    }
    if (libssh2_sftp_rmdir(sftp, path.c_str()) != 0) {
        err = SftpErr(sftp, ("Cannot remove folder '" + path + "'").c_str());
        return false;
    }
    return true;
}

void SftpClient::run() {
    std::string err;
    SshTransport tr;
    if (!tr.connect(params_, hwnd_, err)) {
        auto r = std::make_unique<SftpResult>();
        r->type = SftpResult::Type::State;
        r->ok = false;
        r->message = err;
        postResult(std::move(r));
        running_.store(false);
        return;
    }
    libssh2_session_set_blocking(tr.sess, 1);
    LIBSSH2_SFTP* sftp = libssh2_sftp_init(tr.sess);
    if (!sftp) {
        auto r = std::make_unique<SftpResult>();
        r->type = SftpResult::Type::State;
        r->ok = false;
        r->message = "SFTP init failed: " + tr.errorMessage();
        postResult(std::move(r));
        tr.disconnect();
        running_.store(false);
        return;
    }

    // Resolve remote home directory
    char homeBuf[4096];
    memset(homeBuf, 0, sizeof(homeBuf));
    std::string home = "/";
    libssh2_sftp_realpath(sftp, ".", homeBuf, sizeof(homeBuf) - 1);
    if (homeBuf[0]) home = homeBuf;

    {
        auto r = std::make_unique<SftpResult>();
        r->type = SftpResult::Type::State;
        r->ok = true;
        r->path = home;
        r->message = "SFTP connected";
        postResult(std::move(r));
    }

    // Initial listing
    {
        auto r = std::make_unique<SftpResult>();
        r->type = SftpResult::Type::List;
        r->path = home;
        std::string lerr;
        if (ListDirectory(sftp, home, r->entries, lerr)) {
            r->ok = true;
        } else {
            r->ok = false;
            r->message = lerr;
        }
        postResult(std::move(r));
    }

    libssh2_keepalive_config(tr.sess, 1, 15);
    ULONGLONG lastKeepalive = GetTickCount64();

    auto reconnectSftp = [&]() -> bool {
        if (sftp) { libssh2_sftp_shutdown(sftp); sftp = nullptr; }
        tr.disconnect();
        std::string cerr;
        if (!tr.connect(params_, hwnd_, cerr)) {
            auto r = std::make_unique<SftpResult>();
            r->type = SftpResult::Type::State;
            r->ok = false;
            r->message = cerr;
            postResult(std::move(r));
            return false;
        }
        libssh2_session_set_blocking(tr.sess, 1);
        sftp = libssh2_sftp_init(tr.sess);
        if (!sftp) {
            std::string m = "SFTP init failed: " + tr.errorMessage();
            tr.disconnect();
            auto r = std::make_unique<SftpResult>();
            r->type = SftpResult::Type::State;
            r->ok = false;
            r->message = m;
            postResult(std::move(r));
            return false;
        }
        libssh2_keepalive_config(tr.sess, 1, 15);
        home = "/";
        char hb[4096];
        memset(hb, 0, sizeof(hb));
        libssh2_sftp_realpath(sftp, ".", hb, sizeof(hb) - 1);
        if (hb[0]) home = hb;
        auto r = std::make_unique<SftpResult>();
        r->type = SftpResult::Type::State;
        r->ok = true;
        r->path = home;
        r->message = "SFTP connected";
        postResult(std::move(r));
        return true;
    };

    auto looksLikeConnectionLost = [&](const std::string& msg) -> bool {
        if (msg.find("(status 0)") != std::string::npos) return true;
        if (msg.find("Connection") != std::string::npos || msg.find("connection") != std::string::npos ||
            msg.find("socket") != std::string::npos || msg.find("Socket") != std::string::npos) return true;
        return false;
    };

    while (running_.load()) {
        Job job;
        bool haveJob = false;
        {
            std::unique_lock<std::mutex> lock(qmutex_);
            qcv_.wait_for(lock, std::chrono::milliseconds(200), [&] {
                return !queue_.empty() || !running_.load();
            });
            if (!queue_.empty()) {
                job = queue_.front();
                queue_.pop_front();
                haveJob = true;
            }
        }
        if (!haveJob) {
            ULONGLONG now = GetTickCount64();
            if (now - lastKeepalive >= 10000) {
                int secondsToNext = 0;
                int krc = libssh2_keepalive_send(tr.sess, &secondsToNext);
                lastKeepalive = now;
                if (krc < 0) {
                    if (!reconnectSftp()) { running_.store(false); break; }
                    lastKeepalive = GetTickCount64();
                }
            }
            continue;
        }
        bool isTransfer = (job.type == Job::Upload || job.type == Job::Download || job.type == Job::DownloadDir);
        for (int attempt = 0; attempt < 2; ++attempt) {
            bool isTransfer = (job.type == Job::Upload || job.type == Job::Download || job.type == Job::DownloadDir);
    
            auto r = std::make_unique<SftpResult>();
            r->type = SftpResult::Type::Operation;
            r->path = job.remote;
            r->jobId = job.id;
            TransferCtx ctx;
            ctx.hwnd = hwnd_;
            ctx.conflictMode = job.conflictMode;
            ctx.applyAll = (job.conflictMode >= 0);
            if (isTransfer && cancelRequested_.load()) {
                r->opName = (job.type == Job::Upload) ? "Upload" :
                            (job.type == Job::Download ? "Download" : "Download folder");
                r->ok = false;
                r->message = "Transfer cancelled";
                cancelRequested_.store(false);
                postResult(std::move(r));
                continue;
            }
            if (!isTransfer) cancelRequested_.store(false);
            if (isTransfer) paused_.store(false);
            std::string opErr;
    
            auto onProgress = [&](const SftpResult& p) {
                auto pr = std::make_unique<SftpResult>(p);
                pr->type = SftpResult::Type::Progress;
                pr->sessionId = sid_;
                postResult(std::move(pr));
            };
    
            switch (job.type) {
                case Job::List: {
                    r->type = SftpResult::Type::List;
                    r->path = job.remote;
                    std::string lerr;
                    if (ListDirectory(sftp, job.remote, r->entries, lerr)) r->ok = true;
                    else { r->ok = false; r->message = lerr; }
                    break;
                }
                case Job::Download: {
                    r->opName = "Download";
                    r->message = RemoteBaseName(job.remote);
                    SftpResult prog = *r;
                    if (DoDownload(sftp, job.remote, job.local, prog, onProgress, running_, cancelRequested_, paused_, ctx, opErr)) {
                        r->ok = true;
                        r->message = "Downloaded " + RemoteBaseName(job.remote);
                    } else {
                        r->ok = false;
                        r->message = opErr;
                    }
                    if (r->ok && ctx.skipped > 0) r->message += " (skipped " + std::to_string(ctx.skipped) + ")";
                    break;
                }
                case Job::DownloadDir: {
                    r->opName = "Download folder";
                    r->message = RemoteBaseName(job.remote);
                    SftpResult prog = *r;
                    if (DownloadTree(sftp, job.remote, job.local, prog, onProgress, running_, cancelRequested_, paused_, ctx, opErr, 0)) {
                        r->ok = true;
                        r->message = "Downloaded folder " + RemoteBaseName(job.remote);
                    } else {
                        r->ok = false;
                        r->message = opErr;
                    }
                    break;
                }
                case Job::Upload: {
                    DWORD attr = GetFileAttributesW(job.local.c_str());
                    bool isDir = attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
                    r->opName = isDir ? "Upload folder" : "Upload";
                    r->message = WideToUtf8(BaseNameW(job.local));
                    SftpResult prog = *r;
                    bool ok = false;
                    if (isDir) {
                        ok = UploadTree(sftp, job.local, job.remote, prog, onProgress, running_, cancelRequested_, paused_, ctx, opErr, 0);
                        if (ok) r->message = "Uploaded folder " + WideToUtf8(BaseNameW(job.local));
                    } else {
                        ok = DoUpload(sftp, job.local, job.remote, prog, onProgress, running_, cancelRequested_, paused_, ctx, opErr);
                        if (ok) r->message = "Uploaded " + WideToUtf8(BaseNameW(job.local));
                    }
                    r->ok = ok;
                    if (!ok) r->message = opErr;
                    if (ok && ctx.skipped > 0) r->message += " (skipped " + std::to_string(ctx.skipped) + ")";
                    break;
                }
                case Job::Mkdir: {
                    r->opName = "New Folder";
                    if (libssh2_sftp_mkdir(sftp, job.remote.c_str(), 0755) == 0) {
                        r->ok = true;
                        r->message = "Folder created";
                    } else {
                        r->ok = false;
                        r->message = SftpErr(sftp, ("Cannot create folder '" + job.remote + "'").c_str());
                    }
                    break;
                }
                case Job::CreateFile: {
                    r->opName = "New File";
                    LIBSSH2_SFTP_HANDLE* fh = libssh2_sftp_open_ex(
                        sftp, job.remote.c_str(), (unsigned int)job.remote.size(),
                        LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC, 0644,
                        LIBSSH2_SFTP_OPENFILE);
                    if (fh) {
                        libssh2_sftp_close_handle(fh);
                        r->ok = true;
                        r->message = "Created " + RemoteBaseName(job.remote);
                    } else {
                        r->ok = false;
                        r->message = SftpErr(sftp, "Cannot create file");
                    }
                    break;
                }
                case Job::Remove: {
                    r->opName = "Delete";
                    bool ok;
                    if (job.isDir) {
                        ok = DeleteTree(sftp, job.remote, opErr, 0);
                    } else {
                        ok = (libssh2_sftp_unlink(sftp, job.remote.c_str()) == 0);
                        if (!ok) opErr = SftpErr(sftp, ("Cannot delete '" + job.remote + "'").c_str());
                    }
                    r->ok = ok;
                    r->message = ok ? "Deleted" : opErr;
                    break;
                }
                case Job::Rename: {
                    r->opName = "Rename";
                    int rc = libssh2_sftp_rename_ex(
                        sftp, job.remote.c_str(), (unsigned int)job.remote.size(),
                        job.remote2.c_str(), (unsigned int)job.remote2.size(),
                        LIBSSH2_SFTP_RENAME_OVERWRITE | LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE);
                    if (rc == 0) {
                        r->ok = true;
                        r->message = "Renamed";
                    } else {
                        r->ok = false;
                        r->message = SftpErr(sftp, "Rename failed");
                    }
                    break;
                }
                case Job::SetPerm: {
                    r->opName = "Permissions";
                    LIBSSH2_SFTP_ATTRIBUTES attrs{};
                    attrs.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS;
                    attrs.permissions = job.mode;
                    int rc = libssh2_sftp_setstat(sftp, job.remote.c_str(), &attrs);
                    if (rc == 0) { r->ok = true; r->message = "Permissions updated"; }
                    else { r->ok = false; r->message = SftpErr(sftp, "Cannot change permissions"); }
                    break;
                }
            }
            bool lost = !r->ok && attempt == 0 && looksLikeConnectionLost(r->message);
            if (lost) {
                if (reconnectSftp()) {
                    lastKeepalive = GetTickCount64();
                    continue;
                }
                postResult(std::move(r));
                running_.store(false);
                if (sftp) { libssh2_sftp_shutdown(sftp); sftp = nullptr; }
                tr.disconnect();
                return;
            }
            postResult(std::move(r));
            break;
        }
        if (isTransfer) cancelRequested_.store(false);
    }

    // Fast shutdown: do not wait on blocking close/disconnect during reconnect/tab close.
    if (tr.sess) libssh2_session_set_blocking(tr.sess, 0);
    if (sftp) { libssh2_sftp_shutdown(sftp); sftp = nullptr; }
    tr.disconnect();
    {
        auto r = std::make_unique<SftpResult>();
        r->type = SftpResult::Type::State;
        r->ok = false;
        r->message = "SFTP disconnected";
        postResult(std::move(r));
    }
    running_.store(false);
}
