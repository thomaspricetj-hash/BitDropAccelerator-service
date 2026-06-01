# syntheticmind/bitdrop/gpu_router.py

from syntheticmind.gpu.gpu_integration import GPUIntegrationLayer

class GPUDecisionRouter:
    """
    Routes GPU events through the unified GPU classifier and returns
    collapse/skim/pass decisions for the BitDrop engine.
    """

    def __init__(self):
        self.gpu = GPUIntegrationLayer()

    def handle_gpu_event(self, api, key, result, latency_ms):
        """
        Called by the BitDrop IPC server for every GPU hook event.
        """
        self.gpu.ingest_event(api, key, result, latency_ms)

        if self.gpu.should_skim():
            return "skim"

        if self.gpu.should_collapse():
            return "cache"

        return "pass"

    def export_gpu_state(self):
        return self.gpu.export_state()
