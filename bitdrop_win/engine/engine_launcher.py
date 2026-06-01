import time
import threading

from .engine_integration import BitDropIntegratedEngine
from .ipc_server import BitDropIPCServer


def main():
    print("[BitDropWin] Initializing integrated engine...")

    engine = BitDropIntegratedEngine()
    server = BitDropIPCServer(engine)

    print("[BitDropWin] Starting IPC server on \\\\.\\pipe\\BitDropWin ...")
    t = server.start()

    print("[BitDropWin] Engine + IPC server running.")

    try:
        while True:
            time.sleep(5.0)
            snap = engine.snapshot_state()
            print(
                f"[BitDropWin] cache={snap['cache_size']} "
                f"patterns={len(snap['patterns'])} "
                f"skim={len(snap['skim_table'])}"
            )
    except KeyboardInterrupt:
        print("[BitDropWin] Shutting down...")
        server.stop()
        if isinstance(t, threading.Thread):
            t.join(timeout=2.0)


if __name__ == "__main__":
    main()

