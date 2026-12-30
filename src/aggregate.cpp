#include "stereo/aggregate.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <vector>

#include "stereo/cost.hpp"
#include "stereo/parallel.hpp"

namespace stereo {
namespace {

/// The path costs of one direction for one image row.
///
/// There is one extra pixel on each side of the row and one extra value on each side of the
/// disparities. With them, the first pixel of a path and the first and last disparity are not
/// special cases, and the inner loop stays simple enough for SIMD.
class PathRow {
 public:
  PathRow(int width, int disparities, std::uint8_t guard)
      : stride_(static_cast<std::size_t>(disparities) + 2),
        cost_((static_cast<std::size_t>(width) + 2) * stride_, 0),
        lowest_(static_cast<std::size_t>(width) + 2, 0) {
    for (std::size_t i = 0; i < cost_.size(); i += stride_) {
      cost_[i] = guard;
      cost_[i + stride_ - 1] = guard;
    }
  }

  /// Costs of pixel x (-1 .. width) for disparity 0, 1, 2, ...
  std::uint8_t* at(int x) { return cost_.data() + static_cast<std::size_t>(x + 1) * stride_ + 1; }
  /// The smallest of them.
  std::uint8_t& lowest(int x) { return lowest_[static_cast<std::size_t>(x + 1)]; }

 private:
  std::size_t stride_;
  std::vector<std::uint8_t> cost_;
  std::vector<std::uint8_t> lowest_;
};

/// What one path brings to a pixel.
struct Arrival {
  const std::uint8_t* before;  ///< the path costs of the pixel before it
  std::uint8_t lowest_before;  ///< the smallest of them
  std::uint8_t jump;           ///< the price of a jump
};

/// The path cost of disparity d: the matching cost of this pixel plus the cheapest way to get here
/// from the pixel before, which is to keep the disparity, to change it by one, or to jump.
inline std::uint8_t path_cost(const std::uint8_t* cost, const Arrival& from, std::uint8_t small,
                              int d) {
  const auto after_jump = static_cast<std::uint8_t>(from.lowest_before + from.jump);
  const auto from_below = static_cast<std::uint8_t>(from.before[d - 1] + small);
  const auto from_above = static_cast<std::uint8_t>(from.before[d + 1] + small);
  const std::uint8_t cheapest =
      std::min(std::min(from.before[d], after_jump), std::min(from_below, from_above));
  // Subtracting the smallest cost of the pixel before keeps the numbers from growing.
  return static_cast<std::uint8_t>(cost[d] + cheapest - from.lowest_before);
}

/// One step along the four paths of a pass, for all disparities of one pixel. Writes the new path
/// costs to `now`, their minima to `lowest` and the sum of the four to `sum`.
///
/// All values fit into 8 bits: a path cost is at most kMaxCost + jump, and `Penalties::check`
/// makes sure that kMaxCost + small + jump is not above 255. One AVX2 register then holds 32
/// disparities. The four paths share one loop: with 64 disparities it only runs twice, and four
/// separate loops would spend much of their time starting and stopping.
inline void step(const std::uint8_t* cost, const std::array<Arrival, 4>& from, std::uint8_t small,
                 int disparities, const std::array<std::uint8_t*, 4>& now,
                 std::array<std::uint8_t, 4>& lowest, std::uint16_t* sum) {
  // Plain local variables, because compilers do not vectorise loops over arrays of pointers.
  const Arrival from0 = from[0];
  const Arrival from1 = from[1];
  const Arrival from2 = from[2];
  const Arrival from3 = from[3];
  std::uint8_t* const now0 = now[0];
  std::uint8_t* const now1 = now[1];
  std::uint8_t* const now2 = now[2];
  std::uint8_t* const now3 = now[3];
  std::uint8_t lowest0 = 255;
  std::uint8_t lowest1 = 255;
  std::uint8_t lowest2 = 255;
  std::uint8_t lowest3 = 255;

  // The pragma promises that the arrays do not overlap.
#pragma omp simd reduction(min : lowest0, lowest1, lowest2, lowest3)
  for (int d = 0; d < disparities; ++d) {
    const std::uint8_t value0 = path_cost(cost, from0, small, d);
    const std::uint8_t value1 = path_cost(cost, from1, small, d);
    const std::uint8_t value2 = path_cost(cost, from2, small, d);
    const std::uint8_t value3 = path_cost(cost, from3, small, d);
    now0[d] = value0;
    now1[d] = value1;
    now2[d] = value2;
    now3[d] = value3;
    lowest0 = std::min(lowest0, value0);
    lowest1 = std::min(lowest1, value1);
    lowest2 = std::min(lowest2, value2);
    lowest3 = std::min(lowest3, value3);
    sum[d] = static_cast<std::uint16_t>(value0 + value1 + value2 + value3);
  }
  lowest = {lowest0, lowest1, lowest2, lowest3};
}

/// Where the two passes meet: each adds its half of the directions to the same volume.
class SharedSum {
 public:
  explicit SharedSum(Volume<std::uint16_t>& sum)
      : sum_(sum),
        locks_(static_cast<std::size_t>(sum.height())),
        started_(static_cast<std::size_t>(sum.height()), 0) {}

