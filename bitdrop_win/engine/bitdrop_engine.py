import time
import threading
from collections import defaultdict, deque
from dataclasses import dataclass, field
from typing import Dict, Tuple, Optional, Deque, Any


@dataclass
class CacheEntry:
    value: Any
    timestamp: float
    hits: int = 0


@dataclass
class PatternStats:
    count: int = 0
    last_timestamp: float = 0.0
    last_latency_ms: float = 0.0
    tags: set = field(default_factory=set)


class BitDropWinEngine:
    """
    Core BitDrop engine for Windows-side acceleration.

    This engine is intentionally generic:
      - It knows nothing about Windows APIs directly.
      - It operates on (api_name, key) pairs.
      - It tracks patterns, cache entries, and "entropy" of behavior.
      - It decides whether to:
          * pass through
          * collapse to cached result
          * skim (no-op / fake)
    """

    def __init__(
        self,
        cache_ttl_seconds: float = 5.0,
        min_hits_for_cache: int = 3,
        max_history: int = 256,
    ) -> None:
        # (api, key) -> CacheEntry
        self._cache: Dict[Tuple[str, str], CacheEntry] = {}

        # (api, key) -> PatternStats
        self._patterns: Dict[Tuple[str, str], PatternStats] = defaultdict(PatternStats)

        # Simple entropy-ish history: recent unique keys per API
        self._history: Dict[str, Deque[str]] = defaultdict(
            lambda: deque(maxlen=max_history)
        )

        # Skim table: (api, key) patterns we decided are low-value
        self._skim_table: Dict[Tuple[str, str], float] = {}

        self.cache_ttl_seconds = cache_ttl_seconds
        self.min_hits_for_cache = min_hits_for_cache

        # Lock for thread safety (multiple requests from hook DLL)
        self._lock = threading.RLock()

    # ------------------------------------------------------------------
    # Public API
    # ------------------------------------------------------------------

    def handle_query(
        self,
        api: str,
        key: str,
        tags: Optional[list] = None,
    ) -> Dict[str, Any]:
        """
        Handle a "query" from the hook layer before the real API is called.

        Returns a dict with:
          - action: "pass" | "cache" | "skim"
          - value: optional, when action == "cache" or "skim"
        """
        now = time.time()
        key_norm = key.lower()
        tags_set = set(tags or [])

        with self._lock:
            self._update_pattern_stats(api, key_norm, tags_set, now)
            self._update_entropy_history(api, key_norm)

            # 1) If this pattern is in skim table, we can skip it entirely
            if self._should_skim(api, key_norm):
                # For v0, we don't fabricate a value; we just signal "skim"
                return {"action": "skim"}

            # 2) If we have a valid cache entry, collapse to cached result
            cache_entry = self._get_cache_entry(api, key_norm, now)
            if cache_entry is not None:
                cache_entry.hits += 1
                return {"action": "cache", "value": cache_entry.value}

            # 3) Otherwise, pass through and let the real API run
            return {"action": "pass"}

    def handle_learn(
        self,
        api: str,
        key: str,
        result_value: Any,
        latency_ms: float,
        tags: Optional[list] = None,
    ) -> None:
        """
        Handle a "learn" event after the real API has been called.

        This lets the engine:
          - update pattern stats
          - decide whether to cache
          - decide whether to skim in the future
        """
        now = time.time()
        key_norm = key.lower()
        tags_set = set(tags or [])

        with self._lock:
            stats = self._update_pattern_stats(api, key_norm, tags_set, now)
            stats.last_latency_ms = latency_ms

            # Update entropy history as well
            self._update_entropy_history(api, key_norm)

            # Decide whether to cache this result
            self._maybe_update_cache(api, key_norm, result_value, stats, now)

            # Decide whether to mark this pattern as skim-worthy
            self._maybe_mark_skim(api, key_norm, stats)

    # ------------------------------------------------------------------
    # Internal helpers
    # ------------------------------------------------------------------

    def _update_pattern_stats(
        self,
        api: str,
        key_norm: str,
        tags: set,
        now: float,
    ) -> PatternStats:
        k = (api, key_norm)
        stats = self._patterns[k]
        stats.count += 1
        stats.last_timestamp = now
        stats.tags.update(tags)
        return stats

    def _update_entropy_history(self, api: str, key_norm: str) -> None:
        history = self._history[api]
        if not history or history[-1] != key_norm:
            history.append(key_norm)

    def _get_cache_entry(
        self,
        api: str,
        key_norm: str,
        now: float,
    ) -> Optional[CacheEntry]:
        k = (api, key_norm)
        entry = self._cache.get(k)
        if entry is None:
            return None
        if now - entry.timestamp > self.cache_ttl_seconds:
            # Expired
            del self._cache[k]
            return None
        return entry

    def _maybe_update_cache(
        self,
        api: str,
        key_norm: str,
        result_value: Any,
        stats: PatternStats,
        now: float,
    ) -> None:
        """
        Simple v0 policy:
          - If we've seen this pattern at least `min_hits_for_cache` times,
            we start caching its result.
        """
        if stats.count < self.min_hits_for_cache:
            return

        k = (api, key_norm)
        existing = self._cache.get(k)
        if existing is None:
            self._cache[k] = CacheEntry(value=result_value, timestamp=now, hits=0)
        else:
            # Refresh value + timestamp
            existing.value = result_value
            existing.timestamp = now

    def _entropy_for_api(self, api: str) -> float:
        """
        Very rough "entropy" proxy:
          - More unique keys in recent history => higher entropy.
          - Fewer unique keys => lower entropy (more repetition).
        """
        history = self._history[api]
        if not history:
            return 0.0
        unique_keys = len(set(history))
        total = len(history)
        return unique_keys / float(total)

    def _should_skim(self, api: str, key_norm: str) -> bool:
        k = (api, key_norm)
        if k in self._skim_table:
            return True
        return False

    def _maybe_mark_skim(self, api: str, key_norm: str, stats: PatternStats) -> None:
        """
        v0 skimming heuristic:
          - If a pattern is extremely repetitive AND tagged as low-value,
            we mark it as skim-worthy.

        You can refine this later with:
          - entropy thresholds
          - latency thresholds
          - tag combinations
        """
        entropy = self._entropy_for_api(api)
        k = (api, key_norm)

        # Example heuristic:
        #   - low entropy (lots of repetition)
        #   - high count
        #   - tagged as "telemetry" or "background"
        low_entropy = entropy < 0.3
        high_count = stats.count >= 50
        low_value_tag = bool(stats.tags & {"telemetry", "background", "noise"})

        if low_entropy and high_count and low_value_tag:
            self._skim_table[k] = time.time()

    # ------------------------------------------------------------------
    # Introspection / debugging
    # ------------------------------------------------------------------

    def snapshot_state(self) -> Dict[str, Any]:
        """
        Return a JSON-serializable snapshot of internal state
        for debugging / logging.
        """
        with self._lock:
            return {
                "cache_size": len(self._cache),
                "patterns": {
                    f"{api}|{key}": {
                        "count": stats.count,
                        "last_timestamp": stats.last_timestamp,
                        "last_latency_ms": stats.last_latency_ms,
                        "tags": sorted(stats.tags),
                    }
                    for (api, key), stats in self._patterns.items()
                },
                "skim_table": [f"{api}|{key}" for (api, key) in self._skim_table.keys()],
            }
