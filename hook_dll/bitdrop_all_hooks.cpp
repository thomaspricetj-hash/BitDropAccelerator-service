#include "bitdrop_all_hooks.h"
#include <windows.h>
#include "MinHook.h"
#include "detours.h"

// Forward declarations for each hook init/remove
void Init_CUDA_Hooks();
void Init_D3D12_Hooks();
void Init_Vulkan_Hooks();
void Init_System_Hooks();

void Remove_CUDA_Hooks();
void Remove_D3D12_Hooks();
void Remove_Vulkan_Hooks();
void Remove_System_Hooks();

void BitDrop_InitializeHooks()
{
    MH_Initialize();
    Init_CUDA_Hooks();
    Init_D3D12_Hooks();
    Init_Vulkan_Hooks();
    Init_System_Hooks();
}

void BitDrop_RemoveHooks()
{
    Remove_CUDA_Hooks();
    Remove_D3D12_Hooks();
    Remove_Vulkan_Hooks();
    Remove_System_Hooks();
    MH_Uninitialize();
}
