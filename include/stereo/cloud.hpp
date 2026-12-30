#pragma once

#include <string>
#include <vector>

#include "stereo/image.hpp"

namespace stereo {

/// The two cameras: parallel, side by side, with the same focal length.
struct Camera {
  float focal = 0.0F;     ///< focal length in pixels
  float baseline = 0.0F;  ///< distance between the cameras; depth gets the same unit
};

/// Distance from the cameras. A point at this distance moves by `disparity` pixels between the two
/// pictures: depth = focal * baseline / disparity.
float depth_from_disparity(float disparity, const Camera& camera);

struct Point {
  float x = 0.0F;  ///< to the right
  float y = 0.0F;  ///< down
  float z = 0.0F;  ///< away from the camera
  Color color;
};

/// One 3-D point per pixel with a disparity above zero. The optical axis goes through the centre
/// of the picture.
std::vector<Point> point_cloud(const DisparityMap& map, const ColorImage& colors,
                               const Camera& camera);

/// Writes a PLY file that MeshLab, Blender or CloudCompare can open.
void save_ply(const std::string& path, const std::vector<Point>& points);

}  // namespace stereo
