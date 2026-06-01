#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

#pragma comment(lib, "ws2_32.lib")

// ------------------------------------------------------------
// Typedefs
// ------------------------------------------------------------

typedef int (WINAPI *PFN_send)(
    SOCKET s,
    const char *buf,
    int len,
    int flags
);

typedef int (WINAPI *PFN_recv)(
    SOCKET s,
    char *buf,
    int len,
    int flags
);

static PFN_send True_send = nullptr;
static PFN_recv True_recv = nullptr;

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
// Hooked send()
// ------------------------------------------------------------

int WINAPI Hooked_send(
    SOCKET s,
    const char *buf,
    int len,
    int flags
) {
    std::wstringstream ws;
    ws << L"send_socket_" << (uintptr_t)s << L"_len_" << len;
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
       << "\"api\":\"send\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"socket\",\"send\",\"network\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            return len; // pretend all bytes sent
        }
    }

    // REAL CALL
    int result = True_send(s, buf, len, flags);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"send\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"socket\",\"send\",\"network\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hooked recv()
// ------------------------------------------------------------

int WINAPI Hooked_recv(
    SOCKET s,
    char *buf,
    int len,
    int flags
) {
    std::wstringstream ws;
    ws << L"recv_socket_" << (uintptr_t)s << L"_len_" << len;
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
       << "\"api\":\"recv\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"socket\",\"recv\",\"network\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            return 0; // pretend no data received
        }
    }

    // REAL CALL
    int result = True_recv(s, buf, len, flags);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"recv\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"socket\",\"recv\",\"network\"],"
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

static void InitHook_SendRecv() {
    HMODULE hWs2 = GetModuleHandleW(L"ws2_32.dll");
    if (!hWs2) return;

    if (FARPROC p = GetProcAddress(hWs2, "send")) {
        MH_CreateHook(p, &Hooked_send, reinterpret_cast<LPVOID*>(&True_send));
        MH_EnableHook(p);
    }

    if (FARPROC p = GetProcAddress(hWs2, "recv")) {
        MH_CreateHook(p, &Hooked_recv, reinterpret_cast<LPVOID*>(&True_recv));
        MH_EnableHook(p);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_SendRecv();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
