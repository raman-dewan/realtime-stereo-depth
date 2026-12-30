"""Draw the pictures of the README: python scripts/make_figures.py"""

from __future__ import annotations

import subprocess
import tempfile
from pathlib import Path

import cv2
import numpy as np
from middlebury import DATA, PROGRAM, ROOT, SCENES, TEST, download
from PIL import Image

FIGURES = ROOT / "figures"
WHITE = 255

# Search range and end of the colour scale. The first two scenes are far away and have small
# disparities, so they get a smaller range than the usual 64.
RANGE = {"tsukuba": 18, "venus": 24, "teddy": 64, "cones": 64}


def measure(name: str, folder: Path) -> tuple[np.ndarray, np.ndarray]:
    """Depth map as the program draws it, and the 3-D points it writes (x y z r g b)."""
    photos = [DATA / name / "im2.png", DATA / name / "im6.png"]
    picture, cloud = folder / "map.png", folder / "cloud.ply"
    # The focal length of this camera is not published. 1000 pixels gives natural proportions.
    options = ["--disparities", str(RANGE[name]), "--fill", "0"]
    options += ["--ply", cloud, "--focal", "1000", "--baseline", "0.1"]
    subprocess.run([PROGRAM, *photos, picture, *options], check=True)
    points = np.loadtxt(cloud, skiprows=10)
    return cv2.imread(str(picture)), points


def true_picture(name: str) -> np.ndarray:
    """The true disparities in the colours of the program."""
    true = cv2.imread(str(DATA / name / "disp2.png"), 0).astype(np.float32) / SCENES[name]
    value = np.clip(true / RANGE[name], 0, 1)
    ramps = [np.clip(1.5 - np.abs(4 * value - centre), 0, 1) for centre in (1, 2, 3)]  # b, g, r
    picture = np.rint(255 * np.stack(ramps, axis=2)).astype(np.uint8)
    picture[true == 0] = 0
    return picture


def label(text: str, width: int) -> np.ndarray:
    strip = np.full((26, width, 3), WHITE, np.uint8)
    cv2.putText(strip, text, (2, 18), cv2.FONT_HERSHEY_SIMPLEX, 0.5, (40, 40, 40), 1, cv2.LINE_AA)
    return strip


def comparison(folder: Path) -> np.ndarray:
    """Photo, truth and measurement for the four test scenes."""
    columns = []
    for name in TEST:
        photo = cv2.imread(str(DATA / name / "im2.png"))
        parts = []
        for text, picture in (
            (f"{name.capitalize()}: left photo", photo),
            ("True depth", true_picture(name)),
            ("Measured", measure(name, folder)[0]),
        ):
            small = cv2.resize(picture, (300, 250), interpolation=cv2.INTER_AREA)
            parts += [label(text, 300), small]
        columns.append(np.vstack(parts))
    gap = np.full((columns[0].shape[0], 10, 3), WHITE, np.uint8)
    return np.hstack([part for column in columns for part in (column, gap)][:-1])


def view(points: np.ndarray, yaw: float, pitch: float, size: tuple[int, int]) -> np.ndarray:
    """The coloured points seen from a camera that circles around the middle of the scene."""
    width, height = size
    centre = np.array([0, 0, np.median(points[:, 2])])
    cy, sy, cp, sp = np.cos(yaw), np.sin(yaw), np.cos(pitch), np.sin(pitch)
    turn = np.array([[1, 0, 0], [0, cp, -sp], [0, sp, cp]]) @ np.array(
        [[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]
    )
    seen = (points[:, :3] - centre) @ turn.T + centre
    focal = 1000 * width / 450
    x = np.rint(seen[:, 0] / seen[:, 2] * focal + width / 2).astype(int)
    y = np.rint(seen[:, 1] / seen[:, 2] * focal + height / 2).astype(int)
    canvas = np.full((height + 2, width + 2, 3), 24, np.uint8)
    order = np.argsort(-seen[:, 2])  # far points first, so that near ones cover them
    order = order[(x[order] >= 0) & (x[order] < width) & (y[order] >= 0) & (y[order] < height)]
    for dy, dx in ((0, 1), (1, 0), (1, 1), (0, 0)):  # every point covers 2 x 2 pixels
        canvas[y[order] + dy, x[order] + dx] = points[order, 3:].astype(np.uint8)
    return canvas[:height, :width]


def animation(points: np.ndarray, path: Path) -> None:
    angles = np.linspace(0, 2 * np.pi, 28, endpoint=False)
    frames = [
        Image.fromarray(view(points, 0.15 * np.sin(a), 0.05 * np.cos(a), (400, 333)))
        for a in angles
    ]
    palette = frames[0].quantize(96, dither=Image.Dither.NONE)
    frames = [frame.quantize(palette=palette, dither=Image.Dither.NONE) for frame in frames]
    frames[0].save(
        path, save_all=True, append_images=frames[1:], duration=70, loop=0, optimize=True
    )


def main() -> None:
    download()
    FIGURES.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        cv2.imwrite(str(FIGURES / "scenes.png"), comparison(folder))
        animation(measure("cones", folder)[1], FIGURES / "cones_3d.gif")
    print("wrote", *sorted(p.name for p in FIGURES.iterdir()))


if __name__ == "__main__":
    main()
