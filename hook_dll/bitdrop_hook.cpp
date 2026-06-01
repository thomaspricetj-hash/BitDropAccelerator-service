#include <windows.h>
#include <string>
#include <sstream>
#include <vector>
#include <stdint.h>
#include "MinHook.h"

// ------------------------------------------------------------
// Typedefs
// ------------------------------------------------------------

typedef DWORD (WINAPI *PFN_GetFileAttributesW)(LPCWSTR lpFileName);

static PFN_GetFileAttributesW True_GetFileAttributesW = nullptr;

// ------------------------------------------------------------
// Simple JSON helpers (minimal, v0)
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
    if (w.empty()) return std::string();
    int size_needed = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(size_needed, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], size_needed, nullptr, nullptr);
    return s;
}

static std::wstring Utf8ToWString(const std::string &s) {
    if (s.empty()) return std::wstring();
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

    if (hPipe == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(
        hPipe,
        jsonReq.data(),
        (DWORD)jsonReq.size(),
        &written,
        nullptr
    );
    if (!ok) {
        CloseHandle(hPipe);
        return false;
    }

    char buffer[4096] = {0};
    DWORD read = 0;
    ok = ReadFile(
        hPipe,
        buffer,
        sizeof(buffer) - 1,
        &read,
        nullptr
    );
    if (!ok || read == 0) {
        CloseHandle(hPipe);
        return false;
    }

    buffer[read] = '\0';
    jsonResp.assign(buffer, read);

    CloseHandle(hPipe);
    return true;
}

// Very minimal JSON parsing: look for `"action":"..."` and `"value":N`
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
    while (end < json.size() && (isdigit((unsigned char)json[end]) || json[end] == '-')) {
        end++;
    }
    if (end == pos) return false;
    std::string numStr = json.substr(pos, end - pos);
    outVal = (DWORD)std::stol(numStr);
    return true;
}

// ------------------------------------------------------------
// Hooked API
// ------------------------------------------------------------

DWORD WINAPI Hooked_GetFileAttributesW(LPCWSTR lpFileName) {
    if (!lpFileName) {
        return True_GetFileAttributesW(lpFileName);
    }

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::wstring path(lpFileName);
    std::wstring escaped = EscapeJsonString(path);
    std::string pathUtf8 = WStringToUtf8(escaped);

    // 1) QUERY phase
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
            if (ExtractJsonFieldInt(resp, "value", cachedVal)) {
                return cachedVal;
            }
        } else if (action == "skim") {
            // v0: treat skim as "pretend file exists" or "no-op"
            // Here we choose to return INVALID_FILE_ATTRIBUTES (you can tune this).
            return INVALID_FILE_ATTRIBUTES;
        }
    }

    // 2) Call real API
    DWORD result = True_GetFileAttributesW(lpFileName);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // 3) LEARN phase (best-effort, ignore failures)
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
// DllMain + hook setup
// ------------------------------------------------------------

static void InitHooks() {
    if (MH_Initialize() != MH_OK) {
        return;
    }

    HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
    if (!hKernel32) {
        return;
    }

    FARPROC pTarget = GetProcAddress(hKernel32, "GetFileAttributesW");
    if (!pTarget) {
        return;
    }

    if (MH_CreateHook(pTarget, &Hooked_GetFileAttributesW,
                      reinterpret_cast<LPVOID*>(&True_GetFileAttributesW)) != MH_OK) {
        return;
    }

    MH_EnableHook(pTarget);
}

static void ShutdownHooks() {
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    switch (reason) {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        InitHooks();
        break;
    case DLL_PROCESS_DETACH:
        ShutdownHooks();
        break;
    }
    return TRUE;
}
