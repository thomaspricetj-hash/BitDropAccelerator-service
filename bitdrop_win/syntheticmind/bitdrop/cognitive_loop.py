# syntheticmind/bitdrop/cognitive_loop.py

import time
import threading
from collections import deque

class BitDropCognitiveLoop:
    """
    The continuous adaptive loop that drives the entire BitDrop system.
    """

    def __init__(self, system_bridge, short_window=256, long_window=4096):
        self.bridge = system_bridge

        # Rolling windows for adaptive learning
        self.short_events = deque(maxlen=short_window)
        self.long_events = deque(maxlen=long_window)

        # Adaptive thresholds
        self.collapse_threshold = 0.3
        self.skim_threshold = 0.2

        # Loop control
        self.running = False
        self.thread = None
        self.interval = 0.010  # 10 ms loop

    def start(self):
        if self.running:
            return
        self.running = True
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()

    def stop(self):
        self.running = False
        if self.thread:
            self.thread.join()

    def ingest_event(self, api, key, result, latency_ms):
        """
        Called by the IPC server for every event.
        """
        self.short_events.append((api, key, result, latency_ms))
        self.long_events.append((api, key, result, latency_ms))

        # Feed into the unified system model
        self.bridge.process_event(api, key, result, latency_ms)

    def _loop(self):
        """
        Continuous adaptive loop.
        """
        while self.running:
            self._adaptive_update()
            time.sleep(self.interval)

    def _adaptive_update(self):
        """
        Adjust collapse/skim thresholds based on long-term patterns.
        """
        state = self.bridge.system_state()
        entropy = state["entropy"]
        avg_latency = state["avg_latency"]
        event_count = state["event_count"]

        # Adaptive collapse threshold:
        # If entropy is consistently low, collapse more aggressively.
        if entropy < 0.25 and avg_latency < 0.1:
            self.collapse_threshold = max(0.1, self.collapse_threshold - 0.01)
        else:
            self.collapse_threshold = min(0.5, self.collapse_threshold + 0.01)

        # Adaptive skim threshold:
        # If telemetry-like patterns persist, skim more aggressively.
        if entropy < 0.15 and event_count > 500:
            self.skim_threshold = max(0.05, self.skim_threshold - 0.01)
        else:
            self.skim_threshold = min(0.3, self.skim_threshold + 0.01)

    def export_state(self):
        """
        Export the full cognitive loop state.
        """
        return {
            "collapse_threshold": self.collapse_threshold,
            "skim_threshold": self.skim_threshold,
            "system_state": self.bridge.system_state(),
            "short_event_count": len(self.short_events),
            "long_event_count": len(self.long_events),
        }
