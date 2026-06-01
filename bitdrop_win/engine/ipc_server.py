import json
import threading
import win32pipe
import win32file
import win32con
from typing import Any, Dict

from .bitdrop_engine import BitDropWinEngine


PIPE_NAME = r"\\.\pipe\BitDropWin"
BUFFER_SIZE = 65536


class BitDropIPCServer:
    """
    Named pipe server that connects the Windows hook DLL to the BitDrop engine.

    Protocol:
      DLL -> Python:
        {
          "mode": "query" | "learn",
          "api": "GetFileAttributesW",
          "key": "C:\\Windows\\foo.dll",
          "tags": ["io", "filesystem"],
          "result": 32,          # only for learn
          "latency_ms": 0.41     # only for learn
        }

      Python -> DLL:
        {
          "action": "pass" | "cache" | "skim",
          "value": 32            # only for cache/skim
        }
    """

    def __init__(self, engine: BitDropWinEngine) -> None:
        self.engine = engine
        self._stop_flag = threading.Event()

    def start(self) -> None:
        """
        Start the pipe server loop in the current thread.
        This blocks until stop() is called.
        """
        print("[BitDropIPC] Starting named pipe server:", PIPE_NAME)

        while not self._stop_flag.is_set():
            try:
                handle = win32pipe.CreateNamedPipe(
                    PIPE_NAME,
                    win32con.PIPE_ACCESS_DUPLEX,
                    win32con.PIPE_TYPE_MESSAGE
                    | win32con.PIPE_READMODE_MESSAGE
                    | win32con.PIPE_WAIT,
                    1,              # max instances
                    BUFFER_SIZE,
                    BUFFER_SIZE,
                    0,
                    None,
                )

                win32pipe.ConnectNamedPipe(handle, None)

                self._handle_client(handle)

            except Exception as e:
                print("[BitDropIPC] ERROR:", e)

    def stop(self) -> None:
        self._stop_flag.set()

    # ------------------------------------------------------------------
    # Internal
    # ------------------------------------------------------------------

    def _handle_client(self, handle) -> None:
        """
        Handle a single client connection (the hook DLL).
        """
        try:
            while True:
                hr, raw = win32file.ReadFile(handle, BUFFER_SIZE)
                if not raw:
                    break

                try:
                    req = json.loads(raw.decode("utf-8"))
                except Exception:
                    continue

                resp = self._process_request(req)

                win32file.WriteFile(
                    handle,
                    json.dumps(resp).encode("utf-8")
                )

        except Exception as e:
            print("[BitDropIPC] Client error:", e)

        finally:
            win32file.CloseHandle(handle)

    def _process_request(self, req: Dict[str, Any]) -> Dict[str, Any]:
        """
        Dispatch request to engine.
        """
        mode = req.get("mode")
        api = req.get("api", "")
        key = req.get("key", "")
        tags = req.get("tags", [])

        if mode == "query":
            return self.engine.handle_query(api, key, tags)

        elif mode == "learn":
            result = req.get("result")
            latency_ms = req.get("latency_ms", 0.0)
            self.engine.handle_learn(api, key, result, latency_ms, tags)
            return {"status": "ok"}

        else:
            return {"error": "unknown_mode"}
