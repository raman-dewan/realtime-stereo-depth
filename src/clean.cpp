#include "stereo/clean.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace stereo {
namespace {

struct Sorted {
  float low = 0.0F;
  float middle = 0.0F;
  float high = 0.0F;
};

inline Sorted sort3(float a, float b, float c) {
  const float low = std::min(a, b);
  const float high = std::max(a, b);
  return {std::min(low, c), std::max(low, std::min(high, c)), std::max(high, c)};
}

/// The median of nine values that are sorted in groups of three: take the largest of the minima,
/// the middle one of the medians and the smallest of the maxima. Their median is the answer.
inline float median9(const Sorted& a, const Sorted& b, const Sorted& c) {
  const float low = std::max(a.low, std::max(b.low, c.low));
  const float middle = sort3(a.middle, b.middle, c.middle).middle;
  const float high = std::min(a.high, std::min(b.high, c.high));
  return sort3(low, middle, high).middle;
}

inline bool has_unknown(const float* three) {
  return three[0] < 0.0F || three[1] < 0.0F || three[2] < 0.0F;
}

/// The median of the known pixels around (x, y), for places near a gap or the image border.
float median_of_known(const DisparityMap& map, int x, int y) {
  std::array<float, 9> values{};
  std::ptrdiff_t count = 0;
  for (int ny = std::max(0, y - 1); ny <= std::min(map.height() - 1, y + 1); ++ny) {
    for (int nx = std::max(0, x - 1); nx <= std::min(map.width() - 1, x + 1); ++nx) {
      if (map.at(nx, ny) >= 0.0F) {
        values[static_cast<std::size_t>(count++)] = map.at(nx, ny);
      }
    }
  }
  std::nth_element(values.begin(), values.begin() + count / 2, values.begin() + count);
  return values[static_cast<std::size_t>(count / 2)];
}

}  // namespace

void remove_islands(DisparityMap& map, int min_pixels, float max_step) {
  struct Position {
    int x;
    int y;
  };
  constexpr std::array<Position, 4> kNeighbours{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

  Image<char> visited(map.width(), map.height(), 0);
  std::vector<Position> island;
  for (int y = 0; y < map.height(); ++y) {
    for (int x = 0; x < map.width(); ++x) {
      if (visited.at(x, y) != 0 || map.at(x, y) < 0.0F) {
        continue;
      }
      // Collect everything that is connected to (x, y).
      island.assign(1, {x, y});
      visited.at(x, y) = 1;
      for (std::size_t i = 0; i < island.size(); ++i) {
        const Position p = island[i];
        for (const Position step : kNeighbours) {
          const Position q{p.x + step.x, p.y + step.y};
          if (q.x < 0 || q.x >= map.width() || q.y < 0 || q.y >= map.height()) {
            continue;
          }
          if (visited.at(q.x, q.y) == 0 && map.at(q.x, q.y) >= 0.0F &&
              std::abs(map.at(p.x, p.y) - map.at(q.x, q.y)) <= max_step) {
            visited.at(q.x, q.y) = 1;
            island.push_back(q);
          }
        }
      }
      if (static_cast<int>(island.size()) < min_pixels) {
        for (const Position p : island) {
          map.at(p.x, p.y) = kUnknown;
        }
      }
    }
  }
}

void median_filter(const DisparityMap& map, int first_row, int last_row, DisparityMap& result) {
  const int width = map.width();
  const int height = map.height();
  for (int y = first_row; y < last_row; ++y) {
    const float* __restrict above = map.row(std::max(y - 1, 0));
    const float* __restrict here = map.row(y);
    const float* __restrict below = map.row(std::min(y + 1, height - 1));
    float* __restrict out = result.row(y);

    // Fast path with SIMD: correct wherever all nine values are known.
    for (int x = 1; x < width - 1; ++x) {
      out[x] = median9(sort3(above[x - 1], above[x], above[x + 1]),
                       sort3(here[x - 1], here[x], here[x + 1]),
                       sort3(below[x - 1], below[x], below[x + 1]));
    }
    // The other pixels, usually a few percent, one by one.
    for (int x = 0; x < width; ++x) {
      if (here[x] < 0.0F) {
        out[x] = kUnknown;
      } else if (y == 0 || y == height - 1 || x == 0 || x == width - 1 ||
                 has_unknown(above + x - 1) || has_unknown(here + x - 1) ||
                 has_unknown(below + x - 1)) {
        out[x] = median_of_known(map, x, y);
      }
    }
  }
}

void fill_holes(DisparityMap& map) {
  for (int y = 0; y < map.height(); ++y) {
    float* row = map.row(y);
    int x = 0;
    while (x < map.width()) {
      if (row[x] >= 0.0F) {
        ++x;
        continue;
      }
      int end = x;  // one past the gap
      while (end < map.width() && row[end] < 0.0F) {
        ++end;
      }
      const float left = x > 0 ? row[x - 1] : kUnknown;
      const float right = end < map.width() ? row[end] : kUnknown;
      const float value = left < 0.0F ? right : right < 0.0F ? left : std::min(left, right);
      std::fill(row + x, row + end, value);
      x = end;
    }
  }
}

}  // namespace stereo
