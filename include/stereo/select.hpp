#pragma once

#include <cstdint>
#include <vector>

#include "stereo/cost.hpp"
#include "stereo/image.hpp"
#include "stereo/volume.hpp"

namespace stereo {

/// Picks the cheapest disparity for every pixel and refines it to a fraction of a pixel.
///
/// A pixel stays unknown if
///  - another disparity (not a direct neighbour) is almost as cheap: less than `uniqueness` percent
///    more expensive, or
///  - fewer than half of the other cameras agree. A camera agrees if no other pixel has a better
///    claim to the same partner, or only one with nearly the same disparity (`max_disagreement`).
///    This finds the parts that the other cameras cannot see.
///
/// Only rows first_row .. last_row - 1 are written, so that several threads can share the work.
void select_disparities(const Volume<std::uint16_t>& sum, const std::vector<OtherCamera>& others,
                        int uniqueness, int max_disagreement, int first_row, int last_row,
                        DisparityMap& map);

}  // namespace stereo
