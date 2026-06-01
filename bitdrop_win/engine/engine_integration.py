import time
from typing import Dict, Any, Tuple

from .bitdrop_engine import BitDropWinEngine
from .rules import RuleBands
from .skimmer import Skimmer


class BitDropIntegratedEngine:
    """
    High-level integration layer that combines:

      - BitDropWinEngine (core pattern tracking + caching)
      - RuleBands (adaptive collapse/skim logic)
      - Skimmer (dedicated skim subsystem)

    This is the real "brain" of BitDrop-Windows.
    """

    def __init__(self):
        self.core = BitDropWinEngine()
        self.rules = RuleBands()
        self.skimmer = Skimmer()

    # ------------------------------------------------------------------
    # Public API used by IPC server
    # ------------------------------------------------------------------

    def handle_query(self, api: str, key: str, tags: list) -> Dict[str, Any]:
        """
        Query phase:
          - Check skimmer
          - Check rule bands
          - Check cache
        """
        now = time.time()
        key_norm = key.lower()
        tags_set = set(tags or [])

        # Update pattern stats early (so rule bands have data)
        stats = self.core._update_pattern_stats(api, key_norm, tags_set, now)
        self.core._update_entropy_history(api, key_norm)

        # 1) Skimmer check
        if self.skimmer.should_skim(api, key_norm, now):
            return {"action": "skim"}

        # 2) Rule band evaluation
        entropy = self.core._entropy_for_api(api)
        band_info = self.rules.evaluate(entropy, stats.count, stats.tags)

        # 3) Cache check (only if band allows it)
        if band_info["allow_cache"]:
            entry = self.core._get_cache_entry(api, key_norm, now)
            if entry is not None:
                entry.hits += 1
                return {"action": "cache", "value": entry.value}

        # 4) Default: pass through
        return {"action": "pass"}

    # ------------------------------------------------------------------

    def handle_learn(
        self,
        api: str,
        key: str,
        result_value: Any,
        latency_ms: float,
        tags: list,
    ) -> None:
        """
        Learn phase:
          - Update stats
          - Update cache (if allowed)
          - Evaluate skimming promotion
        """
        now = time.time()
        key_norm = key.lower()
        tags_set = set(tags or [])

        # Update stats
        stats = self.core._update_pattern_stats(api, key_norm, tags_set, now)
        stats.last_latency_ms = latency_ms
        self.core._update_entropy_history(api, key_norm)

        # Rule band evaluation
        entropy = self.core._entropy_for_api(api)
        band_info = self.rules.evaluate(entropy, stats.count, stats.tags)

        # Cache update (if allowed)
        if band_info["allow_cache"]:
            self.core._maybe_update_cache(api, key_norm, result_value, stats, now)

        # Skimming promotion (if allowed)
        if band_info["allow_skim"]:
            reason = self.skimmer.evaluate_pattern(
                api=api,
                key=key_norm,
                hit_count=stats.count,
                entropy=entropy,
                tags=stats.tags,
                now=now,
            )
            if reason:
                print(f"[BitDropWin] SKIM PROMOTED: {api}|{key_norm} -> {reason}")

    # ------------------------------------------------------------------

    def snapshot_state(self) -> Dict[str, Any]:
        """
        Unified snapshot for debugging.
        """
        snap = self.core.snapshot_state()
        snap["skim_table"] = self.skimmer.snapshot()
        return snap
