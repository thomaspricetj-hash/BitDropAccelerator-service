#include <windows.h>
#include <vulkan/vulkan.h>
#include <string>
#include <sstream>
#include <stdint.h>
#include "MinHook.h"

// ------------------------------------------------------------
// Typedefs
// ------------------------------------------------------------

typedef VkResult (VKAPI_PTR *PFN_vkAllocateMemory)(
    VkDevice device,
    const VkMemoryAllocateInfo* pAllocateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDeviceMemory* pMemory
);

typedef void (VKAPI_PTR *PFN_vkFreeMemory)(
    VkDevice device,
    VkDeviceMemory memory,
    const VkAllocationCallbacks* pAllocator
);

typedef VkResult (VKAPI_PTR *PFN_vkCreateBuffer)(
    VkDevice device,
    const VkBufferCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkBuffer* pBuffer
);

typedef VkResult (VKAPI_PTR *PFN_vkCreateImage)(
    VkDevice device,
    const VkImageCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkImage* pImage
);

static PFN_vkAllocateMemory True_vkAllocateMemory = nullptr;
static PFN_vkFreeMemory     True_vkFreeMemory     = nullptr;
static PFN_vkCreateBuffer   True_vkCreateBuffer   = nullptr;
static PFN_vkCreateImage    True_vkCreateImage    = nullptr;

// ------------------------------------------------------------
// Shared helpers
// ------------------------------------------------------------

static std::wstring EscapeJsonString(const std::wstring &s) {
    std::wstringstream ss;
    for (auto c : s) {
        switch (c) {
        case L'\\': ss << L"\\\\"; break;
        case L'"': ss << L"\\\""; break;
        case L'\n': ss << L"\\n"; break;
        case L'\r': ss << L"\\r"; break;
        case L'\t': ss << L"\\t"; break;
        default: ss << c; break;
        }
    }
    return ss.str();
}

static std::string WStringToUtf8(const std::wstring &w) {
    if (w.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], size, nullptr, nullptr);
    return s;
}

static const wchar_t* PIPE_NAME = L"\\\\.\\pipe\\BitDropWin";

static bool SendJsonRequest(const std::string& req, std::string& resp) {
    HANDLE hPipe = CreateFileW(
        PIPE_NAME,
        GENERIC_READ | GENERIC_WRITE,
        0, nullptr,
        OPEN_EXISTING,
        0, nullptr
    );
    if (hPipe == INVALID_HANDLE_VALUE)
        return false;

    DWORD written = 0;
    if (!WriteFile(hPipe, req.data(), (DWORD)req.size(), &written, nullptr)) {
        CloseHandle(hPipe);
        return false;
    }

    char buffer[4096] = {};
    DWORD read = 0;
    if (!ReadFile(hPipe, buffer, sizeof(buffer)-1, &read, nullptr) || read == 0) {
        CloseHandle(hPipe);
        return false;
    }

    buffer[read] = '\0';
    resp.assign(buffer, read);
    CloseHandle(hPipe);
    return true;
}

static std::string ExtractJsonFieldString(const std::string& json, const std::string& field) {
    std::string key = "\"" + field + "\":\"";
    size_t pos = json.find(key);
    if (pos == std::string::npos) return "";
    pos += key.size();
    size_t end = json.find("\"", pos);
    if (end == std::string::npos) return "";
    return json.substr(pos, end - pos);
}

// ------------------------------------------------------------
// Hooked vkAllocateMemory
// ------------------------------------------------------------

VkResult VKAPI_PTR Hooked_vkAllocateMemory(
    VkDevice device,
    const VkMemoryAllocateInfo* pAllocateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkDeviceMemory* pMemory
) {
    std::wstringstream ws;
    ws << L"vk_alloc_size_" << pAllocateInfo->allocationSize
       << L"_type_" << pAllocateInfo->memoryTypeIndex;

    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(ws.str()));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"vkAllocateMemory\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"vulkan\",\"alloc\"]"
       << "}";

    std::string resp;
    if (SendJsonRequest(ss.str(), resp)) {
        if (ExtractJsonFieldString(resp, "action") == "skim") {
            *pMemory = (VkDeviceMemory)0xDEADCAFE;
            return VK_SUCCESS;
        }
    }

    VkResult result = True_vkAllocateMemory(device, pAllocateInfo, pAllocator, pMemory);

    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"vkAllocateMemory\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"vulkan\",\"alloc\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << ms
        << "}";

    SendJsonRequest(ss2.str(), resp);
    return result;
}

// ------------------------------------------------------------
// Hooked vkFreeMemory
// ------------------------------------------------------------

