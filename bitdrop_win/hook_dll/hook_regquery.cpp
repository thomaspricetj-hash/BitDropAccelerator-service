#include <windows.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

// ------------------------------------------------------------
// Typedefs
// ------------------------------------------------------------

typedef LSTATUS (WINAPI *PFN_RegQueryValueExW)(
    HKEY,
    LPCWSTR,
    LPDWORD,
    LPDWORD,
    LPBYTE,
    LPDWORD
);

static PFN_RegQueryValueExW True_RegQueryValueExW = nullptr;

// ------------------------------------------------------------
// JSON + UTF helpers (same as bitdrop_hook.cpp)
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

static std::wstring Utf8ToWString(const std::string &s) {
    if (s.empty()) return {};
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], size_needed);
    return w;
}

// ------------------------------------------------------------
// Named pipe client
// ------------------------------------------------------------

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
    BOOL ok = WriteFile(hPipe, jsonReq.data(), (DWORD)jsonReq.size(), &written, nullptr);
    if (!ok) {
        CloseHandle(hPipe);
        return false;
    }

    char buffer[4096] = {0};
    DWORD read = 0;
    ok = ReadFile(hPipe, buffer, sizeof(buffer) - 1, &read, nullptr);
    if (!ok || read == 0) {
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
// Hooked API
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

    // 1) QUERY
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
            if (ExtractJsonFieldInt(resp, "value", cachedVal)) {
                // Return cached result (value only, not data)
                return (LSTATUS)cachedVal;
            }
        } else if (action == "skim") {
            return ERROR_FILE_NOT_FOUND;
        }
    }

    // 2) REAL CALL
    LSTATUS result = True_RegQueryValueExW(
        hKey,
        lpValueName,
        lpReserved,
        lpType,
        lpData,
        lpcbData
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // 3) LEARN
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
// Hook setup
// ------------------------------------------------------------

static void InitHook_RegQuery() {
    HMODULE hAdvapi = GetModuleHandleW(L"advapi32.dll");
    if (!hAdvapi)
        return;

    FARPROC pTarget = GetProcAddress(hAdvapi, "RegQueryValueExW");
    if (!pTarget)
        return;

    MH_CreateHook(
        pTarget,
        &Hooked_RegQueryValueExW,
        reinterpret_cast<LPVOID*>(&True_RegQueryValueExW)
    );

    MH_EnableHook(pTarget);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_RegQuery();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
