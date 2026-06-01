#include <windows.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

// CUDA types (minimal definitions)
typedef unsigned long long CUdeviceptr;
typedef int CUresult;

#define CUDA_SUCCESS 0

// ------------------------------------------------------------
// Typedefs
// ------------------------------------------------------------

typedef CUresult (WINAPI *PFN_cuMemAlloc)(
    CUdeviceptr *dptr,
    size_t       bytesize
);

typedef CUresult (WINAPI *PFN_cuMemFree)(
    CUdeviceptr dptr
);

static PFN_cuMemAlloc True_cuMemAlloc = nullptr;
static PFN_cuMemFree  True_cuMemFree  = nullptr;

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
// Hooked cuMemAlloc
// ------------------------------------------------------------

CUresult WINAPI Hooked_cuMemAlloc(
    CUdeviceptr *dptr,
    size_t       bytesize
) {
    std::wstringstream ws;
    ws << L"cuda_alloc_" << bytesize;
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
       << "\"api\":\"cuMemAlloc\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"cuda\",\"alloc\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            // Fake GPU pointer
            *dptr = 0xDEADBEEF;
            return CUDA_SUCCESS;
        }
    }

    // REAL CALL
    CUresult result = True_cuMemAlloc(dptr, bytesize);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"cuMemAlloc\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"cuda\",\"alloc\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << elapsedMs
        << "}";

    std::string resp2;
    SendJsonRequest(ss2.str(), resp2);

    return result;
}

// ------------------------------------------------------------
// Hooked cuMemFree
// ------------------------------------------------------------

CUresult WINAPI Hooked_cuMemFree(
    CUdeviceptr dptr
) {
    std::wstringstream ws;
    ws << L"cuda_free_" << (unsigned long long)dptr;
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
       << "\"api\":\"cuMemFree\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"cuda\",\"free\"]"
       << "}";

    std::string resp;
    bool ok = SendJsonRequest(ss.str(), resp);

    if (ok) {
        std::string action = ExtractJsonFieldString(resp, "action");
        if (action == "skim") {
            return CUDA_SUCCESS;
        }
    }

    // REAL CALL
    CUresult result = True_cuMemFree(dptr);

    QueryPerformanceCounter(&t1);
    double elapsedMs = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    // LEARN
    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"cuMemFree\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"cuda\",\"free\"],"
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

static void InitHook_CUDA() {
    HMODULE hCuda = GetModuleHandleW(L"nvcuda.dll");
    if (!hCuda)
        return;

    if (FARPROC p = GetProcAddress(hCuda, "cuMemAlloc")) {
        MH_CreateHook(p, &Hooked_cuMemAlloc,
                      reinterpret_cast<LPVOID*>(&True_cuMemAlloc));
        MH_EnableHook(p);
    }

    if (FARPROC p = GetProcAddress(hCuda, "cuMemFree")) {
        MH_CreateHook(p, &Hooked_cuMemFree,
                      reinterpret_cast<LPVOID*>(&True_cuMemFree));
        MH_EnableHook(p);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_CUDA();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
