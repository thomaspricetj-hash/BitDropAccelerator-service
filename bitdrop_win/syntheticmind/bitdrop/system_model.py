# syntheticmind/bitdrop/system_model.py

import time
import math
from collections import deque, defaultdict

class SystemModel:
    """
    Unified system-wide adaptive model combining:
    - CPU memory events
    - GPU events (CUDA, D3D12, Vulkan)
    - Network events
    - Filesystem events
    - Registry events
    - Latency + entropy signatures
    """

    def __init__(self):
        self.events = deque(maxlen=2048)
        self.latency_samples = deque(maxlen=512)
        self.api_counts = defaultdict(int)
        self.last_update_ts = 0
        self.update_interval = 0.050  # 50 ms refresh

        # Rolling metrics
        self.entropy_value = 0.0
        self.avg_latency_value = 0.0

        # Collapse/skim state
        self.collapse_flag = False
        self.skim_flag = False

    def ingest(self, api, key, result, latency_ms):
        """
        Ingest any event from any subsystem.
        """
        self.events.append((api, key, result, latency_ms))
        self.latency_samples.append(latency_ms)
        self.api_counts[api] += 1

        now = time.time()
        if now - self.last_update_ts > self.update_interval:
            self._recompute()
            self.last_update_ts = now

    def _recompute(self):
        """
        Recompute entropy, latency, and collapse/skim recommendations.
        """
        self.avg_latency_value = (
            sum(self.latency_samples) / len(self.latency_samples)
            if self.latency_samples else 0.0
        )

        # Shannon entropy over API distribution
        total = sum(self.api_counts.values())
        ent = 0.0
        if total > 0:
            for c in self.api_counts.values():
                p = c / total
                ent -= p * math.log2(p)
        self.entropy_value = ent

        # Collapse heuristic:
        # Low entropy + low latency + high repetition
        if self.entropy_value < 0.3 and self.avg_latency_value < 0.1:
            self.collapse_flag = True
        else:
            self.collapse_flag = False

        # Skim heuristic:
        # Very low entropy + high event rate = telemetry
        if self.entropy_value < 0.2 and len(self.events) > 200:
            self.skim_flag = True
        else:
            self.skim_flag = False

    def should_collapse(self):
        return self.collapse_flag

    def should_skim(self):
        return self.skim_flag

    def export_state(self):
        return {
            "entropy": self.entropy_value,
            "avg_latency": self.avg_latency_value,
            "collapse": self.collapse_flag,
            "skim": self.skim_flag,
            "event_count": len(self.events),
            "api_distribution": dict(self.api_counts),
        }
