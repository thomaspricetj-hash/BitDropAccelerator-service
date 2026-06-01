#include <windows.h>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>
#include <iostream>

#pragma comment(lib, "advapi32.lib")

// ------------------------------------------------------------
// GLOBALS
// ------------------------------------------------------------
SERVICE_STATUS_HANDLE g_ServiceStatusHandle = nullptr;
std::atomic<bool> g_Running = false;
std::wstring g_ServiceName = L"BitDropAccelerator";

// Where we log from the service side
const std::wstring LOG_PATH = L"C:\\BitDropAccelerated\\accelerator.log";

// Directory to scan for candidate files to compress.
// You can change this to whatever you want BitDrop to target.
const std::wstring TARGET_DIR = L"C:\\BitDropAccelerated\\cold_files";

// Path to Python worker
const std::wstring PYTHON_EXE = L"python"; // relies on PATH; change to full path if needed
const std::wstring WORKER_SCRIPT = L"C:\\BitDropAccelerated\\worker\\accelerator_worker.py";

// Forward declarations
void WINAPI ServiceMain(DWORD argc, LPWSTR* argv);
void WINAPI ServiceCtrlHandler(DWORD ctrlCode);
void ReportServiceStatus(DWORD currentState, DWORD win32ExitCode, DWORD waitHint);
void ServiceWorkerThread();

// ------------------------------------------------------------
// Simple logging helper (service side)
// ------------------------------------------------------------
void Log(const std::wstring& msg)
{
    try
    {
        std::wofstream f(LOG_PATH, std::ios::app);
        if (!f.is_open()) return;

        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t ts[64];
        swprintf_s(ts, L"%04d-%02d-%02d %02d:%02d:%02d",
                   st.wYear, st.wMonth, st.wDay,
                   st.wHour, st.wMinute, st.wSecond);

        f << L"[" << ts << L"] [service] " << msg << L"\n";
    }
    catch (...)
    {
        // best-effort only
    }
}

// ------------------------------------------------------------
// Helper: run Python worker on a single file
// ------------------------------------------------------------
bool RunWorkerForFile(const std::wstring& filePath)
{
    // Build JSON payload:
    // {
    //   "path": "C:\\path\\to\\file",
    //   "rules": {
    //       "min_size_bytes": 0,
    //       "min_age_seconds": 0
    //   }
    // }
    std::wstringstream json;
    json << L"{\"path\":\"";

    // Escape backslashes for JSON
    for (wchar_t ch : filePath)
    {
        if (ch == L'\\')
            json << L"\\\\";
        else
            json << ch;
    }

    json << L"\",\"rules\":{\"min_size_bytes\":0,\"min_age_seconds\":0}}";

    std::wstring jsonStr = json.str();

    // Create pipes for stdin/stdout
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    HANDLE hStdinRead = nullptr, hStdinWrite = nullptr;
    HANDLE hStdoutRead = nullptr, hStdoutWrite = nullptr;

    if (!CreatePipe(&hStdinRead, &hStdinWrite, &sa, 0))
    {
        Log(L"CreatePipe (stdin) failed");
        return false;
    }
    if (!SetHandleInformation(hStdinWrite, HANDLE_FLAG_INHERIT, 0))
    {
        Log(L"SetHandleInformation (stdin write) failed");
        CloseHandle(hStdinRead);
        CloseHandle(hStdinWrite);
        return false;
    }

    if (!CreatePipe(&hStdoutRead, &hStdoutWrite, &sa, 0))
    {
        Log(L"CreatePipe (stdout) failed");
        CloseHandle(hStdinRead);
        CloseHandle(hStdinWrite);
        return false;
    }
    if (!SetHandleInformation(hStdoutRead, HANDLE_FLAG_INHERIT, 0))
    {
        Log(L"SetHandleInformation (stdout read) failed");
        CloseHandle(hStdinRead);
        CloseHandle(hStdinWrite);
        CloseHandle(hStdoutRead);
        CloseHandle(hStdoutWrite);
        return false;
    }

    // Build command line: python "C:\BitDropAccelerated\worker\accelerator_worker.py"
    std::wstring cmdLine = L"\"";
    cmdLine += PYTHON_EXE;
    cmdLine += L"\" \"";
    cmdLine += WORKER_SCRIPT;
    cmdLine += L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags |= STARTF_USESTDHANDLES;
    si.hStdInput = hStdinRead;
    si.hStdOutput = hStdoutWrite;
    si.hStdError = hStdoutWrite; // send stderr to same pipe

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(
        nullptr,
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE, // inherit handles
        0,
        nullptr,
        nullptr,
        &si,
        &pi
    );

    if (!ok)
    {
        Log(L"CreateProcessW for worker failed");
        CloseHandle(hStdinRead);
        CloseHandle(hStdinWrite);
        CloseHandle(hStdoutRead);
        CloseHandle(hStdoutWrite);
        return false;
    }

    // We don't need the read end of stdin or write end of stdout in this process
    CloseHandle(hStdinRead);
    CloseHandle(hStdoutWrite);

    // Write JSON to worker stdin
    DWORD written = 0;
    std::string utf8Json(jsonStr.begin(), jsonStr.end());
    if (!WriteFile(hStdinWrite, utf8Json.data(), (DWORD)utf8Json.size(), &written, nullptr))
    {
        Log(L"WriteFile to worker stdin failed");
    }
    CloseHandle(hStdinWrite); // signal EOF

    // Read worker stdout
    std::string output;
    char buffer[1024];
    DWORD read = 0;
    while (ReadFile(hStdoutRead, buffer, sizeof(buffer), &read, nullptr) && read > 0)
    {
        output.append(buffer, buffer + read);
    }
    CloseHandle(hStdoutRead);

    // Wait for worker to exit
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    // Log result
    std::wstring wout(output.begin(), output.end());
    Log(L"Worker output for " + filePath + L": " + wout);

    return (exitCode == 0);
}

