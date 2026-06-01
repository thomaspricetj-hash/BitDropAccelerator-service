#include <windows.h>
#include <winhttp.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

// ------------------------------------------------------------
// Typedef
// ------------------------------------------------------------

typedef BOOL (WINAPI *PFN_WinHttpSendRequest)(
    HINTERNET hRequest,
    LPCWSTR   pwszHeaders,
    DWORD     dwHeadersLength,
    LPVOID    lpOptional,
    DWORD     dwOptionalLength,
    DWORD     dwTotalLength,
    DWORD_PTR dwContext
);

static PFN_WinHttpSendRequest True_WinHttpSendRequest = nullptr;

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

static const wchar_t *PIPE_NAME_WH = L"\\\\.\\pipe\\BitDropWin";

static bool SendJsonRequestWH(const std::string &jsonReq, std::string &jsonResp) {
    HANDLE hPipe = CreateFileW(
        PIPE_NAME_WH,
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

static std::string ExtractJsonFieldStringWH(const std::string &json, const std::string &field) {
    std::string key = "\"" + field + "\":\"";
    size_t pos = json.find(key);
    if (pos == std::string::npos) return "";
    pos += key.size();
    size_t end = json.find("\"", pos);
    if (end == std::string::npos) return "";
    return json.substr(pos, end - pos);
}

// ------------------------------------------------------------
// Hooked WinHttpSendRequest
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
    // Convert request handle to a pseudo-key
    std::wstringstream ws;
    ws << L"request_" << (uintptr_t)hRequest;
    std::wstring key = ws.str();
    std::wstring escaped = EscapeJsonString(key);
    std::string keyUtf8 = WStringToUtf8(escaped);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    // QUERY
    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"WinHttpSendRequest\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"network\",\"winhttp\",\"telemetry\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequestWH(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldStringWH(resp, "action");
        if (action == "skim") {
            // Pretend success but skip network
            return TRUE;
        }
        // v0: no caching of network responses (future: small-response caching)
    }

    // REAL CALL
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

    // LEARN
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
    SendJsonRequestWH(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hook setup
// ------------------------------------------------------------

static void InitHook_WinHttp() {
    HMODULE hWinhttp = GetModuleHandleW(L"winhttp.dll");
    if (!hWinhttp) return;

    FARPROC pTarget = GetProcAddress(hWinhttp, "WinHttpSendRequest");
    if (!pTarget) return;

    MH_CreateHook(
        pTarget,
        &Hooked_WinHttpSendRequest,
        reinterpret_cast<LPVOID*>(&True_WinHttpSendRequest)
    );
    MH_EnableHook(pTarget);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_WinHttp();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
