import ctypes
import ctypes.wintypes as wt
import sys
import os


# Win32 constants
PROCESS_ALL_ACCESS = 0x1F0FFF
MEM_COMMIT = 0x1000
MEM_RESERVE = 0x2000
PAGE_READWRITE = 0x04


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)


def inject_dll(pid: int, dll_path: str) -> bool:
    """
    Inject a DLL into a target process using CreateRemoteThread + LoadLibraryW.
    """
    if not os.path.isfile(dll_path):
        print(f"[Injector] DLL not found: {dll_path}")
        return False

    dll_full = os.path.abspath(dll_path)
    dll_bytes = dll_full.encode("utf-16le") + b"\x00\x00"

    print(f"[Injector] Target PID: {pid}")
    print(f"[Injector] DLL: {dll_full}")

    # 1) Open target process
    h_process = kernel32.OpenProcess(PROCESS_ALL_ACCESS, False, pid)
    if not h_process:
        print("[Injector] Failed to open process")
        return False

    # 2) Allocate memory in target
    mem = kernel32.VirtualAllocEx(
        h_process,
        None,
        len(dll_bytes),
        MEM_COMMIT | MEM_RESERVE,
        PAGE_READWRITE
    )
    if not mem:
        print("[Injector] VirtualAllocEx failed")
        kernel32.CloseHandle(h_process)
        return False

    # 3) Write DLL path into target memory
    written = wt.DWORD(0)
    ok = kernel32.WriteProcessMemory(
        h_process,
        mem,
        dll_bytes,
        len(dll_bytes),
        ctypes.byref(written)
    )
    if not ok or written.value != len(dll_bytes):
        print("[Injector] WriteProcessMemory failed")
        kernel32.CloseHandle(h_process)
        return False

    # 4) Get LoadLibraryW address
    loadlib = kernel32.GetProcAddress(
        kernel32.GetModuleHandleW("kernel32.dll"),
        b"LoadLibraryW"
    )
    if not loadlib:
        print("[Injector] Failed to get LoadLibraryW")
        kernel32.CloseHandle(h_process)
        return False

    # 5) Create remote thread
    h_thread = kernel32.CreateRemoteThread(
        h_process,
        None,
        0,
        loadlib,
        mem,
        0,
        None
    )
    if not h_thread:
        print("[Injector] CreateRemoteThread failed")
        kernel32.CloseHandle(h_process)
        return False

    print("[Injector] DLL injected successfully")

    kernel32.CloseHandle(h_thread)
    kernel32.CloseHandle(h_process)
    return True


def main():
    if len(sys.argv) != 3:
        print("Usage:")
        print("  python injector.py <pid> <path_to_dll>")
        return

    pid = int(sys.argv[1])
    dll_path = sys.argv[2]

    inject_dll(pid, dll_path)


if __name__ == "__main__":
    main()
