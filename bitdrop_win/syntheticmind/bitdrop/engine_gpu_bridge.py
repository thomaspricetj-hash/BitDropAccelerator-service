# syntheticmind/bitdrop/engine_gpu_bridge.py

from syntheticmind.bitdrop.gpu_router import GPUDecisionRouter

class BitDropGPUEngineBridge:
    """
    Bridges GPU events from the hook DLLs into the BitDrop engine.
    """

    def __init__(self, bitdrop_engine):
        self.engine = bitdrop_engine
        self.router = GPUDecisionRouter()

    def process_gpu_event(self, api, key, result, latency_ms):
        """
        Main entry point for GPU events.
        """
        decision = self.router.handle_gpu_event(api, key, result, latency_ms)

        if decision == "skim":
            return {"action": "skim"}

        if decision == "cache":
            return {"action": "cache"}

        return {"action": "pass"}

    def gpu_state(self):
        return self.router.export_gpu_state()
