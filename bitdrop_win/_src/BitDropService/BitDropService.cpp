
#include <windows.h>
#include <strsafe.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <sstream>
#include <fstream>

#pragma comment(lib, "advapi32.lib")

SERVICE_STATUS        g_ServiceStatus = { 0 };
SERVICE_STATUS_HANDLE g_StatusHandle = nullptr;

HANDLE                g_StopEvent = nullptr;
HANDLE                g_WorkerThread = nullptr;

CRITICAL_SECTION      g_LogLock;
wchar_t               g_LogPath[MAX_PATH] = { 0 };

// ---------------------------------------------------------
// Logging
// ---------------------------------------------------------

void LogMessage(const wchar_t* fmt, ...)
{
    EnterCriticalSection(&g_LogLock);

    if (g_LogPath[0] == L'\0')
    {
        wchar_t exePath[MAX_PATH] = { 0 };
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        wchar_t* dot = wcsrchr(exePath, L'.');
        if (dot)
            StringCchCopyW(dot, MAX_PATH - (dot - exePath), L".log");
        StringCchCopyW(g_LogPath, MAX_PATH, exePath);
    }

    HANDLE hFile = CreateFileW(
        g_LogPath,
        FILE_APPEND_DATA,
        FILE_SHARE_READ,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );

    if (hFile != INVALID_HANDLE_VALUE)
    {
        wchar_t buffer[2048];
        SYSTEMTIME st;
        GetLocalTime(&st);

        int prefixLen = swprintf_s(
            buffer,
            L"[%04u-%02u-%02u %02u:%02u:%02u] ",
            st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond
        );

        va_list args;
        va_start(args, fmt);
        int msgLen = _vsnwprintf_s(buffer + prefixLen,
            _countof(buffer) - prefixLen,
            _TRUNCATE,
            fmt,
            args);
        va_end(args);

        if (msgLen >= 0)
        {
            int totalLen = prefixLen + msgLen;
            DWORD bytesWritten = 0;
            WriteFile(hFile, buffer, totalLen * sizeof(wchar_t), &bytesWritten, nullptr);
            WriteFile(hFile, L"\r\n", 2 * sizeof(wchar_t), &bytesWritten, nullptr);
        }

        CloseHandle(hFile);
    }

    LeaveCriticalSection(&g_LogLock);
}

// ---------------------------------------------------------
// SHA-256 hashing
// ---------------------------------------------------------

