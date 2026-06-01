import time
from dataclasses import dataclass
from typing import Dict, Tuple, Optional, Set


@dataclass
class SkimEntry:
    """
    Represents a pattern that has been marked as skim-worthy.
    """
    timestamp: float
    hits: int = 0
    reason: str = ""


class Skimmer:
    """
    Dedicated skimming subsystem for BitDrop-Windows.

    Responsibilities:
      - Track patterns that appear low-value
      - Promote patterns into skim table
      - Decay skim entries over time
      - Provide decisions to the engine
    """

    def __init__(
        self,
        decay_seconds: float = 30.0,
        min_hits: int = 50,
        entropy_threshold: float = 0.30,
        required_tags: Optional[Set[str]] = None,
    ):
        self.decay_seconds = decay_seconds
        self.min_hits = min_hits
        self.entropy_threshold = entropy_threshold
        self.required_tags = required_tags or {"background", "telemetry", "noise"}

        # (api, key) -> SkimEntry
        self._skim_table: Dict[Tuple[str, str], SkimEntry] = {}

    # ------------------------------------------------------------------

    def should_skim(self, api: str, key: str, now: float) -> bool:
        """
        Check if a pattern is currently marked as skim-worthy.
        """
        k = (api, key)
        entry = self._skim_table.get(k)
        if entry is None:
            return False

        # Decay logic
        if now - entry.timestamp > self.decay_seconds:
            del self._skim_table[k]
            return False

        entry.hits += 1
        return True

    # ------------------------------------------------------------------

    def evaluate_pattern(
        self,
        api: str,
        key: str,
        hit_count: int,
        entropy: float,
