#pragma once

#include <cstdint>
#include <vector>

#include "stereo/aggregate.hpp"
#include "stereo/image.hpp"
#include "stereo/volume.hpp"

namespace stereo {

struct Options {
  /// Disparities 0 .. disparities - 1 are tried. More of them reach nearer objects, but cost time.
  int disparities = 64;
  Penalties penalties;
  /// See select_disparities.
  int uniqueness = 15;
  int max_disagreement = 1;
  /// Connected areas smaller than this many pixels are treated as mistakes.
  int min_island = 400;
  /// Guess the pixels that could not be measured. Off: they stay kUnknown.
  bool fill = true;
  /// 1 or 2.
  int threads = 2;
};

/// The picture of another camera and where that camera stands: 1 means one baseline to the right of
/// the reference camera, 2 two baselines, -0.5 half a baseline to the left.
struct OtherPicture {
  GrayImage image;
  float position = 1.0F;
};

/// Turns pictures of the same scene into a disparity map.
///
/// The cameras stand in a row and look in the same direction, and the pictures must be rectified:
/// a point that is in row y of one picture is in row y of all of them. Keep one Matcher for a
/// whole video, because it reuses its memory from frame to frame.
class Matcher {
 public:
  /// Throws std::invalid_argument if an option makes no sense.
  explicit Matcher(const Options& options);

  /// Two cameras: the disparities of the left picture.
  DisparityMap compute(const GrayImage& left, const GrayImage& right);

  /// Two or more cameras: the disparities of `reference`, as a camera at position 1 would see them.
  /// Throws std::invalid_argument if a picture is empty or has another size, if a camera stands at
  /// the position of the reference camera, or if there are more than 32 other cameras.
  DisparityMap compute(const GrayImage& reference, const std::vector<OtherPicture>& others);

 private:
  Options options_;
  Volume<std::uint8_t> cost_;
  Volume<std::uint16_t> sum_;
};

}  // namespace stereo