// ------------------------------------------------------------
// Scan target directory and run worker on each file
// ------------------------------------------------------------
void ScanAndAccelerate()
{
    namespace fs = std::filesystem;

    try
    {
        if (!fs::exists(TARGET_DIR))
        {
            // Create the directory so user can drop files there
            fs::create_directories(TARGET_DIR);
            Log(L"Created TARGET_DIR: " + TARGET_DIR);
            return;
        }

        for (const auto& entry : fs::directory_iterator(TARGET_DIR))
        {
            if (!entry.is_regular_file())
                continue;

            std::wstring path = entry.path().wstring();

            // Skip already-compressed files
            if (path.size() >= 4 &&
                _wcsicmp(path.c_str() + path.size() - 4, L".bdc") == 0)
            {
                continue;
            }

            Log(L"Dispatching worker for: " + path);
            bool ok = RunWorkerForFile(path);
            if (ok)
            {
                Log(L"Acceleration/compression succeeded for: " + path);
            }
            else
            {
                Log(L"Acceleration/compression FAILED for: " + path);
            }
        }
    }
    catch (const std::exception& ex)
    {
        std::wstring msg(L"Exception in ScanAndAccelerate: ");
        msg += std::wstring(ex.what(), ex.what() + strlen(ex.what()));
        Log(msg);
    }
    catch (...)
    {
        Log(L"Unknown exception in ScanAndAccelerate");
    }
}

// ------------------------------------------------------------
// ENTRY POINT FOR WINDOWS SERVICE
// ------------------------------------------------------------
int wmain()
{
    SERVICE_TABLE_ENTRYW serviceTable[] =
    {
        { const_cast<LPWSTR>(g_ServiceName.c_str()), ServiceMain },
        { nullptr, nullptr }
    };

    if (!StartServiceCtrlDispatcherW(serviceTable))
    {
        // Console fallback
        std::wcout << L"Running in console mode..." << std::endl;
        g_Running = true;
        ServiceWorkerThread();
    }

    return 0;
}

// ------------------------------------------------------------
// SERVICE MAIN
// ------------------------------------------------------------
void WINAPI ServiceMain(DWORD argc, LPWSTR* argv)
{
    g_ServiceStatusHandle = RegisterServiceCtrlHandlerW(g_ServiceName.c_str(), ServiceCtrlHandler);
    if (!g_ServiceStatusHandle)
        return;

    ReportServiceStatus(SERVICE_START_PENDING, NO_ERROR, 3000);

    g_Running = true;

    ReportServiceStatus(SERVICE_RUNNING, NO_ERROR, 0);

    Log(L"Service started");

    std::thread worker(ServiceWorkerThread);
    worker.detach();
}

// ------------------------------------------------------------
// CONTROL HANDLER
// ------------------------------------------------------------
void WINAPI ServiceCtrlHandler(DWORD ctrlCode)
{
    switch (ctrlCode)
    {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            Log(L"Service stop requested");
            g_Running = false;
            ReportServiceStatus(SERVICE_STOP_PENDING, NO_ERROR, 3000);
            ReportServiceStatus(SERVICE_STOPPED, NO_ERROR, 0);
            return;
        default:
            break;
    }
}

// ------------------------------------------------------------
// REPORT STATUS TO SCM
// ------------------------------------------------------------
void ReportServiceStatus(DWORD currentState, DWORD win32ExitCode, DWORD waitHint)
{
    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = currentState;

    if (currentState == SERVICE_START_PENDING)
        status.dwControlsAccepted = 0;
    else
        status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;

    status.dwWin32ExitCode = win32ExitCode;
    status.dwWaitHint = waitHint;

    SetServiceStatus(g_ServiceStatusHandle, &status);
}

// ------------------------------------------------------------
// MAIN SERVICE LOOP
// ------------------------------------------------------------
void ServiceWorkerThread()
{
    Log(L"Worker thread started");

    while (g_Running)
    {
        // Core acceleration loop:
        // - Scan target directory
        // - Dispatch Python worker for each file
        ScanAndAccelerate();

        // Sleep between passes
        std::this_thread::sleep_for(std::chrono::seconds(60));
    }

    Log(L"Worker thread exiting");
}


