#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace stereo {

/// A picture with one value per pixel, stored row by row.
template <typename T>
class Image {
 public:
  Image() = default;
  Image(int width, int height, T fill = T{})
      : width_(width),
        height_(height),
        data_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), fill) {}

  int width() const { return width_; }
  int height() const { return height_; }

  T* row(int y) { return data_.data() + offset(y); }
  const T* row(int y) const { return data_.data() + offset(y); }

  T& at(int x, int y) { return row(y)[x]; }
  const T& at(int x, int y) const { return row(y)[x]; }

 private:
  std::size_t offset(int y) const {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width_);
  }

  int width_ = 0;
  int height_ = 0;
  std::vector<T> data_;
};

using GrayImage = Image<std::uint8_t>;

struct Color {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
};
using ColorImage = Image<Color>;

/// How far each pixel of the left picture has moved to the left in the right picture, in pixels.
/// Near things move a lot, far things hardly at all.
using DisparityMap = Image<float>;

/// Value of a pixel whose disparity could not be measured.
constexpr float kUnknown = -1.0F;

/// Reads a PNG, JPEG, BMP or PPM file. Throws std::runtime_error if that fails.
ColorImage load_image(const std::string& path);

GrayImage to_gray(const ColorImage& image);

void save_png(const std::string& path, const ColorImage& image);

/// Writes the exact values as a PFM file (unknown pixels are -1).
void save_pfm(const std::string& path, const DisparityMap& map);

/// Blue is far, red is near, black is unknown. `max_disparity` gets the last red.
ColorImage colorize(const DisparityMap& map, float max_disparity);

}  // namespace stereo
