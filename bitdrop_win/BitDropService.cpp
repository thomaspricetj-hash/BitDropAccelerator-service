#include <windows.h>
#include <strsafe.h>

SERVICE_STATUS        g_ServiceStatus = { 0 };
SERVICE_STATUS_HANDLE g_StatusHandle  = nullptr;

HANDLE                g_StopEvent     = nullptr;
HANDLE                g_WorkerThread  = nullptr;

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
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH))
        {
            wchar_t* dot = wcsrchr(exePath, L'.');
            if (dot)
                StringCchCopyW(dot, MAX_PATH - (dot - exePath), L".log");
            StringCchCopyW(g_LogPath, MAX_PATH, exePath);
        }
        else
        {
            LeaveCriticalSection(&g_LogLock);
            return;
        }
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

    if (hFile == INVALID_HANDLE_VALUE)
    {
        LeaveCriticalSection(&g_LogLock);
        return;
    }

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
    int msgLen = 0;
    if (prefixLen > 0)
        msgLen = _vsnwprintf_s(buffer + prefixLen,
                               _countof(buffer) - prefixLen,
                               _TRUNCATE,
                               fmt,
                               args);
    va_end(args);

    if (msgLen < 0)
    {
        CloseHandle(hFile);
        LeaveCriticalSection(&g_LogLock);
        return;
    }

    int totalLen = prefixLen + msgLen;
    if (totalLen > 0)
    {
        DWORD bytesWritten = 0;
        WriteFile(hFile, buffer, totalLen * sizeof(wchar_t), &bytesWritten, nullptr);
        WriteFile(hFile, L"\r\n", 2 * sizeof(wchar_t), &bytesWritten, nullptr);
    }

    CloseHandle(hFile);
    LeaveCriticalSection(&g_LogLock);
}

// ---------------------------------------------------------
// Real BitDrop-style logic: directory watcher
// ---------------------------------------------------------

// Change this to the directory you want BitDrop to watch.
static const wchar_t* WATCH_PATH = L"C:\\BitDropWatch";

DWORD WINAPI WorkerThreadProc(LPVOID)
{
    LogMessage(L"Worker thread started (PID=%lu)", GetCurrentProcessId());
    LogMessage(L"Watching directory: %s", WATCH_PATH);

    // Ensure directory exists (best-effort).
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
        LogMessage(L"CreateFileW on watch dir failed (err=%lu)", GetLastError());
        return 1;
    }

    BYTE buffer[16 * 1024];
    OVERLAPPED ov = {};
    HANDLE hIoEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!hIoEvent)
    {
        LogMessage(L"CreateEventW for I/O failed (err=%lu)", GetLastError());
        CloseHandle(hDir);
        return 1;
    }
    ov.hEvent = hIoEvent;

    HANDLE waitHandles[2] = { g_StopEvent, hIoEvent };

    auto queue_read = [&]() -> bool
    {
        ResetEvent(hIoEvent);
        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = hIoEvent;

        BOOL ok = ReadDirectoryChangesW(
            hDir,
            buffer,
            sizeof(buffer),
            TRUE, // watch subtree
            FILE_NOTIFY_CHANGE_FILE_NAME |
            FILE_NOTIFY_CHANGE_DIR_NAME  |
            FILE_NOTIFY_CHANGE_SIZE      |
            FILE_NOTIFY_CHANGE_LAST_WRITE,
            nullptr,
            &ov,
            nullptr
        );

        if (!ok)
        {
            LogMessage(L"ReadDirectoryChangesW failed (err=%lu)", GetLastError());
            return false;
        }
        return true;
    };

    if (!queue_read())
    {
        CloseHandle(hIoEvent);
        CloseHandle(hDir);
        return 1;
    }

    bool running = true;

    while (running)
    {
        DWORD wait = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);

        if (wait == WAIT_OBJECT_0) // g_StopEvent
        {
            LogMessage(L"Worker received stop event");
            running = false;
            break;
        }
        else if (wait == WAIT_OBJECT_0 + 1) // I/O event
        {
            DWORD bytes = 0;
            if (!GetOverlappedResult(hDir, &ov, &bytes, FALSE))
            {
                DWORD err = GetLastError();
                if (err == ERROR_OPERATION_ABORTED)
                {
                    LogMessage(L"Overlapped I/O aborted (likely shutdown)");
                    running = false;
                    break;
                }
                LogMessage(L"GetOverlappedResult failed (err=%lu)", err);
                running = false;
                break;
            }

            // Process notifications
            BYTE* ptr = buffer;
            while (true)
            {
                FILE_NOTIFY_INFORMATION* fni = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(ptr);

                int nameLen = fni->FileNameLength / sizeof(WCHAR);
                wchar_t nameBuf[MAX_PATH];
                int copyLen = (nameLen < MAX_PATH - 1) ? nameLen : (MAX_PATH - 1);
                wcsncpy_s(nameBuf, fni->FileName, copyLen);
                nameBuf[copyLen] = L'\0';

                const wchar_t* action = L"UNKNOWN";
                switch (fni->Action)
                {
                case FILE_ACTION_ADDED:            action = L"ADDED"; break;
                case FILE_ACTION_REMOVED:          action = L"REMOVED"; break;
                case FILE_ACTION_MODIFIED:         action = L"MODIFIED"; break;
                case FILE_ACTION_RENAMED_OLD_NAME: action = L"RENAMED_OLD_NAME"; break;
                case FILE_ACTION_RENAMED_NEW_NAME: action = L"RENAMED_NEW_NAME"; break;
                }

                // ---- REAL BITDROP HOOK POINT ----
                // Here is where you plug in:
                //  - hashing
                //  - indexing
                //  - compression
                //  - sync to remote
                //  - metadata updates
                LogMessage(L"Change: %s -> %s", action, nameBuf);

                if (fni->NextEntryOffset == 0)
                    break;

                ptr += fni->NextEntryOffset;
            }

            // Re-arm the watcher
            if (!queue_read())
            {
                running = false;
                break;
            }
        }
        else
        {
            LogMessage(L"WaitForMultipleObjects failed (err=%lu)", GetLastError());
            running = false;
            break;
        }
    }

    CancelIoEx(hDir, &ov);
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
    switch (ctrl)
    {
    case SERVICE_CONTROL_STOP:
        LogMessage(L"ServiceCtrlHandler: STOP received");

        g_ServiceStatus.dwCurrentState = SERVICE_STOP_PENDING;
        g_ServiceStatus.dwCheckPoint++;
        g_ServiceStatus.dwWaitHint = 10 * 1000;
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

        if (g_StopEvent)
            SetEvent(g_StopEvent);
        break;

    case SERVICE_CONTROL_SHUTDOWN:
        LogMessage(L"ServiceCtrlHandler: SHUTDOWN received");

        g_ServiceStatus.dwCurrentState = SERVICE_STOP_PENDING;
        g_ServiceStatus.dwCheckPoint++;
        g_ServiceStatus.dwWaitHint = 10 * 1000;
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

        if (g_StopEvent)
            SetEvent(g_StopEvent);
        break;

    default:
        break;
    }
}

