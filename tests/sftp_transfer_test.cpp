#include "common.h"
#include "ssh_client.h"
#include "sftp_client.h"
#include <cstdio>
#include <fstream>

static std::vector<SftpResult> g_results;
static int gConflictPolicy = 0;

static LRESULT CALLBACK SinkProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_APP_HOSTKEY_PROMPT) {
        auto* hp = (HostKeyPrompt*)lParam;
        if (hp) hp->accepted = true;
        return 0;
    }
    if (msg == WM_APP_SFTP_CONFLICT) {
        auto* cp = (SftpConflictPrompt*)lParam;
        if (cp) { cp->policy = gConflictPolicy; cp->applyAll = true; }
        return 0;
    }
    if (msg == WM_APP_SFTP_RESULT) {
        std::unique_ptr<SftpResult> r((SftpResult*)lParam);
        if (r) g_results.push_back(*r);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static bool WaitResult(std::function<bool(const SftpResult&)> pred, SftpResult& out, int timeoutMs = 15000) {
    ULONGLONG start = GetTickCount64();
    while (GetTickCount64() - start < (ULONGLONG)timeoutMs) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        for (auto it = g_results.begin(); it != g_results.end(); ++it) {
            if (pred(*it)) {
                out = *it;
                g_results.erase(it);
                return true;
            }
        }
        Sleep(20);
    }
    return false;
}

static void ListPending() {
    for (auto& r : g_results) {
        printf("  pending result type=%d ok=%d path=%s msg=%s\n", (int)r.type, (int)r.ok,
               r.path.c_str(), r.message.c_str());
    }
}

static bool WriteFileAll(const std::wstring& path, const std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    bool ok = data.empty() || (WriteFile(h, data.data(), (DWORD)data.size(), &wr, nullptr) && wr == data.size());
    CloseHandle(h);
    return ok;
}

static bool ReadFileAll(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    out.resize((size_t)sz.QuadPart);
    DWORD rd = 0;
    if (!out.empty()) ReadFile(h, out.data(), (DWORD)out.size(), &rd, nullptr);
    CloseHandle(h);
    out.resize(rd);
    return true;
}

