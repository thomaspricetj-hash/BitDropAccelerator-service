#pragma once
#include <windows.h>
#include <string>
#include "AcceleratorLogger.h"

//
// ---------------------------------------------------------
//  BitDropAccelerator Service Wrapper
// ---------------------------------------------------------
//  Provides:
//    - ServiceMain
//    - Control handler
//    - Status reporting
//    - Stop event signaling
// ---------------------------------------------------------
//

static SERVICE_STATUS_HANDLE g_ServiceStatusHandle = nullptr;
static HANDLE g_ServiceStopEvent = nullptr;
static const wchar_t* SERVICE_NAME = L"BitDropAccelerator";

inline void ReportServiceStatus(DWORD currentState,
                                DWORD win32ExitCode = NO_ERROR,
                                DWORD waitHint = 0)
{
    static DWORD checkPoint = 1;

    SERVICE_STATUS status{};
    status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    status.dwCurrentState = currentState;

    if (currentState == SERVICE_START_PENDING)
        status.dwControlsAccepted = 0;
    else
        status.dwControlsAccepted = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN;

    status.dwWin32ExitCode = win32ExitCode;
    status.dwWaitHint = waitHint;

    if (currentState == SERVICE_RUNNING ||
        currentState == SERVICE_STOPPED)
    {
        status.dwCheckPoint = 0;
    }
    else
    {
        status.dwCheckPoint = checkPoint++;
    }

    SetServiceStatus(g_ServiceStatusHandle, &status);
}

inline void WINAPI ServiceCtrlHandler(DWORD ctrl)
{
    switch (ctrl)
    {
        case SERVICE_CONTROL_STOP:
        case SERVICE_CONTROL_SHUTDOWN:
            AccelLog(L"Service control: STOP/SHUTDOWN received");
            ReportServiceStatus(SERVICE_STOP_PENDING, NO_ERROR, 2000);
            SetEvent(g_ServiceStopEvent);
            return;

        default:
            break;
    }
}

//
// The service loop is implemented in BitDropAccelerator.cpp.
// This wrapper only calls it.
//
extern void RunAcceleratorServiceLoop();

inline void WINAPI ServiceMain(DWORD argc, LPWSTR* argv)
{
    g_ServiceStatusHandle = RegisterServiceCtrlHandlerW(SERVICE_NAME, ServiceCtrlHandler);
    if (!g_ServiceStatusHandle)
        return;

    ReportServiceStatus(SERVICE_START_PENDING);

    g_ServiceStopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_ServiceStopEvent)
    {
        ReportServiceStatus(SERVICE_STOPPED, GetLastError());
        return;
    }

    AccelLog(L"BitDropAccelerator service starting");

    ReportServiceStatus(SERVICE_RUNNING);

    // Run main loop
    RunAcceleratorServiceLoop();

    AccelLog(L"BitDropAccelerator service stopping");

    ReportServiceStatus(SERVICE_STOPPED);
}
