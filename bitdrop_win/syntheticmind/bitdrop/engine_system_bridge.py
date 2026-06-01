# syntheticmind/bitdrop/engine_system_bridge.py

from syntheticmind.bitdrop.system_router import SystemDecisionRouter

class BitDropSystemEngineBridge:
    """
    Bridges ALL events (CPU, GPU, network, memory, FS, registry)
    into the unified system-wide adaptive model.
    """

    def __init__(self, bitdrop_engine):
        self.engine = bitdrop_engine
        self.router = SystemDecisionRouter()

    def process_event(self, api, key, result, latency_ms):
        """
        Main entry point for ALL events from the hook DLLs.
        """
        decision = self.router.handle_event(api, key, result, latency_ms)

        if decision == "skim":
            return {"action": "skim"}

        if decision == "cache":
            return {"action": "cache"}

        return {"action": "pass"}

    def system_state(self):
        return self.router.export_state()