  void add_row(int y, const std::vector<std::uint16_t>& row) {
    const std::lock_guard<std::mutex> lock(locks_[static_cast<std::size_t>(y)]);
    char& started = started_[static_cast<std::size_t>(y)];
    std::uint16_t* target = sum_.at(0, y);
    if (started == 0) {
      std::copy(row.begin(), row.end(), target);
      started = 1;
    } else {
      for (std::size_t i = 0; i < row.size(); ++i) {
        target[i] = static_cast<std::uint16_t>(target[i] + row[i]);
      }
    }
  }

 private:
  Volume<std::uint16_t>& sum_;
  std::vector<std::mutex> locks_;
  std::vector<char> started_;
};

/// Follows four of the eight directions through the whole image. With direction = 1 it reads the
/// image like a page and covers the paths that come from the left, top left, top and top right.
/// With direction = -1 it starts at the bottom right and covers the four opposite ones.
void run_pass(const Volume<std::uint8_t>& cost, const GrayImage& guide,
              const std::array<std::uint8_t, 256>& jump, std::uint8_t small, int direction,
              SharedSum& total) {
  const int width = cost.width();
  const int height = cost.height();
  const int disparities = cost.depth();
  const auto guard = static_cast<std::uint8_t>(255 - small);

  std::vector<PathRow> above(3, PathRow(width, disparities, guard));  // paths of the row before
  std::vector<PathRow> here = above;                                  // paths of this row
  PathRow beside(width, disparities, guard);                          // the horizontal path
  std::vector<std::uint16_t> row_sum(static_cast<std::size_t>(width) *
                                     static_cast<std::size_t>(disparities));

  for (int i = 0; i < height; ++i) {
    const int y = direction > 0 ? i : height - 1 - i;
    const int y_before = y - direction;
    for (int j = 0; j < width; ++j) {
      const int x = direction > 0 ? j : width - 1 - j;
      const int x_before = x - direction;

      // The price of a jump depends on the brightness step from the pixel before.
      const auto price = [&](int from_x, int from_y) {
        const bool inside = from_x >= 0 && from_x < width && from_y >= 0 && from_y < height;
        return jump[inside ? static_cast<std::size_t>(
                                 std::abs(guide.at(x, y) - guide.at(from_x, from_y)))
                           : 0];
      };
      const std::array<Arrival, 4> from{{
          {beside.at(x_before), beside.lowest(x_before), price(x_before, y)},
          {above[0].at(x - 1), above[0].lowest(x - 1), price(x - 1, y_before)},
          {above[1].at(x), above[1].lowest(x), price(x, y_before)},
          {above[2].at(x + 1), above[2].lowest(x + 1), price(x + 1, y_before)},
      }};
      std::array<std::uint8_t, 4> lowest{};
      step(cost.at(x, y), from, small, disparities,
           {beside.at(x), here[0].at(x), here[1].at(x), here[2].at(x)}, lowest,
           row_sum.data() + static_cast<std::size_t>(x) * static_cast<std::size_t>(disparities));
      beside.lowest(x) = lowest[0];
      here[0].lowest(x) = lowest[1];
      here[1].lowest(x) = lowest[2];
      here[2].lowest(x) = lowest[3];
    }
    total.add_row(y, row_sum);
    std::swap(above, here);
  }
}

}  // namespace

int Penalties::jump(int difference) const {
  // Falls in a straight line and reaches the lower value at a brightness step of 32.
  constexpr int kStrongEdge = 32;
  const int step = std::min(difference, kStrongEdge);
  return large - (large - large_at_edge) * step / kStrongEdge;
}

void Penalties::check() const {
  if (small < 0 || large_at_edge < small || large < large_at_edge ||
      kMaxCost + small + large > 255) {
    throw std::invalid_argument(
        "penalties must satisfy 0 <= small <= large_at_edge <= large and small + large <= 162");
  }
}

void aggregate(const Volume<std::uint8_t>& cost, const GrayImage& guide, const Penalties& penalties,
               int threads, Volume<std::uint16_t>& sum) {
  penalties.check();
  std::array<std::uint8_t, 256> jump{};
  for (std::size_t i = 0; i < jump.size(); ++i) {
    jump[i] = static_cast<std::uint8_t>(penalties.jump(static_cast<int>(i)));
  }

  sum.resize(cost.width(), cost.height(), cost.depth());
  SharedSum total(sum);
  const auto small = static_cast<std::uint8_t>(penalties.small);
  side_by_side(
      threads, [&] { run_pass(cost, guide, jump, small, 1, total); },
      [&] { run_pass(cost, guide, jump, small, -1, total); });
}

}  // namespace stereo
