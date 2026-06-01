#include <windows.h>
#include <winternl.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

// ------------------------------------------------------------
// Typedef
// ------------------------------------------------------------

typedef NTSTATUS (NTAPI *PFN_NtFreeVirtualMemory)(
    HANDLE   ProcessHandle,
    PVOID   *BaseAddress,
    PSIZE_T  RegionSize,
    ULONG    FreeType
);

static PFN_NtFreeVirtualMemory True_NtFreeVirtualMemory = nullptr;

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
// Hooked NtFreeVirtualMemory
// ------------------------------------------------------------

NTSTATUS NTAPI Hooked_NtFreeVirtualMemory(
    HANDLE   ProcessHandle,
    PVOID   *BaseAddress,
    PSIZE_T  RegionSize,
    ULONG    FreeType
) {
    SIZE_T size = RegionSize ? *RegionSize : 0;

    std::wstringstream ws;
    ws << L"ntfree_addr_" << (uintptr_t)(BaseAddress ? *BaseAddress : 0)
       << L"_size_" << size
       << L"_type_" << FreeType;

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
       << "\"api\":\"NtFreeVirtualMemory\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"memory\",\"ntfree\",\"kernel\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            return STATUS_SUCCESS; // pretend success
        }
    }

    // REAL CALL
    NTSTATUS status = True_NtFreeVirtualMemory(
        ProcessHandle,
        BaseAddress,
        RegionSize,
        FreeType
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"NtFreeVirtualMemory\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"memory\",\"ntfree\",\"kernel\"],"
        << "\"result\":" << (int)status << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return status;
}

// ------------------------------------------------------------
// Hook setup
// ------------------------------------------------------------

static void InitHook_NtFree() {
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (!hNtdll) return;

    if (FARPROC p = GetProcAddress(hNtdll, "NtFreeVirtualMemory")) {
        MH_CreateHook(p, &Hooked_NtFreeVirtualMemory,
                      reinterpret_cast<LPVOID*>(&True_NtFreeVirtualMemory));
        MH_EnableHook(p);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_NtFree();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
