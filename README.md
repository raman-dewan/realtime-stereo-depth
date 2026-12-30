# Real-time stereo depth

[![CI](https://github.com/raman-dewan/realtime-stereo-depth/actions/workflows/ci.yml/badge.svg)](https://github.com/raman-dewan/realtime-stereo-depth/actions/workflows/ci.yml)

![A scene seen from a moving viewpoint](figures/cones_3d.gif)

*Computed from a single pair of photos. Only one of the two cameras could see the black areas, so their depth is left open.*

A C++20 program that measures how far away everything in a photo is. It compares the photo with one or more others that
were taken a little further to the left or right, much like two eyes do. The method is semi-global matching, which cars
and robots use to see in 3-D. All of it is implemented here in plain C++. It runs on the CPU and does not need OpenCV.

## Results with two cameras

Four photo pairs of the [Middlebury benchmark](https://vision.middlebury.edu/stereo/), for which the true depth is known.
A pixel is wrong if its disparity (its shift between the two photos) is off by more than one pixel.

| | Wrong pixels | Wrong among measured pixels | Time, 1 thread | Time, 2 threads |
|---|---|---|---|---|
| **This project** (8 directions) | **3.5 %** | **1.6 %** | 37 ms | 23 ms |
| OpenCV HH (8 directions) | 4.0 % | 2.3 % | 50 ms | 50 ms |
| OpenCV HH4 (4 directions) | 3.7 % | 2.7 % | 41 ms | 25 ms |
| OpenCV SGBM, the default (5 directions) | 4.3 % | 3.4 % | 29 ms | 29 ms |
| OpenCV 3WAY (3 directions) | 3.6 % | 2.6 % | 21 ms | 12 ms |

* **As accurate as OpenCV's best mode**, and it makes fewer mistakes where it claims to know the depth. It leaves 6 % of
  the visible pixels open instead of guessing. For the first column, everybody's gaps are filled by the same simple rule.
* **Twice as fast as OpenCV's mode with the same eight directions** when two threads are used; that mode only uses one.
  OpenCV's three-direction mode is still almost twice as fast as this project.
* The settings of all five were chosen by the same search on four *other* scenes ([`scripts/tune.py`](scripts/tune.py)).
* Times are for 450 x 375 pixels and 64 disparities on two cores of a 2.1 GHz Xeon, with OpenCV 5.1.0 from pip. This
  project needs 41 ms for 640 x 480 pixels with two threads.

![Photos, true depth and measured depth](figures/scenes.png)

*Red is near, blue is far, black is unknown. The dark blue edge of Tsukuba is a mistake: these photos have a dark frame,
which looks the same in both.*

## More than two cameras

Next to every object there is a strip of background that only one of two cameras can see, and its depth cannot be
measured. A camera on the other side sees most of these strips. The program takes up to 33 cameras that stand in a row,
at any distance from each other.

![Depth map of Tsukuba with two, three and five cameras](figures/cameras.png)

| Cameras | Tsukuba: correct / wrong / open | Barn1 and Venus: correct / wrong / open | Time, 1 thread | Time, 2 threads |
|---|---|---|---|---|
| 2 | **86.2** / 2.3 / 11.5 % | **94.3** / 1.2 / 4.5 % | 35 ms | 21 ms |
| 3 | **88.6** / 3.0 / 8.4 % | **97.4** / 1.7 / 1.0 % | 52 ms | 30 ms |
| 5 | **91.5** / 3.0 / 5.5 % | **97.0** / 1.7 / 1.3 % | 85 ms | 54 ms |
| 9 | only five photos exist | **97.3** / 1.6 / 1.1 % | 144 ms | 81 ms |

* **The third camera helps most.** On Barn1 and Venus the open pixels fall from 4.5 % to 1.0 %. Some of the new ones are
  wrong.
* **Even more cameras help where the scene is difficult.** Tsukuba, a dark office full of small things, gains again from
  five. Barn1 and Venus consist of a few large surfaces and do not.
* These numbers cannot be compared with the first table. Here all pixels with a known depth count, also those that only
  one camera sees, and no gaps are filled. Times are for 434 x 383 pixels.

## How it works

1. **Compare.** Every pixel is described by which of its 62 neighbours are darker than itself (census transform). This
   description is compared with up to 256 candidates in every other photo.
2. **Agree.** A single pixel is easily fooled, so it also listens to its neighbours in eight directions. Changing depth
   from one pixel to the next costs a penalty, and less so where the brightness jumps, because objects end there.
3. **Decide.** The cheapest candidate wins and is refined to a fraction of a pixel. It is rejected if another one is
   almost as good, or if more than half of the other cameras say that their pixel already belongs to somebody else.
4. **Tidy up.** Small islands are removed and a median filter smooths the rest.

[docs/DESIGN.md](docs/DESIGN.md) explains each step with small examples, what makes it fast, and which ideas did not help.

## Try it

You need CMake 3.16 and a compiler with C++20 (GCC 11, Clang 14 or newer). The first configuration downloads GoogleTest.

```bash
git clone https://github.com/raman-dewan/realtime-stereo-depth && cd realtime-stereo-depth
cmake -S . -B build && cmake --build build -j
ctest --test-dir build

pip install numpy opencv-python-headless pillow
python scripts/middlebury.py                     # downloads the photos (3 MB) to data/
./build/stereo_depth data/cones/im2.png data/cones/im6.png depth.png
./build/stereo_bench data/cones/im2.png data/cones/im6.png
python scripts/evaluate.py                       # the first table above, on your computer
python scripts/cameras.py                        # the second one
```

`depth.png` shows near things in red. To get a 3-D model that MeshLab or Blender can open, add the focal length of the
camera in pixels and the distance between the two cameras:

```bash
./build/stereo_depth left.png right.png depth.png --ply scene.ply --focal 1000 --baseline 0.1
```

Further cameras are added with their position. The left photo stands at 0 and the right one at 1, so a camera at the same
distance on the other side stands at -1:

```bash
./build/stereo_depth middle.png right.png depth.png --camera -1=left.png --camera 2=far_right.png
```

Your own photos must be rectified, which means that every point lies in the same row of all of them. OpenCV's
`stereoRectify` does this for a calibrated pair of cameras.

## What is in the repository

```
include/stereo/, src/   cost.cpp       census transform and matching cost
                        aggregate.cpp  the eight directions
                        select.cpp     winner, refinement, do the other cameras agree?
                        clean.cpp      islands, median filter, gaps
                        cloud.cpp      depth and 3-D points
                        matcher.cpp    all steps in order
apps/                   stereo_depth (command line) and stereo_bench (timing)
tests/                  47 tests; one compares the fast code with a slow, direct version of the formula
scripts/                download, tuning, comparison with OpenCV, more cameras, figures
results/                the measured numbers
```

The tests run on GitHub Actions with GCC, with Clang, and with sanitizers that look for memory errors and for threads
getting in each other's way.

## Limitations

* Four test scenes are few. Differences like 3.5 % against 3.6 % mean nothing; 3.5 % against 4.3 % might.
* Even walls, shiny surfaces and repeating patterns remain hard. Neural networks do better there, at a much higher cost.
* It uses at most two threads and needs 3 bytes per pixel and disparity: 59 MB for 640 x 480 with 64 disparities, 354 MB
  for 1280 x 720 with 128. More cameras need hardly any more memory.
* The photos must be rectified already, and all cameras must look in the same direction. Photos from all around an
  object need a different method.

## Sources

* H. Hirschmüller, *Stereo processing by semiglobal matching and mutual information*, IEEE TPAMI 2008: the method.
* R. Zabih and J. Woodfill, *Non-parametric local transforms for computing visual correspondence*, ECCV 1994: the census
  transform.
* X. Mei et al., *On building an accurate stereo matching system on graphics hardware*, ICCV Workshops 2011: combining
  census and brightness.
* S. B. Kang, R. Szeliski and J. Chai, *Handling occlusions in dense multi-view stereo*, CVPR 2001: choosing the
  cameras that match best for every pixel.
* D. Scharstein and R. Szeliski, IJCV 2002 and CVPR 2003: the Middlebury photos, shown here with the permission given on
  their website.
* [stb](https://github.com/nothings/stb) by Sean Barrett, public domain: reading and writing image files.

## License

MIT
