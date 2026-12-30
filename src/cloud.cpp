#include "stereo/cloud.hpp"

#include <fstream>
#include <stdexcept>

namespace stereo {

float depth_from_disparity(float disparity, const Camera& camera) {
  return camera.focal * camera.baseline / disparity;
}

std::vector<Point> point_cloud(const DisparityMap& map, const ColorImage& colors,
                               const Camera& camera) {
  if (map.width() != colors.width() || map.height() != colors.height()) {
    throw std::invalid_argument("the disparity map and the picture have different sizes");
  }
  if (!(camera.focal > 0.0F) || !(camera.baseline > 0.0F)) {
    throw std::invalid_argument("focal length and baseline must be positive");
  }
  const float centre_x = 0.5F * static_cast<float>(map.width() - 1);
  const float centre_y = 0.5F * static_cast<float>(map.height() - 1);
  std::vector<Point> points;
  for (int y = 0; y < map.height(); ++y) {
    for (int x = 0; x < map.width(); ++x) {
      if (map.at(x, y) <= 0.0F) {
        continue;  // unknown, or infinitely far away
      }
      const float z = depth_from_disparity(map.at(x, y), camera);
      points.push_back({(static_cast<float>(x) - centre_x) * z / camera.focal,
                        (static_cast<float>(y) - centre_y) * z / camera.focal, z, colors.at(x, y)});
    }
  }
  return points;
}

void save_ply(const std::string& path, const std::vector<Point>& points) {
  std::ofstream out(path);
  out << "ply\nformat ascii 1.0\nelement vertex " << points.size()
      << "\nproperty float x\nproperty float y\nproperty float z\n"
         "property uchar red\nproperty uchar green\nproperty uchar blue\nend_header\n";
  for (const Point& p : points) {
    out << p.x << ' ' << p.y << ' ' << p.z << ' ' << static_cast<int>(p.color.r) << ' '
        << static_cast<int>(p.color.g) << ' ' << static_cast<int>(p.color.b) << '\n';
  }
  if (!out) {
    throw std::runtime_error("cannot write " + path);
  }
}

}  // namespace stereo
