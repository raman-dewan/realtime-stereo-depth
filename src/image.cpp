#include "stereo/image.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>

#include "stb_image.h"
#include "stb_image_write.h"

namespace stereo {

static_assert(sizeof(Color) == 3, "pixels must be packed for the PNG functions");

ColorImage load_image(const std::string& path) {
  int width = 0;
  int height = 0;
  int channels = 0;
  const std::unique_ptr<unsigned char, void (*)(void*)> pixels(
      stbi_load(path.c_str(), &width, &height, &channels, 3), stbi_image_free);
  if (!pixels) {
    throw std::runtime_error("cannot read image " + path + ": " + stbi_failure_reason());
  }
  ColorImage image(width, height);
  const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  for (std::size_t i = 0; i < count; ++i) {
    image.row(0)[i] = {pixels.get()[3 * i], pixels.get()[3 * i + 1], pixels.get()[3 * i + 2]};
  }
  return image;
}

GrayImage to_gray(const ColorImage& image) {
  GrayImage gray(image.width(), image.height());
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const Color c = image.at(x, y);
      // The usual brightness weights 0.299, 0.587 and 0.114, in 1/256 steps.
      gray.at(x, y) = static_cast<std::uint8_t>((77 * c.r + 150 * c.g + 29 * c.b + 128) >> 8);
    }
  }
  return gray;
}

void save_png(const std::string& path, const ColorImage& image) {
  if (stbi_write_png(path.c_str(), image.width(), image.height(), 3, image.row(0),
                     3 * image.width()) == 0) {
    throw std::runtime_error("cannot write " + path);
  }
}

void save_pfm(const std::string& path, const DisparityMap& map) {
  std::ofstream out(path, std::ios::binary);
  out << "Pf\n" << map.width() << ' ' << map.height() << "\n-1.0\n";  // -1.0 means little endian
  for (int y = map.height() - 1; y >= 0; --y) {                       // PFM starts at the bottom
    out.write(reinterpret_cast<const char*>(map.row(y)),
              static_cast<std::streamsize>(map.width()) * 4);
  }
  if (!out) {
    throw std::runtime_error("cannot write " + path);
  }
}

ColorImage colorize(const DisparityMap& map, float max_disparity) {
  // One colour channel of the rainbow: rises, stays at full brightness, and falls again.
  const auto ramp = [](float value, float centre) {
    const float level = std::clamp(1.5F - std::abs(4.0F * value - centre), 0.0F, 1.0F);
    return static_cast<std::uint8_t>(std::lround(255.0F * level));
  };
  ColorImage image(map.width(), map.height());
  for (int y = 0; y < map.height(); ++y) {
    for (int x = 0; x < map.width(); ++x) {
      if (map.at(x, y) >= 0.0F) {
        const float value = std::clamp(map.at(x, y) / max_disparity, 0.0F, 1.0F);
        image.at(x, y) = {ramp(value, 3.0F), ramp(value, 2.0F), ramp(value, 1.0F)};
      }
    }
  }
  return image;
}

}  // namespace stereo
