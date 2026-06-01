#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <sstream>
#include "AcceleratorLogger.h"

//
// ---------------------------------------------------------
//  ProcessUtils
// ---------------------------------------------------------
//  Safe Windows process launching for the Accelerator.
//  Supports:
//      - Background execution
//      - Blocking execution
//      - Exit code capture
//      - Optional stdout capture
// ---------------------------------------------------------
//

struct ProcessResult
{
    DWORD exitCode = 0;
    std::wstring output;
    bool success = false;
};

inline bool CreatePipeForCapture(HANDLE& hRead, HANDLE& hWrite)
{
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    if (!CreatePipe(&hRead, &hWrite, &sa, 0))
        return false;

    if (!SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0))
        return false;

    return true;
}

inline ProcessResult RunProcess(const std::wstring& cmd, bool captureOutput = false)
{
    ProcessResult result;

    HANDLE hRead = nullptr;
    HANDLE hWrite = nullptr;

    if (captureOutput)
    {
        if (!CreatePipeForCapture(hRead, hWrite))
        {
            AccelLog(L"RunProcess: Failed to create pipe");
            return result;
        }
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);

    if (captureOutput)
    {
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdOutput = hWrite;
        si.hStdError  = hWrite;
    }

    PROCESS_INFORMATION pi{};
    std::wstring cmdMutable = cmd;

    AccelLog(L"RunProcess: Launching: %s", cmd.c_str());

    BOOL ok = CreateProcessW(
        nullptr,
        cmdMutable.data(),
        nullptr,
        nullptr,
        captureOutput ? TRUE : FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi
    );

    if (!ok)
    {
        AccelLog(L"RunProcess: CreateProcess failed (%lu)", GetLastError());
        return result;
    }

    if (captureOutput)
        CloseHandle(hWrite);

    WaitForSingleObject(pi.hProcess, INFINITE);

    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    result.exitCode = exitCode;
    result.success = true;

    if (captureOutput)
    {
        wchar_t buffer[512];
        DWORD bytesRead = 0;

        while (ReadFile(hRead, buffer, sizeof(buffer) - sizeof(wchar_t), &bytesRead, nullptr) && bytesRead > 0)
        {
            buffer[bytesRead / sizeof(wchar_t)] = 0;
            result.output.append(buffer);
        }

        CloseHandle(hRead);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    AccelLog(L"RunProcess: Exit code %lu", exitCode);
    return result;
}
