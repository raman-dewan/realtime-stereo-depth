#pragma once

#include <cstddef>
#include <vector>

namespace stereo {

/// A block of width x height x depth values. For every pixel it holds one value per disparity, and
/// these are neighbours in memory, because all inner loops run over the disparities.
template <typename T>
class Volume {
 public:
  /// Changes the size. The contents are undefined afterwards; memory is reused where possible.
  void resize(int width, int height, int depth) {
    width_ = width;
    height_ = height;
    depth_ = depth;
    data_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) *
                 static_cast<std::size_t>(depth));
  }

  int width() const { return width_; }
  int height() const { return height_; }
  int depth() const { return depth_; }

  /// Pointer to the values of pixel (x, y) for disparity 0, 1, 2, ...
  T* at(int x, int y) { return data_.data() + offset(x, y); }
  const T* at(int x, int y) const { return data_.data() + offset(x, y); }

 private:
  std::size_t offset(int x, int y) const {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
            static_cast<std::size_t>(x)) *
           static_cast<std::size_t>(depth_);
  }

  int width_ = 0;
  int height_ = 0;
  int depth_ = 0;
  std::vector<T> data_;
};

}  // namespace stereo
