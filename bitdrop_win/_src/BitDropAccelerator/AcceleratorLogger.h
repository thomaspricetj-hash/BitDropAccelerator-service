#pragma once
#include <windows.h>
#include <string>
#include <cstdarg>
#include <cstdio>
#include <mutex>

//
// ---------------------------------------------------------
//  BitDropAccelerator Logging Utility
// ---------------------------------------------------------
//  Thread‑safe, timestamped logging for the Accelerator
//  service. Designed to be lightweight and safe inside
//  Windows service contexts.
// ---------------------------------------------------------
//

static std::wstring g_AccelLogPath = L"C:\\BitDropAccelerated\\accelerator.log";
static std::mutex g_AccelLogLock;

inline void EnsureLogDirectoryExists(const std::wstring& path)
{
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos)
        return;

    std::wstring dir = path.substr(0, pos);
    CreateDirectoryW(dir.c_str(), nullptr);
}

inline std::wstring CurrentTimestamp()
{
    SYSTEMTIME st;
    GetLocalTime(&st);

    wchar_t buf[64];
    swprintf_s(
        buf, 64,
        L"%04d-%02d-%02d %02d:%02d:%02d.%03d",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds
    );

    return buf;
}

inline void AccelLog(const wchar_t* fmt, ...)
{
    std::lock_guard<std::mutex> guard(g_AccelLogLock);

    EnsureLogDirectoryExists(g_AccelLogPath);

    FILE* f = nullptr;
    _wfopen_s(&f, g_AccelLogPath.c_str(), L"a+, ccs=UTF-8");
    if (!f)
        return;

    // Timestamp
    std::wstring ts = CurrentTimestamp();
    fwprintf(f, L"[%s] ", ts.c_str());

    // Format message
    wchar_t buffer[2048];
    va_list args;
    va_start(args, fmt);
    vswprintf_s(buffer, fmt, args);
    va_end(args);

    fwprintf(f, L"%s\n", buffer);
    fclose(f);
}
