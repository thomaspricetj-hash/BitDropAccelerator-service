#pragma once
#include <windows.h>
#include <string>

// ---------------------------------------------------------
// Service name
// ---------------------------------------------------------
#define BITDROP_ACCELERATOR_SERVICE_NAME L"BitDropAccelerator"

// ---------------------------------------------------------
// Globals (declared in .cpp)
// ---------------------------------------------------------
extern SERVICE_STATUS        g_ServiceStatus;
extern SERVICE_STATUS_HANDLE g_StatusHandle;
extern HANDLE                g_StopEvent;
extern HANDLE                g_WorkerThread;

extern CRITICAL_SECTION      g_LogLock;
extern wchar_t               g_LogPath[MAX_PATH];

// ---------------------------------------------------------
// Logging
// ---------------------------------------------------------
void LogMessage(const wchar_t* fmt, ...);

// ---------------------------------------------------------
// Time helpers
// ---------------------------------------------------------
ULONGLONG FileTimeToUnixSeconds(const FILETIME& ft);
ULONGLONG NowUnixSeconds();

// ---------------------------------------------------------
// Python IPC
// ---------------------------------------------------------
bool RunPythonCompressor(const std::wstring& filePath,
                         std::wstring& outCompressedPath,
                         std::wstring& outJsonMeta);

// ---------------------------------------------------------
// Directory scanning + optimization
// ---------------------------------------------------------
void ScanAndOptimize(const std::wstring& root);

// ---------------------------------------------------------
// Worker thread
// ---------------------------------------------------------
DWORD WINAPI WorkerThreadProc(LPVOID);

// ---------------------------------------------------------
// Service handlers
// ---------------------------------------------------------
void WINAPI ServiceCtrlHandler(DWORD ctrl);
void WINAPI ServiceMain(DWORD argc, LPWSTR* argv);

// ---------------------------------------------------------
// Entry point
// ---------------------------------------------------------
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int);