bool ComputeSha256File(const wchar_t* path, wchar_t* outHex, size_t outHexLen)
{
    HANDLE hFile = CreateFileW(
        path,
        GENERIC_READ,
        FILE_SHARE_READ,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (hFile == INVALID_HANDLE_VALUE)
        return false;

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;

    if (!CryptAcquireContextW(&hProv, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
    {
        CloseHandle(hFile);
        return false;
    }

    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash))
    {
        CryptReleaseContext(hProv, 0);
        CloseHandle(hFile);
        return false;
    }

    BYTE buffer[64 * 1024];
    DWORD bytesRead = 0;

    while (ReadFile(hFile, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead > 0)
    {
        if (!CryptHashData(hHash, buffer, bytesRead, 0))
        {
            CryptDestroyHash(hHash);
            CryptReleaseContext(hProv, 0);
            CloseHandle(hFile);
            return false;
        }
    }

    BYTE hash[32];
    DWORD hashLen = sizeof(hash);

    if (!CryptGetHashParam(hHash, HP_HASHVAL, hash, &hashLen, 0))
    {
        CryptDestroyHash(hHash);
        CryptReleaseContext(hProv, 0);
        CloseHandle(hFile);
        return false;
    }

    static const wchar_t* hex = L"0123456789abcdef";

    for (DWORD i = 0; i < hashLen; ++i)
    {
        outHex[i * 2] = hex[(hash[i] >> 4) & 0xF];
        outHex[i * 2 + 1] = hex[hash[i] & 0xF];
    }
    outHex[hashLen * 2] = L'\0';

    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);
    CloseHandle(hFile);
    return true;
}

// ---------------------------------------------------------
// Python IPC: call BPCXUltraCompressor
// ---------------------------------------------------------

bool RunPythonCompressor(const std::wstring& filePath,
    std::wstring& outCompressedPath,
    std::wstring& outJsonMeta)
{
    wchar_t cmd[2048];
    swprintf_s(
        cmd,
        L"python \"C:\\BitDrop\\compress_worker.py\" \"%s\"",
        filePath.c_str()
    );

    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE hRead, hWrite;

    if (!CreatePipe(&hRead, &hWrite, &sa, 0))
        return false;

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(
        nullptr,
        cmd,
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi))
    {
        CloseHandle(hRead);
        CloseHandle(hWrite);
        return false;
    }

    CloseHandle(hWrite);

    std::string output;
    char buffer[4096];
    DWORD bytesRead = 0;

    while (ReadFile(hRead, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead > 0)
        output.append(buffer, bytesRead);

    CloseHandle(hRead);

    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    // Expect JSON output from Python
    std::wstring wout(output.begin(), output.end());
    outJsonMeta = wout;

    // Extract compressed path from JSON
    size_t pos = wout.find(L"\"compressed_path\":");
    if (pos != std::wstring::npos)
    {
        size_t start = wout.find(L"\"", pos + 18);
        size_t end = wout.find(L"\"", start + 1);
        if (start != std::wstring::npos && end != std::wstring::npos)
            outCompressedPath = wout.substr(start + 1, end - start - 1);
    }

    return true;
}

// ---------------------------------------------------------
// Directory watcher + BitDrop pipeline
// ---------------------------------------------------------

static const wchar_t* WATCH_PATH = L"C:\\BitDropWatch";

DWORD WINAPI WorkerThreadProc(LPVOID)
{
    LogMessage(L"Worker thread started");
    CreateDirectoryW(WATCH_PATH, nullptr);

    HANDLE hDir = CreateFileW(
        WATCH_PATH,
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr
    );

    if (hDir == INVALID_HANDLE_VALUE)
    {
        LogMessage(L"Failed to open watch directory");
        return 1;
    }

    BYTE buffer[16 * 1024];
    OVERLAPPED ov{};
    HANDLE hIoEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ov.hEvent = hIoEvent;

    HANDLE waitHandles[2] = { g_StopEvent, hIoEvent };

    auto queue_read = [&]() -> bool
        {
            ResetEvent(hIoEvent);
            ZeroMemory(&ov, sizeof(ov));
            ov.hEvent = hIoEvent;

            return ReadDirectoryChangesW(
                hDir,
                buffer,
                sizeof(buffer),
                TRUE,
                FILE_NOTIFY_CHANGE_FILE_NAME |
                FILE_NOTIFY_CHANGE_LAST_WRITE,
                nullptr,
                &ov,
                nullptr
            );
        };

    if (!queue_read())
        return 1;

    bool running = true;

    while (running)
    {
        DWORD wait = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);

        if (wait == WAIT_OBJECT_0)
        {
            running = false;
            break;
        }
        else if (wait == WAIT_OBJECT_0 + 1)
        {
            DWORD bytes = 0;
            if (!GetOverlappedResult(hDir, &ov, &bytes, FALSE))
                break;

            BYTE* ptr = buffer;

            while (true)
            {
                FILE_NOTIFY_INFORMATION* fni = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(ptr);

                wchar_t nameBuf[MAX_PATH];
                int nameLen = fni->FileNameLength / sizeof(WCHAR);
                wcsncpy_s(nameBuf, fni->FileName, nameLen);
                nameBuf[nameLen] = L'\0';

                wchar_t fullPath[MAX_PATH];
                swprintf_s(fullPath, L"%s\\%s", WATCH_PATH, nameBuf);

                LogMessage(L"Change detected: %s", fullPath);

                wchar_t shaHex[65];
                if (ComputeSha256File(fullPath, shaHex, _countof(shaHex)))
                    LogMessage(L"SHA256: %s", shaHex);

                std::wstring compressedPath;
                std::wstring jsonMeta;

                if (RunPythonCompressor(fullPath, compressedPath, jsonMeta))
                {
                    LogMessage(L"Compressed: %s", compressedPath.c_str());
                    LogMessage(L"Meta: %s", jsonMeta.c_str());
                }
                else
                {
                    LogMessage(L"Compression failed");
                }

                if (fni->NextEntryOffset == 0)
                    break;

                ptr += fni->NextEntryOffset;
            }

            if (!queue_read())
                break;
        }
    }

    CloseHandle(hIoEvent);
    CloseHandle(hDir);

    LogMessage(L"Worker thread exiting");
    return 0;
}

// ---------------------------------------------------------
// Service control handler
// ---------------------------------------------------------

void WINAPI ServiceCtrlHandler(DWORD ctrl)
{
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN)
    {
        g_ServiceStatus.dwCurrentState = SERVICE_STOP_PENDING;
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
        SetEvent(g_StopEvent);
    }
}

// ---------------------------------------------------------
// Service main
// ---------------------------------------------------------

void WINAPI ServiceMain(DWORD, LPWSTR*)
{
    InitializeCriticalSection(&g_LogLock);

    g_ServiceStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_ServiceStatus.dwCurrentState = SERVICE_START_PENDING;
    g_ServiceStatus.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;

    g_StatusHandle = RegisterServiceCtrlHandlerW(L"BitDropService", ServiceCtrlHandler);

    g_StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_WorkerThread = CreateThread(nullptr, 0, WorkerThreadProc, nullptr, 0, nullptr);

    g_ServiceStatus.dwCurrentState = SERVICE_RUNNING;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    WaitForSingleObject(g_StopEvent, INFINITE);
    WaitForSingleObject(g_WorkerThread, 15000);

    g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    DeleteCriticalSection(&g_LogLock);
}

// ---------------------------------------------------------
// Entry point
// ---------------------------------------------------------

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    SERVICE_TABLE_ENTRYW ServiceTable[] =
    {
        { (LPWSTR)L"BitDropService", ServiceMain },
        { nullptr, nullptr }
    };

    StartServiceCtrlDispatcherW(ServiceTable);
    return 0;
}
