# syntheticmind/bitdrop/system_router.py

from syntheticmind.bitdrop.system_model import SystemModel

class SystemDecisionRouter:
    """
    Routes all subsystem events into the unified system model.
    """

    def __init__(self):
        self.model = SystemModel()

    def handle_event(self, api, key, result, latency_ms):
        self.model.ingest(api, key, result, latency_ms)

        if self.model.should_skim():
            return "skim"

        if self.model.should_collapse():
            return "cache"

        return "pass"

    def export_state(self):
        return self.model.export_state()
