# How it works

This page explains the ideas behind the code, in the order the data flows. Each part names the file to read next to it.

## 1. From shift to distance

Two cameras look in the same direction, side by side. A point that is in column 100 of the left photo appears a little
further left in the right photo, say in column 80. The shift, 20 pixels, is called the **disparity**. Near things shift a
lot, far things hardly at all:

```
distance = focal length x baseline / disparity
```

With a focal length of 1000 pixels and cameras 0.1 m apart, a disparity of 50 means 2 m and a disparity of 10 means 10 m.
It also follows that far distances are less certain: an error of one pixel means 4 cm at 2 m, but 1 m at 10 m.

So the whole task is to find the disparity of every pixel. The photos are rectified, so the partner of a pixel is always
in the same row. (`src/cloud.cpp`)

## 2. Describing a pixel

Grey values are a poor description, because two cameras never have exactly the same brightness. The **census transform**
asks instead which neighbours are darker than the pixel itself. An example with only 8 neighbours:

```
80 20 90        no  yes no
70 60 10   ->   no   -  yes    ->   0 1 0 0 1 0 0 1
65 99 30        no  no  yes
```

If the second camera is brighter, all numbers grow, but the answers stay the same. The program uses a window of 9 x 7
pixels, so 62 answers, and stores them in one 64-bit number. (`census_transform` in `src/cost.cpp`)

## 3. Comparing two pixels

Two descriptions are compared by counting the answers that differ. The CPU does this with two instructions, `xor` and
`popcount`. The difference of the grey values is added, up to 31, because it helps on surfaces with little texture.

This gives a **matching cost** from 0 (equal) to 93 for every pixel and every possible disparity: 10.8 million numbers for
a photo of 450 x 375 pixels and 64 disparities. (`matching_cost` in `src/cost.cpp`)

## 4. Listening to the neighbours

Simply taking the cheapest disparity gives a noisy result, because many pixels look alike. But the world is mostly smooth:
neighbouring pixels usually have the same depth. Semi-global matching walks through the image along straight paths. The
**path cost** of a pixel is its own matching cost plus the cheapest way to get there from the pixel before:

* keep the disparity: free,
* change it by 1, as on a slanted surface: costs `small`,
* jump to any other disparity: costs `jump`.

Example with three disparities, `small = 2` and `jump = 6`:

| Disparity | 0 | 1 | 2 |
|---|---|---|---|
| Path cost of the pixel before | 5 | 0 | 9 |
| Matching cost of this pixel | 1 | 2 | 8 |
| Cheapest way to get here | 0 + 2 (from 1) | 0 (stay) | 0 + 2 (from 1) |
| Path cost of this pixel | 3 | **2** | 10 |

On its own the pixel would choose disparity 0. Together with its neighbour it chooses 1. This example is the unit test
`Aggregate.FollowsTheExampleInTheDesignNotes`.

In every step the smallest cost of the pixel before is subtracted. That does not change which disparity is cheapest, but
it keeps the numbers from growing along the path.

A jump is cheaper where the brightness changes, because that is where one object ends and another begins.

Eight paths arrive at every pixel: from the left, the right, above, below and the four diagonals. Their costs are added.
Four of them can be followed while reading the image like a page, the other four while reading it backwards. These two
passes run in two threads. (`src/aggregate.cpp`)

## 5. Deciding

The disparity with the smallest sum wins (`src/select.cpp`). Three things happen before it is accepted:

* **Refinement.** The costs at the winner and its two neighbours are joined by a parabola. The lowest point of the
  parabola is the answer, which gives fractions of a pixel. Costs of 500, 100 and 300 at the disparities 2, 3 and 4 give
  3.17.
* **Uniqueness.** If a different disparity costs less than 15 % more, the pixel is ambiguous and stays unknown.
* **Agreement.** A pixel of the second photo shows one thing only, so it can be the partner of one pixel only. If several
  pixels want it, the one with the lowest cost gets it. The others stay unknown, unless they have nearly the same
  disparity. This finds the areas that only one camera can see, such as the wall just left of a person.

