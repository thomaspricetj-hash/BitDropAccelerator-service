#include <winsock2.h>
#include <mswsock.h>
#include <windows.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

#pragma comment(lib, "ws2_32.lib")

// ------------------------------------------------------------
// Typedef
// ------------------------------------------------------------

typedef int (WINAPI *PFN_WSASend)(
    SOCKET                             s,
    LPWSABUF                           lpBuffers,
    DWORD                              dwBufferCount,
    LPDWORD                            lpNumberOfBytesSent,
    DWORD                              dwFlags,
    LPWSAOVERLAPPED                    lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine
);

static PFN_WSASend True_WSASend = nullptr;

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

// ------------------------------------------------------------
// Hooked WSASend
// ------------------------------------------------------------

int WINAPI Hooked_WSASend(
    SOCKET                             s,
    LPWSABUF                           lpBuffers,
    DWORD                              dwBufferCount,
    LPDWORD                            lpNumberOfBytesSent,
    DWORD                              dwFlags,
    LPWSAOVERLAPPED                    lpOverlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine
) {
    // Compute total bytes requested
    DWORD totalBytes = 0;
    for (DWORD i = 0; i < dwBufferCount; i++)
        totalBytes += lpBuffers[i].len;

    std::wstringstream ws;
    ws << L"wsasend_socket_" << (uintptr_t)s << L"_bytes_" << totalBytes;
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
       << "\"api\":\"WSASend\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"socket\",\"wsasend\",\"network\",\"async\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            if (lpNumberOfBytesSent) *lpNumberOfBytesSent = totalBytes;
            return 0; // pretend success
        }
    }

    // REAL CALL
    int result = True_WSASend(
        s,
        lpBuffers,
        dwBufferCount,
        lpNumberOfBytesSent,
        dwFlags,
        lpOverlapped,
        lpCompletionRoutine
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"WSASend\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"socket\",\"wsasend\",\"network\",\"async\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hook setup
// ------------------------------------------------------------

static void InitHook_WSASend() {
    HMODULE hWs2 = GetModuleHandleW(L"ws2_32.dll");
    if (!hWs2) return;

    if (FARPROC p = GetProcAddress(hWs2, "WSASend")) {
        MH_CreateHook(p, &Hooked_WSASend, reinterpret_cast<LPVOID*>(&True_WSASend));
        MH_EnableHook(p);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_WSASend();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
