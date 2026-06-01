#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include "AcceleratorRules.h"
#include "AcceleratorLogger.h"

//
// ---------------------------------------------------------
//  AcceleratorConfig
// ---------------------------------------------------------
//  Lightweight JSON config loader for the BitDropAccelerator
//  service. No external dependencies. Safe defaults.
// ---------------------------------------------------------
//

struct AcceleratorConfig
{
    std::vector<std::wstring> optimizeRoots;
    ColdFileRule coldRule;
    unsigned int scanIntervalSeconds;
    std::wstring pythonWorkerPath;

    AcceleratorConfig()
    {
        coldRule.minSizeBytes = 50ULL * 1024ULL * 1024ULL;  // 50 MB
        coldRule.minAgeSeconds = 7ULL * 24ULL * 3600ULL;    // 7 days
        scanIntervalSeconds = 60;
        pythonWorkerPath = L"python.exe";
    }
};

inline std::wstring Trim(const std::wstring& s)
{
    size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return L"";
    size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

inline bool LoadFileToString(const std::wstring& path, std::wstring& out)
{
    std::wifstream f(path);
    if (!f.is_open())
        return false;

    std::wstringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

inline bool ExtractJsonStringArray(const std::wstring& json,
                                   const std::wstring& key,
                                   std::vector<std::wstring>& out)
{
    size_t pos = json.find(key);
    if (pos == std::wstring::npos)
        return false;

    size_t start = json.find(L"[", pos);
    size_t end   = json.find(L"]", start);
    if (start == std::wstring::npos || end == std::wstring::npos)
        return false;

    std::wstring arr = json.substr(start + 1, end - start - 1);

    size_t p = 0;
    while (true)
    {
        size_t q1 = arr.find(L"\"", p);
        if (q1 == std::wstring::npos) break;
        size_t q2 = arr.find(L"\"", q1 + 1);
        if (q2 == std::wstring::npos) break;

        out.push_back(arr.substr(q1 + 1, q2 - q1 - 1));
        p = q2 + 1;
    }

    return true;
}

inline bool ExtractJsonULongLong(const std::wstring& json,
                                 const std::wstring& key,
                                 unsigned long long& out)
{
    size_t pos = json.find(key);
    if (pos == std::wstring::npos)
        return false;

    size_t colon = json.find(L":", pos);
    if (colon == std::wstring::npos)
        return false;

    size_t end = json.find_first_of(L",}", colon);
    if (end == std::wstring::npos)
        return false;

    std::wstring num = Trim(json.substr(colon + 1, end - colon - 1));
    out = _wcstoui64(num.c_str(), nullptr, 10);
    return true;
}

inline bool ExtractJsonUInt(const std::wstring& json,
                            const std::wstring& key,
                            unsigned int& out)
{
    unsigned long long tmp = 0;
    if (!ExtractJsonULongLong(json, key, tmp))
        return false;

    out = static_cast<unsigned int>(tmp);
    return true;
}

inline bool ExtractJsonString(const std::wstring& json,
                              const std::wstring& key,
                              std::wstring& out)
{
    size_t pos = json.find(key);
    if (pos == std::wstring::npos)
        return false;

    size_t q1 = json.find(L"\"", pos);
    size_t q2 = json.find(L"\"", q1 + 1);
    if (q1 == std::wstring::npos || q2 == std::wstring::npos)
        return false;

    out = json.substr(q1 + 1, q2 - q1 - 1);
    return true;
}

inline bool LoadAcceleratorConfig(const std::wstring& path,
                                  AcceleratorConfig& out)
{
    std::wstring json;
    if (!LoadFileToString(path, json))
    {
        AccelLog(L"Config load failed: %s", path.c_str());
        return false;
    }

    ExtractJsonStringArray(json, L"optimize_roots", out.optimizeRoots);
    ExtractJsonULongLong(json, L"min_size_bytes", out.coldRule.minSizeBytes);
    ExtractJsonULongLong(json, L"min_age_seconds", out.coldRule.minAgeSeconds);
    ExtractJsonUInt(json, L"scan_interval_seconds", out.scanIntervalSeconds);
    ExtractJsonString(json, L"python_worker_path", out.pythonWorkerPath);

    AccelLog(L"Config loaded: %s", path.c_str());
    return true;
}
