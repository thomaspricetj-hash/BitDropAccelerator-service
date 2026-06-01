#pragma once
#include <string>
#include <vector>
#include <windows.h>

// ---------------------------------------------------------
// Rule structure for cold-file evaluation
// ---------------------------------------------------------
struct ColdFileRule
{
    unsigned long long minSizeBytes;     // Minimum file size to consider "cold"
    unsigned long long minAgeSeconds;    // Minimum age in seconds
};

// ---------------------------------------------------------
// Extension filters (skip these)
// ---------------------------------------------------------
static const std::vector<std::wstring> ACCEL_SKIP_EXTENSIONS =
{
    L".exe",
    L".dll",
    L".sys",
    L".msi",
    L".bat",
    L".cmd",
    L".com",
    L".lnk",
    L".tmp",
    L".log",
    L".ini",
    L".cfg",
    L".json",
    L".xml"
};

// ---------------------------------------------------------
// Helper: extract lowercase extension
// ---------------------------------------------------------
inline std::wstring GetLowerExtension(const std::wstring& path)
{
    size_t pos = path.find_last_of(L'.');
    if (pos == std::wstring::npos)
        return L"";

    std::wstring ext = path.substr(pos);
    for (auto& ch : ext)
        ch = towlower(ch);

    return ext;
}

// ---------------------------------------------------------
// Check if extension should be skipped
// ---------------------------------------------------------
inline bool ShouldSkipExtension(const std::wstring& path)
{
    std::wstring ext = GetLowerExtension(path);
    for (const auto& skip : ACCEL_SKIP_EXTENSIONS)
    {
        if (ext == skip)
            return true;
    }
    return false;
}

// ---------------------------------------------------------
// Check if file meets cold-file criteria
// ---------------------------------------------------------
inline bool IsColdFile(const WIN32_FIND_DATAW& ffd,
                       const ColdFileRule& rule,
                       unsigned long long nowUnix)
{
    // Size check
    ULARGE_INTEGER size;
    size.LowPart  = ffd.nFileSizeLow;
    size.HighPart = ffd.nFileSizeHigh;

    if (size.QuadPart < rule.minSizeBytes)
        return false;

    // Age check
    FILETIME ftWrite = ffd.ftLastWriteTime;
    ULARGE_INTEGER uli;
    uli.LowPart  = ftWrite.dwLowDateTime;
    uli.HighPart = ftWrite.dwHighDateTime;

    // Convert FILETIME → seconds since 1601
    unsigned long long fileSec = uli.QuadPart / 10000000ULL;

    // Convert to Unix epoch
    const unsigned long long EPOCH_DIFF = 11644473600ULL;
    if (fileSec < EPOCH_DIFF)
        return false;

    unsigned long long lastWriteUnix = fileSec - EPOCH_DIFF;

    unsigned long long age = (nowUnix > lastWriteUnix)
                             ? (nowUnix - lastWriteUnix)
                             : 0ULL;

    return age >= rule.minAgeSeconds;
}
