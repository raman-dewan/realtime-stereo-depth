"""Compare this project with OpenCV on the four test scenes: errors and time per frame.

python scripts/evaluate.py     writes results/accuracy.csv and results/speed.csv

The settings come from results/tuning.csv (see tune.py). Everybody works on the same grey photos,
and all gaps are filled by the same rule before errors are counted.
"""

from __future__ import annotations

import csv
import re
import subprocess
import time

import cv2
import numpy as np
from middlebury import (
    DATA,
    DISPARITIES,
    ROOT,
    TEST,
    download,
    opencv_input,
    opencv_matcher,
    run_opencv,
    run_this_project,
    score,
)

RESULTS = ROOT / "results"
SPEED_SCENE = "cones"  # 450 x 375 pixels
FRAMES = 20
ROUNDS = 20


def tuned_settings() -> dict[str, dict[str, int]]:
    with open(RESULTS / "tuning.csv") as file:
        return {
            row["method"]: {k: int(v) for k, v in (s.split("=") for s in row["settings"].split())}
            for row in csv.DictReader(file)
        }


def time_this_project(threads: int) -> float:
    photos = [DATA / SPEED_SCENE / "im2.png", DATA / SPEED_SCENE / "im6.png"]
    program = ROOT / "build" / "stereo_bench"
    command = [program, *photos, str(DISPARITIES), str(threads), str(FRAMES)]
    text = subprocess.run(command, capture_output=True, text=True, check=True).stdout
    return float(re.search(r"([\d.]+) ms per frame", text).group(1))


def time_opencv(mode: str, options: dict[str, int], threads: int) -> float:
    cv2.setNumThreads(threads)
    matcher = opencv_matcher(mode, **options)
    left, right = opencv_input(SPEED_SCENE)
    matcher.compute(left, right)
    times = []
    for _ in range(FRAMES):
        start = time.perf_counter()
        matcher.compute(left, right)
        times.append(1e3 * (time.perf_counter() - start))
    return float(np.median(times))


def best_times(methods: dict[str, dict[str, int]]) -> dict[tuple[str, int], float]:
    """Milliseconds per frame for every method, with one and with two threads.

    Whatever else runs on the computer disturbs the measurement. So the methods take turns, and for
    each of them the fastest of several rounds counts.
    """
    best: dict[tuple[str, int], float] = {}
    for _ in range(ROUNDS):
        for method, options in methods.items():
            for threads in (1, 2):
                if method == "this project":
                    time_per_frame = time_this_project(threads)
                else:
                    time_per_frame = time_opencv(method.split()[1], options, threads)
                key = (method, threads)
                best[key] = min(time_per_frame, best.get(key, np.inf))
    return best


def main() -> None:
    download()
    methods = tuned_settings()
    times = best_times(methods)
    accuracy = [["method", *TEST, "mean", "measured", "wrong_of_measured"]]
    speed = [["method", "ms_1_thread", "ms_2_threads"]]
    for method, options in methods.items():
        if method == "this project":
            maps = {name: run_this_project(name, **options) for name in TEST}
        else:
            maps = {name: run_opencv(name, method.split()[1], **options) for name in TEST}
        scores = [score(maps[name], name) for name in TEST]
        means = [
            np.mean([s[key] for s in scores]) for key in ("wrong", "measured", "wrong_of_measured")
        ]
        accuracy.append([method, *(f"{v:.2f}" for v in [*(s["wrong"] for s in scores), *means])])
        speed.append([method, *(f"{times[method, threads]:.1f}" for threads in (1, 2))])
    for name, table in (("accuracy", accuracy), ("speed", speed)):
        with open(RESULTS / f"{name}.csv", "w", newline="") as file:
            csv.writer(file, lineterminator="\n").writerows(table)
        print(name)
        for row in table:
            print("  ".join(f"{cell:>17}" if i else f"{cell:14}" for i, cell in enumerate(row)))


if __name__ == "__main__":
    main()
