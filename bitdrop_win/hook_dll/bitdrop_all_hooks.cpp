#include <windows.h>
#include <winhttp.h>
#include <winternl.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

// ------------------------------------------------------------
// Shared helpers
// ------------------------------------------------------------

static std::wstring EscapeJsonString(const std::wstring &s) {
    std::wstringstream ss;
    for (wchar_t c : s) {
        switch (c) {
        case L'\\': ss << L"\\\\"; break;
        case L'"':  ss << L"\\\""; break;
        case L'\n': ss << L"\\n";  break;
        case L'\r': ss << L"\\r";  break;
        case L'\t': ss << L"\\t";  break;
        default:    ss << c;       break;
        }
    }
    return ss.str();
}

static std::string WStringToUtf8(const std::wstring &w) {
    if (w.empty()) return {};
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], size_needed, nullptr, nullptr);
    return s;
}

static const wchar_t *PIPE_NAME = L"\\\\.\\pipe\\BitDropWin";

static bool SendJsonRequest(const std::string &jsonReq, std::string &jsonResp) {
    HANDLE hPipe = CreateFileW(
        PIPE_NAME,
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );
    if (hPipe == INVALID_HANDLE_VALUE)
        return false;

    DWORD written = 0;
    if (!WriteFile(hPipe, jsonReq.data(), (DWORD)jsonReq.size(), &written, nullptr)) {
        CloseHandle(hPipe);
        return false;
    }

    char buffer[4096] = {0};
    DWORD read = 0;
    if (!ReadFile(hPipe, buffer, sizeof(buffer) - 1, &read, nullptr) || read == 0) {
        CloseHandle(hPipe);
        return false;
    }

    buffer[read] = '\0';
    jsonResp.assign(buffer, read);
    CloseHandle(hPipe);
    return true;
}

static std::string ExtractJsonFieldString(const std::string &json, const std::string &field) {
    std::string key = "\"" + field + "\":\"";
    size_t pos = json.find(key);
    if (pos == std::string::npos) return "";
    pos += key.size();
    size_t end = json.find("\"", pos);
    if (end == std::string::npos) return "";
    return json.substr(pos, end - pos);
}

static bool ExtractJsonFieldInt(const std::string &json, const std::string &field, DWORD &outVal) {
    std::string key = "\"" + field + "\":";
    size_t pos = json.find(key);
    if (pos == std::string::npos) return false;
    pos += key.size();
    size_t end = pos;
    while (end < json.size() && (isdigit((unsigned char)json[end]) || json[end] == '-'))
        end++;
    if (end == pos) return false;
    outVal = (DWORD)std::stol(json.substr(pos, end - pos));
    return true;
}

// ------------------------------------------------------------
// Typedefs for all hooked APIs
// ------------------------------------------------------------

typedef DWORD (WINAPI *PFN_GetFileAttributesW)(LPCWSTR);
typedef LSTATUS (WINAPI *PFN_RegQueryValueExW)(
    HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD
);
typedef HANDLE (WINAPI *PFN_CreateFileW)(
    LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE
);
typedef BOOL (WINAPI *PFN_ReadFile)(
    HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED
);
typedef BOOL (WINAPI *PFN_WinHttpSendRequest)(
    HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR
);
typedef NTSTATUS (NTAPI *PFN_NtQuerySystemInformation)(
    SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG
);

static PFN_GetFileAttributesW        True_GetFileAttributesW        = nullptr;
static PFN_RegQueryValueExW          True_RegQueryValueExW          = nullptr;
static PFN_CreateFileW               True_CreateFileW               = nullptr;
static PFN_ReadFile                  True_ReadFile                  = nullptr;
static PFN_WinHttpSendRequest        True_WinHttpSendRequest        = nullptr;
static PFN_NtQuerySystemInformation  True_NtQuerySystemInformation  = nullptr;

// ------------------------------------------------------------
// Hook: GetFileAttributesW
// ------------------------------------------------------------

