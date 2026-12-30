#pragma once

#include "stereo/image.hpp"

namespace stereo {

/// Marks small islands as unknown: groups of fewer than `min_pixels` connected pixels whose
/// disparities differ by at most `max_step` from one pixel to the next. They are usually mistakes.
void remove_islands(DisparityMap& map, int min_pixels, float max_step);

/// Replaces every known pixel by the median of the known pixels in its 3 x 3 neighbourhood.
/// Only rows first_row .. last_row - 1 of `result` are written.
void median_filter(const DisparityMap& map, int first_row, int last_row, DisparityMap& result);

/// Fills unknown pixels from the nearest known pixels to the left and right in the same row, and
/// takes the smaller disparity of the two. Most gaps are background that one camera cannot see
/// because something stands in front of it, so the farther side is the better guess.
void fill_holes(DisparityMap& map);

}  // namespace stereo