void VKAPI_PTR Hooked_vkFreeMemory(
    VkDevice device,
    VkDeviceMemory memory,
    const VkAllocationCallbacks* pAllocator
) {
    std::wstringstream ws;
    ws << L"vk_free_" << (uintptr_t)memory;

    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(ws.str()));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"vkFreeMemory\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"vulkan\",\"free\"]"
       << "}";

    std::string resp;
    if (SendJsonRequest(ss.str(), resp)) {
        if (ExtractJsonFieldString(resp, "action") == "skim") {
            return;
        }
    }

    True_vkFreeMemory(device, memory, pAllocator);

    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"vkFreeMemory\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"vulkan\",\"free\"],"
        << "\"latency_ms\":" << ms
        << "}";

    SendJsonRequest(ss2.str(), resp);
}

// ------------------------------------------------------------
// Hooked vkCreateBuffer
// ------------------------------------------------------------

VkResult VKAPI_PTR Hooked_vkCreateBuffer(
    VkDevice device,
    const VkBufferCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkBuffer* pBuffer
) {
    std::wstringstream ws;
    ws << L"vk_buffer_size_" << pCreateInfo->size
       << L"_usage_" << pCreateInfo->usage;

    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(ws.str()));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"vkCreateBuffer\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"vulkan\",\"buffer\"]"
       << "}";

    std::string resp;
    if (SendJsonRequest(ss.str(), resp)) {
        if (ExtractJsonFieldString(resp, "action") == "skim") {
            *pBuffer = (VkBuffer)0xBEEF1234;
            return VK_SUCCESS;
        }
    }

    VkResult result = True_vkCreateBuffer(device, pCreateInfo, pAllocator, pBuffer);

    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"vkCreateBuffer\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"vulkan\",\"buffer\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << ms
        << "}";

    SendJsonRequest(ss2.str(), resp);
    return result;
}

// ------------------------------------------------------------
// Hooked vkCreateImage
// ------------------------------------------------------------

VkResult VKAPI_PTR Hooked_vkCreateImage(
    VkDevice device,
    const VkImageCreateInfo* pCreateInfo,
    const VkAllocationCallbacks* pAllocator,
    VkImage* pImage
) {
    std::wstringstream ws;
    ws << L"vk_image_w_" << pCreateInfo->extent.width
       << L"_h_" << pCreateInfo->extent.height
       << L"_fmt_" << pCreateInfo->format;

    std::string keyUtf8 = WStringToUtf8(EscapeJsonString(ws.str()));

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    std::stringstream ss;
    ss << "{"
       << "\"mode\":\"query\","
       << "\"api\":\"vkCreateImage\","
       << "\"key\":\"" << keyUtf8 << "\","
       << "\"tags\":[\"gpu\",\"vulkan\",\"image\"]"
       << "}";

    std::string resp;
    if (SendJsonRequest(ss.str(), resp)) {
        if (ExtractJsonFieldString(resp, "action") == "skim") {
            *pImage = (VkImage)0xFEED0001;
            return VK_SUCCESS;
        }
    }

    VkResult result = True_vkCreateImage(device, pCreateInfo, pAllocator, pImage);

    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / freq.QuadPart;

    std::stringstream ss2;
    ss2 << "{"
        << "\"mode\":\"learn\","
        << "\"api\":\"vkCreateImage\","
        << "\"key\":\"" << keyUtf8 << "\","
        << "\"tags\":[\"gpu\",\"vulkan\",\"image\"],"
        << "\"result\":" << result << ","
        << "\"latency_ms\":" << ms
        << "}";

    SendJsonRequest(ss2.str(), resp);
    return result;
}

// ------------------------------------------------------------
// Hook setup
// ------------------------------------------------------------

static void InitHook_Vulkan() {
    HMODULE hVulkan = GetModuleHandleW(L"vulkan-1.dll");
    if (!hVulkan)
        return;

    if (auto p = GetProcAddress(hVulkan, "vkAllocateMemory")) {
        MH_CreateHook(p, &Hooked_vkAllocateMemory, (LPVOID*)&True_vkAllocateMemory);
        MH_EnableHook(p);
    }

    if (auto p = GetProcAddress(hVulkan, "vkFreeMemory")) {
        MH_CreateHook(p, &Hooked_vkFreeMemory, (LPVOID*)&True_vkFreeMemory);
        MH_EnableHook(p);
    }

    if (auto p = GetProcAddress(hVulkan, "vkCreateBuffer")) {
        MH_CreateHook(p, &Hooked_vkCreateBuffer, (LPVOID*)&True_vkCreateBuffer);
        MH_EnableHook(p);
    }

    if (auto p = GetProcAddress(hVulkan, "vkCreateImage")) {
        MH_CreateHook(p, &Hooked_vkCreateImage, (LPVOID*)&True_vkCreateImage);
        MH_EnableHook(p);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        MH_Initialize();
        InitHook_Vulkan();
    } else if (reason == DLL_PROCESS_DETACH) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