DWORD WINAPI Hooked_GetFileAttributesW(LPCWSTR lpFileName) {
    if (!lpFileName)
        return True_GetFileAttributesW(lpFileName);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::wstring path(lpFileName);
    std::wstring escaped = EscapeJsonString(path);
    std::string pathUtf8 = WStringToUtf8(escaped);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"GetFileAttributesW\","
       << "\"key\":\"" << pathUtf8 << "\","
       << "\"tags\":[\"io\",\"filesystem\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "cache") {
            DWORD cachedVal = INVALID_FILE_ATTRIBUTES;
            if (ExtractJsonFieldInt(resp, "value", cachedVal))
                return cachedVal;
        } else if (action == "skim") {
            return INVALID_FILE_ATTRIBUTES;
        }
    }

    DWORD result = True_GetFileAttributesW(lpFileName);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"GetFileAttributesW\","
        << "\"key\":\"" << pathUtf8 << "\","
        << "\"tags\":[\"io\",\"filesystem\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hook: RegQueryValueExW
// ------------------------------------------------------------

LSTATUS WINAPI Hooked_RegQueryValueExW(
    HKEY hKey,
    LPCWSTR lpValueName,
    LPDWORD lpReserved,
    LPDWORD lpType,
    LPBYTE lpData,
    LPDWORD lpcbData
) {
    std::wstring name = lpValueName ? lpValueName : L"";
    std::wstring escaped = EscapeJsonString(name);
    std::string nameUtf8 = WStringToUtf8(escaped);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"RegQueryValueExW\","
       << "\"key\":\"" << nameUtf8 << "\","
       << "\"tags\":[\"registry\",\"background\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "cache") {
            DWORD cachedVal = 0;
            if (ExtractJsonFieldInt(resp, "value", cachedVal))
                return (LSTATUS)cachedVal;
        } else if (action == "skim") {
            return ERROR_FILE_NOT_FOUND;
        }
    }

    LSTATUS result = True_RegQueryValueExW(
        hKey, lpValueName, lpReserved, lpType, lpData, lpcbData
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"RegQueryValueExW\","
        << "\"key\":\"" << nameUtf8 << "\","
        << "\"tags\":[\"registry\",\"background\"],"
        << "\"result\":" << (DWORD)result << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hook: CreateFileW
// ------------------------------------------------------------

HANDLE WINAPI Hooked_CreateFileW(
    LPCWSTR lpFileName,
    DWORD dwDesiredAccess,
    DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes,
    DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes,
    HANDLE hTemplateFile
) {
    std::wstring path = lpFileName ? lpFileName : L"";
    std::wstring escaped = EscapeJsonString(path);
    std::string pathUtf8 = WStringToUtf8(escaped);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"CreateFileW\","
       << "\"key\":\"" << pathUtf8 << "\","
       << "\"tags\":[\"io\",\"createfile\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);
    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            SetLastError(ERROR_FILE_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
    }

    HANDLE h = True_CreateFileW(
        lpFileName,
        dwDesiredAccess,
        dwShareMode,
        lpSecurityAttributes,
        dwCreationDisposition,
        dwFlagsAndAttributes,
        hTemplateFile
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"CreateFileW\","
        << "\"key\":\"" << pathUtf8 << "\","
        << "\"tags\":[\"io\",\"createfile\"],"
        << "\"result\":" << (h == INVALID_HANDLE_VALUE ? -1 : 0) << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return h;
}

// ------------------------------------------------------------
// Hook: ReadFile
// ------------------------------------------------------------

BOOL WINAPI Hooked_ReadFile(
    HANDLE       hFile,
    LPVOID       lpBuffer,
    DWORD        nNumberOfBytesToRead,
    LPDWORD      lpNumberOfBytesRead,
    LPOVERLAPPED lpOverlapped
) {
    std::wstringstream ws;
    ws << L"handle_" << (uintptr_t)hFile << L"_bytes_" << nNumberOfBytesToRead;
    std::wstring key = ws.str();
    std::wstring escaped = EscapeJsonString(key);
    std::string keyUtf8 = WStringToUtf8(escaped);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"ReadFile\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"io\",\"readfile\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            if (lpNumberOfBytesRead) *lpNumberOfBytesRead = 0;
            return TRUE;
        }
    }

    BOOL result = True_ReadFile(
        hFile,
        lpBuffer,
        nNumberOfBytesToRead,
        lpNumberOfBytesRead,
        lpOverlapped
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"ReadFile\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"io\",\"readfile\"],"
        << "\"result\":" << (result ? 0 : -1) << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hook: WinHttpSendRequest
// ------------------------------------------------------------

BOOL WINAPI Hooked_WinHttpSendRequest(
    HINTERNET hRequest,
    LPCWSTR   pwszHeaders,
    DWORD     dwHeadersLength,
    LPVOID    lpOptional,
    DWORD     dwOptionalLength,
    DWORD     dwTotalLength,
    DWORD_PTR dwContext
) {
    std::wstringstream ws;
    ws << L"request_" << (uintptr_t)hRequest;
    std::wstring key = ws.str();
    std::wstring escaped = EscapeJsonString(key);
    std::string keyUtf8 = WStringToUtf8(escaped);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"WinHttpSendRequest\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"network\",\"winhttp\",\"telemetry\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            return TRUE;
        }
    }

    BOOL result = True_WinHttpSendRequest(
        hRequest,
        pwszHeaders,
        dwHeadersLength,
        lpOptional,
        dwOptionalLength,
        dwTotalLength,
        dwContext
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"WinHttpSendRequest\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"network\",\"winhttp\",\"telemetry\"],"
        << "\"result\":" << (result ? 0 : -1) << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hook: NtQuerySystemInformation
// ------------------------------------------------------------

NTSTATUS NTAPI Hooked_NtQuerySystemInformation(
    SYSTEM_INFORMATION_CLASS SystemInformationClass,
    PVOID                    SystemInformation,
    ULONG                    SystemInformationLength,
    PULONG                   ReturnLength
) {
    std::wstringstream ws;
    ws << L"class_" << (int)SystemInformationClass;
    std::wstring key = ws.str();
    std::wstring escaped = EscapeJsonString(key);
    std::string keyUtf8 = WStringToUtf8(escaped);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"NtQuerySystemInformation\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"system\",\"ntquery\",\"telemetry\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            if (ReturnLength) *ReturnLength = 0;
            return STATUS_SUCCESS;
        }
    }

    NTSTATUS status = True_NtQuerySystemInformation(
        SystemInformationClass,
        SystemInformation,
        SystemInformationLength,
        ReturnLength
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"NtQuerySystemInformation\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"system\",\"ntquery\",\"telemetry\"],"
        << "\"result\":" << (int)status << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return status;
}

// ------------------------------------------------------------
// Init / shutdown
// ------------------------------------------------------------

static void InitAllHooks() {
    if (MH_Initialize() != MH_OK)
        return;

    // kernel32
    if (HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll")) {
        if (FARPROC p = GetProcAddress(hKernel32, "GetFileAttributesW")) {
            MH_CreateHook(p, &Hooked_GetFileAttributesW,
                          reinterpret_cast<LPVOID*>(&True_GetFileAttributesW));
            MH_EnableHook(p);
        }
        if (FARPROC p = GetProcAddress(hKernel32, "CreateFileW")) {
            MH_CreateHook(p, &Hooked_CreateFileW,
                          reinterpret_cast<LPVOID*>(&True_CreateFileW));
            MH_EnableHook(p);
        }
        if (FARPROC p = GetProcAddress(hKernel32, "ReadFile")) {
            MH_CreateHook(p, &Hooked_ReadFile,
                          reinterpret_cast<LPVOID*>(&True_ReadFile));
            MH_EnableHook(p);
        }
    }

    // advapi32
    if (HMODULE hAdvapi = GetModuleHandleW(L"advapi32.dll")) {
        if (FARPROC p = GetProcAddress(hAdvapi, "RegQueryValueExW")) {
            MH_CreateHook(p, &Hooked_RegQueryValueExW,
                          reinterpret_cast<LPVOID*>(&True_RegQueryValueExW));
            MH_EnableHook(p);
        }
    }

    // winhttp
    if (HMODULE hWinhttp = GetModuleHandleW(L"winhttp.dll")) {
        if (FARPROC p = GetProcAddress(hWinhttp, "WinHttpSendRequest")) {
            MH_CreateHook(p, &Hooked_WinHttpSendRequest,
                          reinterpret_cast<LPVOID*>(&True_WinHttpSendRequest));
            MH_EnableHook(p);
        }
    }

    // ntdll
    if (HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll")) {
        if (FARPROC p = GetProcAddress(hNtdll, "NtQuerySystemInformation")) {
            MH_CreateHook(p, &Hooked_NtQuerySystemInformation,
                          reinterpret_cast<LPVOID*>(&True_NtQuerySystemInformation));
            MH_EnableHook(p);
        }
    }
}

static void ShutdownAllHooks() {
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        InitAllHooks();
    } else if (reason == DLL_PROCESS_DETACH) {
        ShutdownAllHooks();
    }
    return TRUE;
}
