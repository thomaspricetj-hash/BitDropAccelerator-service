#include <windows.h>
#include <string>
#include <vector>
#include <tlhelp32.h>

std::wstring DLL_PATH =
    L"C:\\Users\\thomas price\\Desktop\\windows\\bitdrop_win\\hook_dll\\x64\\Release\\bitdrop_all_hooks.dll";

std::wstring INJECTOR =
    L"C:\\Users\\thomas price\\Desktop\\windows\\bitdrop_win\\tools\\injector.py";

std::wstring PYTHON = L"py -3.13 ";

bool FileExists(const std::wstring& path)
{
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

void StartServiceIfNeeded()
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return;

    SC_HANDLE svc = OpenServiceW(scm, L"BitDropService", SERVICE_START | SERVICE_QUERY_STATUS);
    if (!svc)
    {
        CloseServiceHandle(scm);
        return;
    }

    SERVICE_STATUS status;
    QueryServiceStatus(svc, &status);

    if (status.dwCurrentState != SERVICE_RUNNING)
        StartServiceW(svc, 0, nullptr);

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
}

HANDLE LaunchInjector(const std::wstring& pid)
{
    std::wstring cmd = PYTHON + INJECTOR + L" " + pid + L" " + DLL_PATH;

    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };

    if (!CreateProcessW(
        nullptr,
        const_cast<LPWSTR>(cmd.c_str()),
        nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW,
        nullptr, nullptr,
        &si, &pi))
    {
        return nullptr;
    }

    CloseHandle(pi.hThread);
    return pi.hProcess;
}

std::vector<DWORD> GetTargetPIDs()
{
    std::vector<DWORD> pids;

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return pids;

    PROCESSENTRY32W pe = { sizeof(pe) };

    if (Process32FirstW(snap, &pe))
    {
        do
        {
            std::wstring exe = pe.szExeFile;

            if (exe == L"chrome.exe" ||
                exe == L"msedge.exe" ||
                exe == L"explorer.exe" ||
                exe == L"python.exe")
            {
                pids.push_back(pe.th32ProcessID);
            }

        } while (Process32NextW(snap, &pe));
    }

    CloseHandle(snap);
    return pids;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    StartServiceIfNeeded();

    while (!FileExists(DLL_PATH))
        Sleep(500);

    auto pids = GetTargetPIDs();

    for (DWORD pid : pids)
    {
        LaunchInjector(std::to_wstring(pid));
        Sleep(200);
    }

    return 0;
}

