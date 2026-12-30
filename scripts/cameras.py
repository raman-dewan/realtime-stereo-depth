"""How much do more than two cameras help?

python scripts/cameras.py     downloads 30 MB, writes results/cameras.csv and figures/cameras.png

Seven Middlebury scenes were photographed from more than two places in a row: Tsukuba from five and
the others from nine. Four of them were used to choose the settings (see tune.py) and how the costs
of several cameras are averaged, so they are reported separately.

Unlike in evaluate.py, all pixels with a known depth count here, also those that the second camera
cannot see, and nothing is filled.
"""

from __future__ import annotations

import csv
import re
import subprocess
import tempfile
import urllib.parse
import urllib.request
from pathlib import Path

import cv2
import numpy as np
from middlebury import DATA, PROGRAM, ROOT, TUNING, read_pfm

# A copy of the Middlebury data on GitHub, in a fixed version. The photos that are also in OpenCV's
# test data are identical there.
SOURCE = (
    "https://raw.githubusercontent.com/weimin77/test_data/"
    "5a224b6dc1c5d71878b4e948e4efd02c860d6036/stereo/"
    + urllib.parse.quote("Middlebury Stereo Datasets/2001")
)

# Which photos are used. The first one is the reference, the second one stands at position 1.
FIVE_PHOTOS = {2: "34", 3: "342", 5: "34215"}
NINE_PHOTOS = {2: "26", 3: "260", 5: "26048", 9: "260134578"}
GROUPS = {
    "Tsukuba": (["tsukuba"], FIVE_PHOTOS),
    "Barn1 and Venus": (["barn1", "venus"], NINE_PHOTOS),
    "tuning scenes": (list(TUNING), NINE_PHOTOS),
}


def file_name(scene: str, view: str) -> str:
    return f"scene1.row3.col{view}.ppm" if scene == "tsukuba" else f"im{view}.ppm"


def fetch(scene: str, name: str) -> Path:
    target = DATA / "many_views" / scene / name
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(f"{SOURCE}/{scene}/{name}") as response:
            target.write_bytes(response.read())
    return target


def measure(scene: str, views: str, picture: Path, disparities: int = 64) -> np.ndarray:
    reference, right, *others = views
    baseline = int(right) - int(reference)
    command = [PROGRAM, fetch(scene, file_name(scene, reference))]
    command += [fetch(scene, file_name(scene, right)), picture]
    command += ["--fill", "0", "--disparities", str(disparities)]
    command += ["--pfm", picture.with_suffix(".pfm")]
    for view in others:
        position = (int(view) - int(reference)) / baseline
        command += ["--camera", f"{position}={fetch(scene, file_name(scene, view))}"]
    subprocess.run(command, check=True)
    return read_pfm(picture.with_suffix(".pfm"))


def shares(scene: str, views: str, folder: Path) -> np.ndarray:
    """Percent of the pixels with a correct depth, with a wrong one, and with none."""
    name, scale = ("truedisp.row3.col3.pgm", 16) if scene == "tsukuba" else ("disp2.pgm", 8)
    true = cv2.imread(str(fetch(scene, name)), 0).astype(np.float32) / scale
    found = measure(scene, views, folder / "map.png")[true > 0]
    off = np.abs(found - true[true > 0]) > 1
    return 100 * np.array([np.mean(~off), np.mean(off & (found >= 0)), np.mean(found < 0)])


def times_per_frame() -> dict[int, list[float]]:
    """Milliseconds with one and with two threads. The best of several rounds counts."""
    photos = [fetch("venus", "im2.ppm"), fetch("venus", "im6.ppm")]
    best = {cameras: [np.inf, np.inf] for cameras in NINE_PHOTOS}
    for _ in range(30):
        for cameras, times in best.items():
            for i, threads in enumerate(("1", "2")):
                command = [ROOT / "build" / "stereo_bench", *photos, "64", threads, "10"]
                command.append(str(cameras))
                text = subprocess.run(command, capture_output=True, text=True, check=True).stdout
                times[i] = min(times[i], float(re.search(r"([\d.]+) ms per frame", text).group(1)))
    return best


def draw(folder: Path) -> None:
    photo = cv2.imread(str(fetch("tsukuba", file_name("tsukuba", "3"))))
    parts = [("Tsukuba", photo)]
    for cameras, views in FIVE_PHOTOS.items():
        measure("tsukuba", views, folder / "map.png", disparities=18)
        parts.append((f"{cameras} cameras", cv2.imread(str(folder / "map.png"))))
    columns = []
    for text, picture in parts:
        strip = np.full((26, picture.shape[1], 3), 255, np.uint8)
        cv2.putText(
            strip, text, (2, 18), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (40, 40, 40), 1, cv2.LINE_AA
        )
        columns += [np.vstack([strip, picture]), np.full((314, 10, 3), 255, np.uint8)]
    cv2.imwrite(str(ROOT / "figures" / "cameras.png"), np.hstack(columns[:-1]))


def main() -> None:
    rows = [["cameras", "scenes", "correct", "wrong", "unknown", "ms_1_thread", "ms_2_threads"]]
    times = times_per_frame()
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        for group, (scenes, choices) in GROUPS.items():
            for cameras, views in choices.items():
                mean = np.mean([shares(scene, views, folder) for scene in scenes], axis=0)
                numbers = [*mean, *times[cameras]]
                rows.append([str(cameras), group, *(f"{number:.1f}" for number in numbers)])
        draw(folder)
    with open(ROOT / "results" / "cameras.csv", "w", newline="") as file:
        csv.writer(file, lineterminator="\n").writerows(rows)
    for row in rows:
        print("  ".join(f"{cell:>15}" for cell in row))


if __name__ == "__main__":
    main()
