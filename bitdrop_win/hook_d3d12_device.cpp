#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

// ------------------------------------------------------------
// Typedef
// ------------------------------------------------------------

typedef HRESULT (WINAPI *PFN_D3D12CreateDevice)(
    IUnknown*               pAdapter,
    D3D_FEATURE_LEVEL       MinimumFeatureLevel,
    REFIID                  riid,
    void**                  ppDevice
);

static PFN_D3D12CreateDevice True_D3D12CreateDevice = nullptr;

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
// Hooked D3D12CreateDevice
// ------------------------------------------------------------

HRESULT WINAPI Hooked_D3D12CreateDevice(
    IUnknown*         pAdapter,
    D3D_FEATURE_LEVEL MinimumFeatureLevel,
    REFIID            riid,
    void**            ppDevice
) {
    std::wstringstream ws;
    ws << L"d3d12_device_feature_" << (int)MinimumFeatureLevel;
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
       << "\"api\":\"D3D12CreateDevice\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"d3d12\",\"device\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");

        if (action == "skim") {
            // Fake device pointer (safe stub)
            if (ppDevice) *ppDevice = (void*)0x12345678;
            return S_OK;
        }
    }

    // REAL CALL
    HRESULT hr = True_D3D12CreateDevice(
        pAdapter,
        MinimumFeatureLevel,
        riid,
        ppDevice
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"D3D12CreateDevice\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"d3d12\",\"device\"],"
        << "\"result\":" << (int)hr << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return hr;
}

// ------------------------------------------------------------
// Hook setup
// ------------------------------------------------------------

static void InitHook_D3D12() {
    HMODULE hD3D12 = GetModuleHandleW(L"d3d12.dll");
    if (!hD3D12)
        return;

    if (FARPROC p = GetProcAddress(hD3D12, "D3D12CreateDevice")) {
        MH_CreateHook(p, &Hooked_D3D12CreateDevice,
                      reinterpret_cast<LPVOID*>(&True_D3D12CreateDevice));
        MH_EnableHook(p);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_D3D12();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