int wmain() {
    g_hInst = GetModuleHandleW(nullptr);
    InitNetwork();
    WNDCLASSW wc{};
    wc.lpfnWndProc = SinkProc;
    wc.hInstance = g_hInst;
    wc.lpszClassName = L"GobaSftpSink";
    RegisterClassW(&wc);
    HWND sink = CreateWindowExW(0, L"GobaSftpSink", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_hInst, nullptr);
    if (!sink) { printf("FAIL sink window\n"); return 1; }

    auto envStr = [](const char* name) -> std::string {
        char buf[512];
        buf[0] = 0;
        DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
        return n > 0 ? std::string(buf, n) : std::string();
    };
    auto envInt = [&](const char* name, int def) -> int {
        std::string v = envStr(name);
        return v.empty() ? def : atoi(v.c_str());
    };
    SshParams p;
    p.host = envStr("KUBA_TEST_HOST").empty() ? "127.0.0.1" : envStr("KUBA_TEST_HOST");
    p.port = envInt("KUBA_TEST_PORT", 2222);
    p.user = "test";
    p.password = "test";
    p.hostKeyId = L"127.0.0.1:2201";
    p.knownFp = "";
    p.proxyType = envInt("KUBA_TEST_PROXY_TYPE", 0);
    p.proxyHost = envStr("KUBA_TEST_PROXY_HOST");
    p.proxyPort = envInt("KUBA_TEST_PROXY_PORT", 0);
    p.proxyUser = envStr("KUBA_TEST_PROXY_USER");
    p.proxyPass = envStr("KUBA_TEST_PROXY_PASS");
    p.useJump = envInt("KUBA_TEST_JUMP", 0) != 0;
    p.jumpHost = envStr("KUBA_TEST_JUMP_HOST");
    p.jumpPort = envInt("KUBA_TEST_JUMP_PORT", 22);
    p.jumpUser = envStr("KUBA_TEST_JUMP_USER");
    p.jumpPassword = envStr("KUBA_TEST_JUMP_PASS");

    SftpClient client(sink, 42, p);
    client.start();

    SftpResult r;
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::State && x.ok; }, r)) {
        printf("FAIL: no SFTP state connected\n"); ListPending(); return 1;
    }
    printf("OK: SFTP connected, home=%s\n", r.path.c_str());

    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::List; }, r) || !r.ok) {
        printf("FAIL: initial list: %s\n", r.message.c_str()); return 1;
    }
    printf("OK: initial list path=%s entries=%zu\n", r.path.c_str(), r.entries.size());

    client.mkdir("/testdir");
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "New Folder"; }, r) || !r.ok) {
        printf("FAIL: mkdir: %s\n", r.message.c_str()); return 1;
    }
    printf("OK: mkdir\n");

    const std::wstring srcLocal = L"D:\\tmp\\goba_upload_src.txt";
    const std::wstring dstLocal = L"D:\\tmp\\goba_download_dst.txt";
    const std::string content = "Upload UTF-8 test: \xE4\xB8\xAD\xE6\x96\x87 abc 12345\n";
    {
        HANDLE h = CreateFileW(srcLocal.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) { printf("FAIL create src\n"); return 1; }
        DWORD wr = 0;
        WriteFile(h, content.data(), (DWORD)content.size(), &wr, nullptr);
        CloseHandle(h);
    }

    // remote file name with Chinese characters: 上传文件.txt
    std::string remoteName = "/testdir/\xE4\xB8\x8A\xE4\xBC\xA0\xE6\x96\x87\xE4\xBB\xB6.txt";
    client.upload(srcLocal, remoteName);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload"; }, r) || !r.ok) {
        printf("FAIL: upload: %s\n", r.message.c_str()); return 1;
    }
    printf("OK: upload (%s)\n", r.message.c_str());

    std::wstring diskPath = L"D:\\tmp\\kuba_sftp_root\\testdir\\\x4E0A\x4F20\x6587\x4EF6.txt";
    std::string diskContent;
    if (!ReadFileAll(diskPath, diskContent) || diskContent != content) {
        printf("FAIL: uploaded file content mismatch at disk, len=%zu\n", diskContent.size());
        return 1;
    }
    printf("OK: uploaded file verified on server disk\n");

    client.download(remoteName, dstLocal);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Download"; }, r) || !r.ok) {
        printf("FAIL: download: %s\n", r.message.c_str()); return 1;
    }
    std::string dlContent;
    if (!ReadFileAll(dstLocal, dlContent) || dlContent != content) {
        printf("FAIL: downloaded file content mismatch len=%zu\n", dlContent.size());
        return 1;
    }
    printf("OK: download verified\n");

    client.rename(remoteName, "/testdir/renamed.txt");
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Rename"; }, r) || !r.ok) {
        printf("FAIL: rename: %s\n", r.message.c_str()); return 1;
    }
    std::string tmp;
    if (!ReadFileAll(L"D:\\tmp\\kuba_sftp_root\\testdir\\renamed.txt", tmp)) {
        printf("FAIL: renamed file not on disk\n"); return 1;
    }
    printf("OK: rename verified\n");

    client.list("/testdir");
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::List && x.path == "/testdir"; }, r) || !r.ok || r.entries.size() != 1 ||
        r.entries[0].name != "renamed.txt") {
        printf("FAIL: list after rename\n"); return 1;
    }
    printf("OK: list after rename=%s\n", r.entries[0].name.c_str());

    client.remove("/testdir/renamed.txt", false);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Delete"; }, r) || !r.ok) {
        printf("FAIL: remove file: %s\n", r.message.c_str()); return 1;
    }
    printf("OK: remove file\n");

    client.remove("/testdir", true);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Delete"; }, r) || !r.ok) {
        printf("FAIL: remove dir: %s\n", r.message.c_str()); return 1;
    }
    printf("OK: remove dir\n");

    // ---- Recursive folder upload / download and cancel ----
    std::wstring pidStr = std::to_wstring(GetCurrentProcessId());
    std::wstring srcDir = L"D:\\tmp\\goba_rec_src_" + pidStr;
    std::wstring dstDir = L"D:\\tmp\\goba_rec_dst_" + pidStr;
    std::string remoteDir = "/rec_" + WideToUtf8(pidStr);
    CreateDirectoryW(srcDir.c_str(), nullptr);
    CreateDirectoryW(JoinPathW(srcDir, L"sub1").c_str(), nullptr);
    CreateDirectoryW(JoinPathW(srcDir, L"sub2").c_str(), nullptr);
    WriteFileAll(JoinPathW(srcDir, L"root.txt"), "ROOT");
    WriteFileAll(JoinPathW(JoinPathW(srcDir, L"sub1"), L"a.txt"), "AAA");
    WriteFileAll(JoinPathW(JoinPathW(srcDir, L"sub2"), L"b.txt"), "BBB");
    client.upload(srcDir, remoteDir);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload folder"; }, r, 20000) || !r.ok) {
        printf("FAIL: recursive upload: %s\n", r.message.c_str()); return 1;
    }
    std::string diskTmp;
    std::wstring remoteDiskBase = L"D:\\tmp\\kuba_sftp_root\\rec_" + pidStr;
    if (!ReadFileAll(JoinPathW(JoinPathW(remoteDiskBase, L"sub1"), L"a.txt"), diskTmp) || diskTmp != "AAA" ||
        !ReadFileAll(JoinPathW(JoinPathW(remoteDiskBase, L"sub2"), L"b.txt"), diskTmp) || diskTmp != "BBB" ||
        !ReadFileAll(JoinPathW(remoteDiskBase, L"root.txt"), diskTmp) || diskTmp != "ROOT") {
        printf("FAIL: recursive upload disk verification\n"); return 1;
    }
    printf("OK: recursive upload\n");

    client.downloadDir(remoteDir, dstDir);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Download folder"; }, r, 20000) || !r.ok) {
        printf("FAIL: recursive download: %s\n", r.message.c_str()); return 1;
    }
    if (!ReadFileAll(JoinPathW(JoinPathW(dstDir, L"sub1"), L"a.txt"), diskTmp) || diskTmp != "AAA" ||
        !ReadFileAll(JoinPathW(JoinPathW(dstDir, L"sub2"), L"b.txt"), diskTmp) || diskTmp != "BBB" ||
        !ReadFileAll(JoinPathW(dstDir, L"root.txt"), diskTmp) || diskTmp != "ROOT") {
        printf("FAIL: recursive download verification\n"); return 1;
    }
    printf("OK: recursive download\n");

    std::wstring bigPath = L"D:\\tmp\\goba_big_" + pidStr + L".bin";
    {
        HANDLE h = CreateFileW(bigPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        std::vector<char> chunk(1024 * 1024, 0x5A);
        for (int i = 0; i < 16 && h != INVALID_HANDLE_VALUE; ++i) {
            DWORD wr = 0;
            WriteFile(h, chunk.data(), (DWORD)chunk.size(), &wr, nullptr);
        }
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    client.upload(bigPath, "/bigcancel.bin");
    client.cancel();
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload"; }, r, 10000) || r.ok || r.message != "Transfer cancelled") {
        printf("FAIL: cancel: ok=%d msg=%s\n", (int)r.ok, r.message.c_str()); return 1;
    }
    printf("OK: cancel transfer\n");

    // ---- Conflict handling: auto rename / skip / overwrite ----
    std::wstring conflictLocalSrc = L"D:\\tmp\\kuba_conflict_src.txt";
    WriteFileAll(conflictLocalSrc, "NEW_AUTO\n");
    gConflictPolicy = 2;
    client.upload(conflictLocalSrc, "/exists.txt");
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload"; }, r) || !r.ok) {
        printf("FAIL: conflict auto-rename upload: %s\n", r.message.c_str()); return 1;
    }
    std::string tmpc;
    if (!ReadFileAll(L"D:\\tmp\\kuba_sftp_root\\exists.txt", tmpc) || tmpc != "OLD_REMOTE\n" ||
        !ReadFileAll(L"D:\\tmp\\kuba_sftp_root\\exists (1).txt", tmpc) || tmpc != "NEW_AUTO\n") {
        printf("FAIL: conflict auto-rename result\n"); return 1;
    }
    printf("OK: conflict auto rename\n");

    WriteFileAll(conflictLocalSrc, "SKIP_CONTENT\n");
    gConflictPolicy = 1;
    client.upload(conflictLocalSrc, "/exists.txt");
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload"; }, r) || !r.ok ||
        r.message.find("skipped") == std::string::npos) {
        printf("FAIL: conflict skip: ok=%d msg=%s\n", (int)r.ok, r.message.c_str()); return 1;
    }
    if (!ReadFileAll(L"D:\\tmp\\kuba_sftp_root\\exists.txt", tmpc) || tmpc != "OLD_REMOTE\n") {
        printf("FAIL: conflict skip modified file\n"); return 1;
    }
    printf("OK: conflict skip\n");

    WriteFileAll(conflictLocalSrc, "OVERWRITE\n");
    gConflictPolicy = 0;
    client.upload(conflictLocalSrc, "/exists.txt");
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload"; }, r) || !r.ok) {
        printf("FAIL: conflict overwrite\n"); return 1;
    }
    if (!ReadFileAll(L"D:\\tmp\\kuba_sftp_root\\exists.txt", tmpc) || tmpc != "OVERWRITE\n") {
        printf("FAIL: conflict overwrite content\n"); return 1;
    }
    printf("OK: conflict overwrite\n");

    // ---- Recursive delete ----
    std::string delRemote = "/delrec_" + WideToUtf8(pidStr);
    client.upload(srcDir, delRemote);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Upload folder"; }, r, 20000) || !r.ok) {
        printf("FAIL: prep recursive delete upload: %s\n", r.message.c_str()); return 1;
    }
    client.remove(delRemote, true);
    if (!WaitResult([](const SftpResult& x) { return x.type == SftpResult::Type::Operation && x.opName == "Delete"; }, r, 20000) || !r.ok) {
        printf("FAIL: recursive delete: %s\n", r.message.c_str()); return 1;
    }
    std::wstring delDisk = L"D:\\tmp\\kuba_sftp_root\\delrec_" + pidStr;
    if (GetFileAttributesW(delDisk.c_str()) != INVALID_FILE_ATTRIBUTES) {
        printf("FAIL: recursive delete left folder on disk\n"); return 1;
    }
    printf("OK: recursive delete\n");

    client.stop();
    DestroyWindow(sink);
    printf("SFTP_TRANSFER_TEST_PASS\n");
    return 0;
}
