# syntheticmind/gpu/gpu_classifier.py

import time
import math
from collections import deque, defaultdict

class GPUWorkloadProfile:
    """
    Unified GPU workload profile combining CUDA, D3D12, and Vulkan signals.
    """

    def __init__(self):
        self.cuda_alloc_bytes = 0
        self.cuda_free_count = 0
        self.cuda_kernel_launches = 0

        self.d3d12_committed_bytes = 0
        self.d3d12_heap_bytes = 0
        self.d3d12_resource_creates = 0

        self.vk_alloc_bytes = 0
        self.vk_free_count = 0
        self.vk_buffer_creates = 0
        self.vk_image_creates = 0

        self.latency_samples = deque(maxlen=256)
        self.event_history = deque(maxlen=512)

    def add_event(self, api, key, result, latency_ms):
        self.event_history.append((api, key, result, latency_ms))
        self.latency_samples.append(latency_ms)

        if api == "cuMemAlloc":
            self.cuda_alloc_bytes += int(key.split("_")[-1])
        elif api == "cuMemFree":
            self.cuda_free_count += 1
        elif api == "cuLaunchKernel":
            self.cuda_kernel_launches += 1

        elif api == "CreateCommittedResource":
            # key example: d3d12_committed_size_123456
            size = int(key.split("_")[3])
            self.d3d12_committed_bytes += size
            self.d3d12_resource_creates += 1

        elif api == "CreateHeap":
            size = int(key.split("_")[3])
            self.d3d12_heap_bytes += size

        elif api == "CreatePlacedResource":
            size = int(key.split("_")[3])
            self.d3d12_resource_creates += 1

        elif api == "vkAllocateMemory":
            size = int(key.split("_")[3])
            self.vk_alloc_bytes += size
        elif api == "vkFreeMemory":
            self.vk_free_count += 1
        elif api == "vkCreateBuffer":
            self.vk_buffer_creates += 1
        elif api == "vkCreateImage":
            self.vk_image_creates += 1

    def avg_latency(self):
        if not self.latency_samples:
            return 0.0
        return sum(self.latency_samples) / len(self.latency_samples)

    def entropy(self):
        """
        Compute a simple entropy score based on event diversity.
        """
        counts = defaultdict(int)
        for api, _, _, _ in self.event_history:
            counts[api] += 1

        total = len(self.event_history)
        if total == 0:
            return 0.0

        ent = 0.0
        for c in counts.values():
            p = c / total
            ent -= p * math.log2(p)
        return ent


class GPUBehaviorClass:
    RENDERING = "rendering"
    COMPUTE = "compute"
    PHYSICS = "physics"
    AI = "ai"
    COPY = "copy"
    RAYTRACING = "raytracing"
    TELEMETRY = "telemetry"
    UNKNOWN = "unknown"


class GPUClassifier:
    """
    Unified GPU classifier that merges CUDA, D3D12, and Vulkan signals.
    """

    def __init__(self):
        self.profile = GPUWorkloadProfile()

    def ingest(self, api, key, result, latency_ms):
        self.profile.add_event(api, key, result, latency_ms)

    def classify(self):
        p = self.profile

        # Heuristics for workload classification
        if p.cuda_kernel_launches > 50 and p.avg_latency() < 0.2:
            return GPUBehaviorClass.AI

        if p.d3d12_resource_creates > 100 and p.entropy() < 1.0:
            return GPUBehaviorClass.RENDERING

        if p.vk_buffer_creates > 50 and p.vk_image_creates > 20:
            return GPUBehaviorClass.RENDERING

        if p.cuda_alloc_bytes > 1_000_000_000:
            return GPUBehaviorClass.COMPUTE

        if p.d3d12_heap_bytes > 500_000_000:
            return GPUBehaviorClass.RAYTRACING

        if p.entropy() < 0.3 and len(p.event_history) > 50:
            return GPUBehaviorClass.TELEMETRY

        return GPUBehaviorClass.UNKNOWN

    def collapse_recommendation(self):
        """
        Decide whether to collapse repeated GPU workloads.
        """
        p = self.profile
        if p.entropy() < 0.2 and p.avg_latency() < 0.1:
            return True
        return False

    def skim_recommendation(self):
        """
        Decide whether to skim GPU telemetry workloads.
        """
        if self.classify() == GPUBehaviorClass.TELEMETRY:
            return True
        return False

    def export_state(self):
        """
        Export a compact state summary for BitDrop.
        """
        return {
            "class": self.classify(),
            "avg_latency": self.profile.avg_latency(),
            "entropy": self.profile.entropy(),
            "collapse": self.collapse_recommendation(),
            "skim": self.skim_recommendation(),
        }
