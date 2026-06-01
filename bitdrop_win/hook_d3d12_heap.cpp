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
// Original function pointers
// ------------------------------------------------------------

typedef HRESULT (STDMETHODCALLTYPE *PFN_CreateCommittedResource)(
    ID3D12Device*,
    const D3D12_HEAP_PROPERTIES*,
    D3D12_HEAP_FLAGS,
    const D3D12_RESOURCE_DESC*,
    D3D12_RESOURCE_STATES,
    const D3D12_CLEAR_VALUE*,
    REFIID,
    void**
);

typedef HRESULT (STDMETHODCALLTYPE *PFN_CreateHeap)(
    ID3D12Device*,
    const D3D12_HEAP_DESC*,
    REFIID,
    void**
);

typedef HRESULT (STDMETHODCALLTYPE *PFN_CreatePlacedResource)(
    ID3D12Device*,
    ID3D12Heap*,
    UINT64,
    const D3D12_RESOURCE_DESC*,
    D3D12_RESOURCE_STATES,
    const D3D12_CLEAR_VALUE*,
    REFIID,
    void**
);

static PFN_CreateCommittedResource True_CreateCommittedResource = nullptr;
static PFN_CreateHeap True_CreateHeap = nullptr;
static PFN_CreatePlacedResource True_CreatePlacedResource = nullptr;

// ------------------------------------------------------------
// Hooked CreateCommittedResource
// ------------------------------------------------------------

HRESULT STDMETHODCALLTYPE Hooked_CreateCommittedResource(
    ID3D12Device* device,
    const D3D12_HEAP_PROPERTIES* heapProps,
    D3D12_HEAP_FLAGS heapFlags,
    const D3D12_RESOURCE_DESC* desc,
    D3D12_RESOURCE_STATES initState,
    const D3D12_CLEAR_VALUE* clearValue,
    REFIID riid,
    void** ppResource
) {
    std::wstringstream ws;
    ws << L"d3d12_committed_size_" << desc->Width
       << L"_format_" << desc->Format
       << L"_dim_" << desc->Dimension;

    std::wstring key = ws.str();
    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(key));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"CreateCommittedResource\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"d3d12\",\"alloc\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);
    if (ok && ExtractJsonFieldString(resp, "action") == "skim") {
        if (ppResource) *ppResource = (void*)0xCAFEBABE;
        return S_OK;
    }

    HRESULT hr = True_CreateCommittedResource(
        device, heapProps, heapFlags, desc, initState, clearValue, riid, ppResource
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"CreateCommittedResource\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"d3d12\",\"alloc\"],"
        << "\"result\":" << (int)hr << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    SendJsonRequest(ss2.str(), resp);
    return hr;
}

// ------------------------------------------------------------
// Hooked CreateHeap
// ------------------------------------------------------------

HRESULT STDMETHODCALLTYPE Hooked_CreateHeap(
    ID3D12Device* device,
    const D3D12_HEAP_DESC* desc,
    REFIID riid,
    void** ppHeap
) {
    std::wstringstream ws;
    ws << L"d3d12_heap_size_" << desc->SizeInBytes
       << L"_flags_" << desc->Flags;

    std::wstring key = ws.str();
    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(key));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"CreateHeap\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"d3d12\",\"heap\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);
    if (ok && ExtractJsonFieldString(resp, "action") == "skim") {
        if (ppHeap) *ppHeap = (void*)0xBEEF0001;
        return S_OK;
    }

    HRESULT hr = True_CreateHeap(device, desc, riid, ppHeap);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"CreateHeap\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"d3d12\",\"heap\"],"
        << "\"result\":" << (int)hr << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    SendJsonRequest(ss2.str(), resp);
    return hr;
}

// ------------------------------------------------------------
// Hooked CreatePlacedResource
// ------------------------------------------------------------

HRESULT STDMETHODCALLTYPE Hooked_CreatePlacedResource(
    ID3D12Device* device,
    ID3D12Heap* heap,
    UINT64 heapOffset,
    const D3D12_RESOURCE_DESC* desc,
    D3D12_RESOURCE_STATES initState,
    const D3D12_CLEAR_VALUE* clearValue,
    REFIID riid,
    void** ppResource
) {
    std::wstringstream ws;
    ws << L"d3d12_placed_size_" << desc->Width
       << L"_offset_" << heapOffset;

    std::wstring key = ws.str();
    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(key));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"CreatePlacedResource\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"d3d12\",\"placed\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);
    if (ok && ExtractJsonFieldString(resp, "action") == "skim") {
        if (ppResource) *ppResource = (void*)0xFEEDFACE;
        return S_OK;
    }

    HRESULT hr = True_CreatePlacedResource(
        device, heap, heapOffset, desc, initState, clearValue, riid, ppResource
    );

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"CreatePlacedResource\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"d3d12\",\"placed\"],"
        << "\"result\":" << (int)hr << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    SendJsonRequest(ss2.str(), resp);
    return hr;
}

// ------------------------------------------------------------
// Vtable patching
// ------------------------------------------------------------

static void PatchD3D12Device(ID3D12Device* device) {
    void** vtbl = *(void***)device;

    True_CreateCommittedResource = (PFN_CreateCommittedResource)vtbl[24];
    True_CreateHeap = (PFN_CreateHeap)vtbl[25];
    True_CreatePlacedResource = (PFN_CreatePlacedResource)vtbl[26];

    MH_CreateHook((LPVOID)vtbl[24], &Hooked_CreateCommittedResource,
                  (LPVOID*)&True_CreateCommittedResource);
    MH_CreateHook((LPVOID)vtbl[25], &Hooked_CreateHeap,
                  (LPVOID*)&True_CreateHeap);
    MH_CreateHook((LPVOID)vtbl[26], &Hooked_CreatePlacedResource,
                  (LPVOID*)&True_CreatePlacedResource);

    MH_EnableHook((LPVOID)vtbl[24]);
    MH_EnableHook((LPVOID)vtbl[25]);
    MH_EnableHook((LPVOID)vtbl[26]);
}

// ------------------------------------------------------------
// Hook setup
// ------------------------------------------------------------

static void InitHook_D3D12_Heap() {
    // We patch the vtable when a device is created.
    // The D3D12CreateDevice hook (previous file) will call PatchD3D12Device().
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_D3D12_Heap();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
