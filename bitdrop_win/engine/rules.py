from dataclasses import dataclass
from typing import Optional, Dict, Any


@dataclass
class RuleBand:
    """
    A single adaptive rule band.

    Each band defines:
      - when to collapse
      - when to skim
      - how aggressive to be
      - entropy thresholds
      - tag requirements
    """
    name: str
    min_hits: int
    max_entropy: float
    allow_skim: bool
    allow_cache: bool
    required_tags: Optional[set] = None
    weight: float = 1.0  # future use: weighted scoring


class RuleBands:
    """
    A collection of rule bands that the engine can query.

    This is the Windows equivalent of your BitDrop quantum bands.
    """

    def __init__(self):
        self.bands: Dict[str, RuleBand] = {}

        # Default bands (v0)
        self.add_band(
            RuleBand(
                name="low_entropy_repetitive",
                min_hits=5,
                max_entropy=0.25,
                allow_skim=True,
                allow_cache=True,
                required_tags={"background", "telemetry", "noise"},
                weight=1.0,
            )
        )

        self.add_band(
            RuleBand(
                name="medium_entropy_cache",
                min_hits=3,
                max_entropy=0.50,
                allow_skim=False,
                allow_cache=True,
                required_tags=None,
                weight=0.7,
            )
        )

        self.add_band(
            RuleBand(
                name="high_entropy_pass",
                min_hits=9999,  # effectively never
                max_entropy=1.0,
                allow_skim=False,
                allow_cache=False,
                required_tags=None,
                weight=0.1,
            )
        )

    # --------------------------------------------------------------

    def add_band(self, band: RuleBand):
        self.bands[band.name] = band

    # --------------------------------------------------------------

    def select_band(
        self,
        entropy: float,
        hit_count: int,
        tags: set,
    ) -> Optional[RuleBand]:
        """
        Select the best matching rule band for a given pattern.
        """
        best_band = None
        best_score = -1.0

        for band in self.bands.values():
            # Entropy check
            if entropy > band.max_entropy:
                continue

            # Hit count check
            if hit_count < band.min_hits:
                continue

            # Tag requirement check
            if band.required_tags and not (tags & band.required_tags):
                continue

            # Score band
            score = band.weight * (1.0 - entropy)
            if score > best_score:
                best_score = score
                best_band = band

        return best_band

    # --------------------------------------------------------------

    def evaluate(
        self,
        entropy: float,
        hit_count: int,
        tags: set,
    ) -> Dict[str, Any]:
        """
        Return a dict describing what actions are allowed:
          - allow_cache
          - allow_skim
          - band_name
        """
        band = self.select_band(entropy, hit_count, tags)

        if band is None:
            return {
                "band": None,
                "allow_cache": False,
                "allow_skim": False,
            }

        return {
            "band": band.name,
            "allow_cache": band.allow_cache,
            "allow_skim": band.allow_skim,
        }
