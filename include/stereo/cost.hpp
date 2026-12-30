#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "stereo/image.hpp"
#include "stereo/volume.hpp"

namespace stereo {

/// Describes every pixel by 62 yes/no answers: is this neighbour in the surrounding 9 x 7 window
/// darker than the pixel itself? Unlike the grey values, the answers stay the same when one camera
/// is a little brighter than the other.
using CensusImage = Image<std::uint64_t>;

CensusImage census_transform(const GrayImage& image);

/// A matching cost is the number of census answers that differ (0 to 62) plus the difference of
/// the grey values, cut off at 31.
constexpr int kCensusBits = 62;
constexpr int kMaxGrayDifference = 31;
constexpr int kMaxCost = kCensusBits + kMaxGrayDifference;

constexpr int kBetterHalfWeight = 4;

/// One picture and its census transform.
struct View {
  const GrayImage& gray;
  CensusImage census;
};

/// Another camera in the same row as the reference camera, looking in the same direction.
struct OtherCamera {
  View view;
  /// Where it stands. 1 means one baseline to the right of the reference camera, -0.5 means half a
  /// baseline to the left. Its picture shows a point `position * disparity` columns further left.
  float position = 1.0F;

  /// The column in which this camera sees what the reference camera sees in column x.
  int partner(int x, int disparity) const {
    return x - static_cast<int>(std::lround(position * static_cast<float>(disparity)));
  }
};

/// Compares every pixel of the reference picture with its possible partners in all other pictures.
///
/// If there are several other cameras, their costs are averaged. A camera whose view is blocked by
/// something nearer cannot find the right partner. Its cost is high, so the cheaper half of the
/// cameras counts kBetterHalfWeight times as much as the rest. The rest still counts a little,
/// because the cheapest cameras are often the ones next to the reference camera: their pictures
/// look most alike, but they say the least about the depth. Cameras that would see the partner
/// outside their picture are left out. If that is true for all of them, the cost is the maximum.
///
/// Only rows first_row .. last_row - 1 are written, so that several threads can share the work.
void matching_cost(const View& reference, const std::vector<OtherCamera>& others, int first_row,
                   int last_row, Volume<std::uint8_t>& cost);

}  // namespace stereo