## 6. More than two cameras

The cameras stand in a row. The camera whose photo gets a depth map is at position 0, and the distance to the second
camera is one baseline. A camera at -0.5 stands half a baseline to the left. A point with disparity 20 lies 20 columns
further left in the photo of the camera at 1, and 10 columns further right in the photo of the camera at -0.5. One
disparity therefore says where to look in every photo.

Each photo gives a matching cost, and the costs are averaged (`CameraAverage` in `src/cost.cpp`). There is one problem:
something near may hide the point from some of the cameras. They compare the wrong things then, and their costs are high
although the disparity is right. That is why the cheaper half of the cameras counts four times as much as the rest.
Costs of 4, 10, 20 and 30 give

```
(4 x 4 + 4 x 10 + 20 + 30) / 10 = 10.6
```

Why does the rest count at all? In the first version it did not, and five cameras were worse than three: 96.7 % correct
pixels on the tuning scenes instead of 97.6 %. The cameras next to the reference camera were the reason. Their photos
look almost like its own, so their costs are low, and they often were the cheaper half. But for them the disparities 20
and 21 look the same as well. The cameras further away measure the depth much better, and nobody listened to them. With
the weights, five cameras reach 97.3 %, and three 97.7 %.

Cameras that would see the partner outside their photo are left out. In the end, at least half of the remaining ones
must agree in the sense of section 5.

Everything after the matching cost works as before, because the costs of all cameras end up in the same table. A further
camera takes about 15 ms per frame on one thread, mostly for its comparisons.

## 7. Tidying up

Groups of fewer than 400 connected pixels are removed, because small islands are usually mistakes. A 3 x 3 median filter
removes single outliers without blurring edges. If wanted, gaps are filled from the farther of the two neighbours in the
row, since most gaps are background that is hidden behind something. (`src/clean.cpp`)

## 8. What makes it fast

Times for two cameras, 450 x 375 pixels, 64 disparities, one thread:

| Step | Before | After | What changed |
|---|---|---|---|
| Eight directions | 24 ms | 19 ms | The four paths of a pass share one loop. All costs fit into 8 bits, so one instruction handles 32 disparities. |
| Median filter | 15.8 ms | 2.7 ms | Three rows of three are sorted with minimum and maximum, which works for 8 pixels at once. Only pixels next to a gap take the slow way. |
| Matching cost | 7.1 ms | 4.6 ms | The right row is stored backwards, so that the disparities 0, 1, 2, ... walk forwards through memory. |
| Census transform | 4.9 ms | 1.8 ms | Eight answers are collected in a byte before they go into the 64-bit number. |

There is no assembly and there are no CPU-specific commands in the code. The loops are written so that GCC and Clang can
turn them into SIMD instructions by themselves.

The 8-bit costs only work because there is an upper limit: a path cost is never larger than 93 + `jump`. The program
refuses penalties that would go beyond 255.

## 9. How correctness is checked

* `tests/test_aggregate.cpp` contains the formula of section 4 a second time, written as directly as possible with
  ordinary whole numbers. The fast version must give exactly the same sums for random input, with the largest allowed
  penalties, for images down to a single pixel, and for one and two threads.
* Artificial scenes with known depth check the whole program: a square in front of a wall, a slanted wall with fractions
  of a pixel, a second camera that is 30 % darker, a third camera that sees what the second cannot, and five cameras of
  which one is broken.
* The tests also run with sanitizers, which report memory errors and threads that touch the same data at the same time.
* `scripts/evaluate.py` and `scripts/cameras.py` compare real photos with their true depth.

## 10. What did not help

These ideas were tried and dropped, because they did not lower the error on the tuning scenes:

* Counting a neighbour as darker only if it is darker by 1, 2 or 4 grey levels, to be less sensitive to noise.
* Choosing the side from which a gap is filled by comparing the costs of both.
* Keeping ambiguous pixels if they are connected to a reliable surface.
* With more than two cameras: averaging all of them equally, taking the better of the left and the right side, or
  estimating costs between two columns.
