#include <windows.h>
#include "bitdrop_all_hooks.h"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        BitDrop_InitializeHooks();
        break;

    case DLL_PROCESS_DETACH:
        BitDrop_RemoveHooks();
        break;
    }
    return TRUE;
}
