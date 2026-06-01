# syntheticmind/gpu/gpu_integration.py

import time
from syntheticmind.gpu.gpu_classifier import GPUClassifier

class GPUIntegrationLayer:
    """
    Integrates all GPU hooks (CUDA, D3D12, Vulkan) into the BitDrop engine.
    """

    def __init__(self):
        self.classifier = GPUClassifier()
        self.last_export = None
        self.last_update_ts = 0
        self.update_interval = 0.050  # 50 ms refresh window

    def ingest_event(self, api, key, result, latency_ms):
        """
        Called by the BitDrop IPC server whenever a GPU hook fires.
        """
        self.classifier.ingest(api, key, result, latency_ms)

        now = time.time()
        if now - self.last_update_ts > self.update_interval:
            self.last_export = self.classifier.export_state()
            self.last_update_ts = now

    def should_collapse(self):
        """
        Collapse repeated GPU workloads.
        """
        if not self.last_export:
            return False
        return self.last_export.get("collapse", False)

    def should_skim(self):
        """
        Skim telemetry-style GPU workloads.
        """
        if not self.last_export:
            return False
        return self.last_export.get("skim", False)

    def current_class(self):
        """
        Returns the current GPU workload classification.
        """
        if not self.last_export:
            return "unknown"
        return self.last_export.get("class", "unknown")

    def export_state(self):
        """
        Returns the most recent GPU state snapshot.
        """
        return self.last_export or {
            "class": "unknown",
            "avg_latency": 0.0,
            "entropy": 0.0,
            "collapse": False,
            "skim": False,
        }