// ---------------------------------------------------------
// Service main
// ---------------------------------------------------------

void WINAPI ServiceMain(DWORD argc, LPWSTR* argv)
{
    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);

    InitializeCriticalSection(&g_LogLock);
    LogMessage(L"ServiceMain entered");

    g_ServiceStatus.dwServiceType             = SERVICE_WIN32_OWN_PROCESS;
    g_ServiceStatus.dwCurrentState            = SERVICE_START_PENDING;
    g_ServiceStatus.dwControlsAccepted        = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;
    g_ServiceStatus.dwWin32ExitCode           = 0;
    g_ServiceStatus.dwServiceSpecificExitCode = 0;
    g_ServiceStatus.dwCheckPoint              = 0;
    g_ServiceStatus.dwWaitHint                = 10 * 1000;

    g_StatusHandle = RegisterServiceCtrlHandlerW(L"BitDropService", ServiceCtrlHandler);
    if (!g_StatusHandle)
    {
        DeleteCriticalSection(&g_LogLock);
        return;
    }

    g_StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_StopEvent)
    {
        g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
        g_ServiceStatus.dwWin32ExitCode = GetLastError();
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
        DeleteCriticalSection(&g_LogLock);
        return;
    }

    g_WorkerThread = CreateThread(nullptr, 0, WorkerThreadProc, nullptr, 0, nullptr);
    if (!g_WorkerThread)
    {
        g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
        g_ServiceStatus.dwWin32ExitCode = GetLastError();
        SetServiceStatus(g_StatusHandle, &g_ServiceStatus);
        CloseHandle(g_StopEvent);
        g_StopEvent = nullptr;
        DeleteCriticalSection(&g_LogLock);
        return;
    }

    g_ServiceStatus.dwCurrentState = SERVICE_RUNNING;
    g_ServiceStatus.dwCheckPoint   = 0;
    g_ServiceStatus.dwWaitHint     = 0;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    LogMessage(L"Service is now RUNNING");

    WaitForSingleObject(g_StopEvent, INFINITE);

    LogMessage(L"Stop event signaled, waiting for worker thread");
    WaitForSingleObject(g_WorkerThread, 15 * 1000);

    CloseHandle(g_WorkerThread);
    g_WorkerThread = nullptr;

    CloseHandle(g_StopEvent);
    g_StopEvent = nullptr;

    g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
    g_ServiceStatus.dwCheckPoint   = 0;
    g_ServiceStatus.dwWaitHint     = 0;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    LogMessage(L"Service stopped cleanly");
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



