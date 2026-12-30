#pragma once

#include <cstdint>

#include "stereo/image.hpp"
#include "stereo/volume.hpp"

namespace stereo {

/// Price of a depth change between two neighbouring pixels on a path.
struct Penalties {
  /// The disparity changes by 1, as on a slanted surface.
  int small = 44;
  /// The disparity jumps by more, on an evenly bright area. Such a jump is probably a mistake.
  int large = 96;
  /// The same across a strong brightness edge, where an object may really end.
  int large_at_edge = 48;

  /// The penalty for a jump when the brightness changes by `difference`.
  int jump(int difference) const;

  /// Throws std::invalid_argument unless 0 <= small <= large_at_edge <= large and
  /// small + large <= 162. Path costs beyond that would not fit into 8 bits.
  void check() const;
};

/// Semi-global matching (Hirschmueller 2008): lets every pixel hear from its neighbours in eight
/// directions which disparities they prefer. `sum.at(x, y)[d]` is the total cost of disparity d;
/// the smallest one wins. `guide` is the left image; `threads` can be 1 or 2.
void aggregate(const Volume<std::uint8_t>& cost, const GrayImage& guide, const Penalties& penalties,
               int threads, Volume<std::uint16_t>& sum);

}  // namespace stereo
