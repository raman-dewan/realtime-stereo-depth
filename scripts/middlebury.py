"""The eight Middlebury scenes with known depth, and how errors are counted on them.

python scripts/middlebury.py     downloads the photos to data/ (3 MB)

Scharstein and Szeliski, "A taxonomy and evaluation of dense two-frame stereo correspondence
algorithms", IJCV 2002, and "High-accuracy stereo depth maps using structured light", CVPR 2003.
"""

from __future__ import annotations

import subprocess
import tempfile
import urllib.request
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "data"
PROGRAM = ROOT / "build" / "stereo_depth"

# OpenCV keeps a copy of the photos in its own test data; this is a fixed version of it.
SOURCE = (
    "https://raw.githubusercontent.com/opencv/opencv_extra/"
    "74abb8ed2d0c2eea6af5dc74f613e820d4a49baf/testdata/cv/stereomatching/datasets"
)

# Name and scale: the files store the true disparity times this number, and 0 for unknown.
TUNING = {"barn2": 8, "bull": 8, "poster": 8, "sawtooth": 8}
TEST = {"tsukuba": 16, "venus": 8, "teddy": 4, "cones": 4}
SCENES = TUNING | TEST
DISPARITIES = 64


def download() -> None:
    for name in SCENES:
        for file in ("im2.png", "im6.png", "disp2.png", "disp6.png"):
            target = DATA / name / file
            if target.exists() or (name == "tsukuba" and file == "disp6.png"):
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with urllib.request.urlopen(f"{SOURCE}/{name}/{file}") as response:
                target.write_bytes(response.read())
            print("downloaded", target.relative_to(ROOT))


def truth(name: str) -> tuple[np.ndarray, np.ndarray]:
    """True disparities, and which pixels count: known, and visible to both cameras."""
    left = cv2.imread(str(DATA / name / "disp2.png"), 0).astype(np.float32) / SCENES[name]
    known = left > 0
    height, width = left.shape
    columns = np.arange(width)
    visible = np.zeros_like(known)
    right_file = DATA / name / "disp6.png"
    right = None
    if right_file.exists():
        right = cv2.imread(str(right_file), 0).astype(np.float32) / SCENES[name]
    for y in range(height):
        partner = np.rint(columns - left[y]).astype(int)
        inside = partner >= 0
        if right is not None:  # both cameras must agree on the disparity
            visible[y, inside] = np.abs(right[y, partner[inside]] - left[y, inside]) <= 1
        else:  # Tsukuba has no map for the right camera: nothing nearer may cover the partner
            nearest = np.zeros(width)
            here = known[y] & inside
            np.maximum.at(nearest, partner[here], left[y, here])
            visible[y, inside] = nearest[partner[inside]] <= left[y, inside] + 1
    return left, known & visible


def fill(disparity: np.ndarray) -> np.ndarray:
    """Fill unknown pixels (negative) from the farther of the two neighbours in the row."""
    result = disparity.copy()
    columns = np.arange(disparity.shape[1])
    for row in result:
        known = np.flatnonzero(row >= 0)
        if len(known) == 0:
            row[:] = 0
            continue
        before = np.searchsorted(known, columns, "right") - 1
        after = np.searchsorted(known, columns, "left")
        left = np.where(before >= 0, row[known[np.maximum(before, 0)]], np.inf)
        right = np.where(after < len(known), row[known[np.minimum(after, len(known) - 1)]], np.inf)
        row[:] = np.where(row >= 0, row, np.minimum(left, right))
    return result


def score(disparity: np.ndarray, name: str) -> dict[str, float]:
    """Errors in percent. A pixel is wrong if its disparity is off by more than one."""
    true, counts = truth(name)
    measured = counts & (disparity >= 0)
    wrong = np.abs(fill(disparity) - true) > 1
    return {
        "wrong": 100 * wrong[counts].mean(),  # after filling the gaps
        "measured": 100 * (disparity[counts] >= 0).mean(),
        "wrong_of_measured": 100 * wrong[measured].mean(),
    }


def read_pfm(path: Path) -> np.ndarray:
    _, size, _, values = path.read_bytes().split(b"\n", 3)
    width, height = map(int, size.split())
    return np.frombuffer(values, "<f4").reshape(height, width)[::-1].copy()


def run_this_project(name: str, **options: int) -> np.ndarray:
    """Disparities with gaps (-1). Options are those of stereo_depth, e.g. small_step=44."""
    settings = {"disparities": DISPARITIES, "fill": 0, **options}
    with tempfile.TemporaryDirectory() as folder:
        output = Path(folder) / "map.pfm"
        command = [PROGRAM, DATA / name / "im2.png", DATA / name / "im6.png"]
        command += [Path(folder) / "map.png", "--pfm", output]
        for key, value in settings.items():
            command += ["--" + key.replace("_", "-"), str(value)]
        subprocess.run(command, check=True)
        return read_pfm(output)


def opencv_matcher(mode: str, block: int, p1: int, p2: int, cap: int, unique: int, speckle: int):
    modes = {
        "HH": cv2.StereoSGBM_MODE_HH,
        "HH4": cv2.StereoSGBM_MODE_HH4,
        "SGBM": cv2.StereoSGBM_MODE_SGBM,
        "3WAY": cv2.StereoSGBM_MODE_SGBM_3WAY,
    }
    area = block * block
    return cv2.StereoSGBM_create(
        0, DISPARITIES, block, p1 * area, p2 * area, 1, cap, unique, speckle, 2, modes[mode]
    )


def opencv_input(name: str) -> tuple[np.ndarray, np.ndarray]:
    """Grey photos with 64 extra columns on the left. Without them OpenCV skips the first 64."""
    photos = (cv2.imread(str(DATA / name / file), 0) for file in ("im2.png", "im6.png"))
    left, right = (
        cv2.copyMakeBorder(p, 0, 0, DISPARITIES, 0, cv2.BORDER_REPLICATE) for p in photos
    )
    return left, right


def run_opencv(name: str, mode: str, **options: int) -> np.ndarray:
    result = opencv_matcher(mode, **options).compute(*opencv_input(name)).astype(np.float32) / 16
    result = result[:, DISPARITIES:]
    result[result < 0] = -1
    return result


if __name__ == "__main__":
    download()
