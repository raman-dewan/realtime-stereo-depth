"""Choose the settings of this project and of four OpenCV modes with the same procedure.

python scripts/tune.py        (about 5 minutes)

Only the four tuning scenes are used. The four test scenes, on which the README reports errors,
play no role here. First all combinations of the smoothness settings are tried, then the filters
for the three best of them.
"""

from __future__ import annotations

from collections.abc import Callable
from itertools import product

import numpy as np
from middlebury import ROOT, TUNING, download, run_opencv, run_this_project, score

# Percent. Higher values lower the error on these scenes even further, but leave more of the picture
# unmeasured. These scenes consist of large flat surfaces, where gaps are easy to fill, and that is
# not true everywhere. OpenCV's manual recommends 5 to 15.
UNIQUENESS = (0, 5, 10, 15)

# Smallest connected area in pixels that is kept.
ISLANDS = (200, 400, 800)


def mean_error(run: Callable[..., np.ndarray], options: dict[str, int]) -> float:
    return float(np.mean([score(run(name, **options), name)["wrong"] for name in TUNING]))


def search(
    run: Callable[..., np.ndarray],
    smoothness: list[dict[str, int]],
    filters: list[dict[str, int]],
    start: dict[str, int],
) -> tuple[float, dict[str, int]]:
    def ranked(candidates: list[dict[str, int]]) -> list[tuple[float, dict[str, int]]]:
        return sorted(((mean_error(run, c), c) for c in candidates), key=lambda pair: pair[0])

    first = ranked([start | s for s in smoothness])
    return ranked([best | f for _, best in first[:3] for f in filters])[0]


def main() -> None:
    download()
    lines = ["method,wrong_percent_on_tuning_scenes,settings"]

    def report(method: str, result: tuple[float, dict[str, int]]) -> None:
        settings = " ".join(f"{key}={value}" for key, value in result[1].items())
        lines.append(f"{method},{result[0]:.3f},{settings}")
        print(lines[-1], flush=True)

    report(
        "this project",
        search(
            run_this_project,
            [
                {"small_step": s, "jump": j, "jump_at_edge": e}
                for s, j, e in product((24, 32, 40, 44, 48, 56), (64, 80, 96, 106), (32, 48, 64))
                if s <= e <= j and s + j <= 162
            ],
            [{"uniqueness": u, "min_island": i} for u, i in product(UNIQUENESS, ISLANDS)],
            {"uniqueness": 5, "min_island": 200},
        ),
    )
    for mode in ("HH", "HH4", "SGBM", "3WAY"):
        report(
            f"OpenCV {mode}",
            search(
                lambda name, mode=mode, **options: run_opencv(name, mode, **options),
                [
                    {"block": b, "p1": p1, "p2": p2, "cap": c}
                    for b, p1, p2, c in product(
                        (1, 3, 5), (4, 8, 16, 32), (16, 32, 64, 96), (15, 31, 63)
                    )
                    if p1 < p2
                ],
                [{"unique": u, "speckle": s} for u, s in product(UNIQUENESS, ISLANDS)],
                {"unique": 5, "speckle": 200},
            ),
        )
    (ROOT / "results").mkdir(exist_ok=True)
    (ROOT / "results" / "tuning.csv").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
