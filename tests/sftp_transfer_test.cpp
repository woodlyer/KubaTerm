#include "common.h"
#include "ssh_client.h"
#include "sftp_client.h"
#include <cstdio>
#include <fstream>

static std::vector<SftpResult> g_results;

static LRESULT CALLBACK SinkProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_APP_HOSTKEY_PROMPT) {
        auto* hp = (HostKeyPrompt*)lParam;
        if (hp) hp->accepted = true;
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

    SshParams p;
    p.host = "127.0.0.1";
    p.port = 2222;
    p.user = "test";
    p.password = "test";
    p.hostKeyId = L"127.0.0.1:2222";
    p.knownFp = "";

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

    std::wstring diskPath = L"D:\\tmp\\goba_sftp_root\\testdir\\\x4E0A\x4F20\x6587\x4EF6.txt";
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
    if (!ReadFileAll(L"D:\\tmp\\goba_sftp_root\\testdir\\renamed.txt", tmp)) {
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

    client.stop();
    DestroyWindow(sink);
    printf("SFTP_TRANSFER_TEST_PASS\n");
    return 0;
}
