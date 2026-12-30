#include "stereo/cost.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdlib>
#include <vector>

namespace stereo {
namespace {

constexpr int kRadiusX = 4;
constexpr int kRadiusY = 3;

}  // namespace

CensusImage census_transform(const GrayImage& image) {
  const int width = image.width();
  const int height = image.height();

  // A copy with a border that repeats the outermost pixels, so the window never leaves the image.
  GrayImage padded(width + 2 * kRadiusX, height + 2 * kRadiusY);
  for (int y = 0; y < padded.height(); ++y) {
    const std::uint8_t* source = image.row(std::clamp(y - kRadiusY, 0, height - 1));
    std::uint8_t* target = padded.row(y);
    std::fill_n(target, kRadiusX, source[0]);
    std::copy_n(source, width, target + kRadiusX);
    std::fill_n(target + kRadiusX + width, kRadiusX, source[width - 1]);
  }

  // Eight answers are first collected in one byte per pixel, because one SIMD instruction handles
  // 32 bytes, but only four of the final 64-bit values.
  CensusImage census(width, height, 0);
  std::vector<std::uint8_t> eight_answers(static_cast<std::size_t>(width));
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* __restrict centre = padded.row(y + kRadiusY) + kRadiusX;
    std::uint64_t* __restrict all_answers = census.row(y);
    std::uint8_t* __restrict answers = eight_answers.data();
    int asked = 0;
    for (int dy = -kRadiusY; dy <= kRadiusY; ++dy) {
      for (int dx = -kRadiusX; dx <= kRadiusX; ++dx) {
        if (dx == 0 && dy == 0) {
          continue;
        }
        const std::uint8_t* __restrict neighbour = padded.row(y + kRadiusY + dy) + kRadiusX + dx;
        for (int x = 0; x < width; ++x) {
          const std::uint8_t darker = neighbour[x] < centre[x] ? 1 : 0;
          answers[x] = static_cast<std::uint8_t>(answers[x] << 1 | darker);
        }
        ++asked;
        if (asked % 8 == 0 || asked == kCensusBits) {
          for (int x = 0; x < width; ++x) {
            all_answers[x] = all_answers[x] << 8 | answers[x];
          }
          std::fill(eight_answers.begin(), eight_answers.end(), std::uint8_t{0});
        }
      }
    }
  }
  return census;
}

namespace {

/// Compares the pixels of one image row with one other camera.
class RowComparison {
 public:
  RowComparison(const OtherCamera& other, int disparities)
      : other_(other), census_(size()), gray_(size()) {
    for (int d = 0; d < disparities; ++d) {
      steps_.push_back(std::abs(other.partner(0, d)));
    }
    costs_.resize(static_cast<std::size_t>(steps_.back()) + 1);
  }

  void start_row(int y) {
    // For a camera to the right, partners lie further and further to the left. Its row is stored
    // backwards, so that disparity 0, 1, 2, ... always walks forwards through memory and the
    // compiler can compare many pixels with one instruction.
    const std::uint64_t* census = other_.view.census.row(y);
    const std::uint8_t* gray = other_.view.gray.row(y);
    if (other_.position > 0.0F) {
      std::reverse_copy(census, census + size(), census_.begin());
      std::reverse_copy(gray, gray + size(), gray_.begin());
    } else {
      std::copy_n(census, size(), census_.begin());
      std::copy_n(gray, size(), gray_.begin());
    }
  }

  /// Writes the costs of pixel x for all disparities whose partner lies inside the picture, and
  /// returns how many these are.
  int compare(int x, std::uint64_t answers, std::uint8_t brightness, std::uint8_t* out) {
    const int width = static_cast<int>(size());
    const int start = other_.position > 0.0F ? width - 1 - x : x;
    const int columns = std::min(static_cast<int>(costs_.size()), width - start);
    const int disparities = static_cast<int>(steps_.size());
    if (steps_.back() == disparities - 1) {
      // At position 1 or -1 every disparity has its own column.
      compare_columns(start, columns, answers, brightness, out);
      return columns;
    }
    compare_columns(start, columns, answers, brightness, costs_.data());
    int d = 0;
    while (d < disparities && steps_[static_cast<std::size_t>(d)] < columns) {
      out[d] = costs_[static_cast<std::size_t>(steps_[static_cast<std::size_t>(d)])];
      ++d;
    }
    return d;
  }

 private:
  std::size_t size() const { return static_cast<std::size_t>(other_.view.gray.width()); }

  void compare_columns(int start, int columns, std::uint64_t answers, std::uint8_t brightness,
                       std::uint8_t* __restrict out) const {
    const std::uint64_t* __restrict other_answers = census_.data() + start;
    const std::uint8_t* __restrict other_brightness = gray_.data() + start;
    for (int i = 0; i < columns; ++i) {
      out[i] = static_cast<std::uint8_t>(std::popcount(answers ^ other_answers[i]));
    }
    for (int i = 0; i < columns; ++i) {
      const std::uint8_t high = std::max(brightness, other_brightness[i]);
      const std::uint8_t low = std::min(brightness, other_brightness[i]);
      const auto difference = static_cast<std::uint8_t>(high - low);
      out[i] = static_cast<std::uint8_t>(
          out[i] + std::min(difference, static_cast<std::uint8_t>(kMaxGrayDifference)));
    }
  }

  const OtherCamera& other_;
  std::vector<int> steps_;  // how many columns the partner moves for every disparity
  std::vector<std::uint64_t> census_;
  std::vector<std::uint8_t> gray_;
  std::vector<std::uint8_t> costs_;  // one per column, before they are assigned to disparities
};

/// Averages the costs of several cameras and trusts the better half of them more.
class CameraAverage {
 public:
  CameraAverage(std::size_t cameras, int disparities)
      : best_((cameras + 1) / 2, std::vector<std::uint8_t>(static_cast<std::size_t>(disparities))),
        sum_(static_cast<std::size_t>(disparities)) {}

  void start_pixel() {
    seen_.clear();
    std::fill(sum_.begin(), sum_.end(), std::uint16_t{0});
    for (std::vector<std::uint8_t>& costs : best_) {
      std::fill(costs.begin(), costs.end(), std::uint8_t{255});
    }
  }

  /// Adds one camera, which sees the partners of disparity 0 .. seen - 1. `costs` is changed.
  void add(std::vector<std::uint8_t>& costs, int seen) {
    seen_.push_back(seen);
    std::uint8_t* __restrict value = costs.data();
    std::uint16_t* __restrict sum = sum_.data();
    for (int d = 0; d < seen; ++d) {
      sum[d] = static_cast<std::uint16_t>(sum[d] + value[d]);
    }
    std::fill(costs.begin() + seen, costs.end(), std::uint8_t{255});
    // Insertion sort, for all disparities at once: every list keeps the smaller value and hands
    // the larger one on to the next list.
    for (std::vector<std::uint8_t>& kept : best_) {
      std::uint8_t* __restrict keep = kept.data();
      for (std::size_t d = 0; d < costs.size(); ++d) {
        const std::uint8_t smaller = std::min(keep[d], value[d]);
        value[d] = std::max(keep[d], value[d]);
        keep[d] = smaller;
      }
    }
  }

  void write(std::uint8_t* out) {
    // The higher the disparity, the fewer cameras see the partner.
    std::sort(seen_.begin(), seen_.end());
    int first = 0;
    for (std::size_t blind = 0; blind < seen_.size(); ++blind) {
      average(seen_.size() - blind, first, seen_[blind], out);
      first = std::max(first, seen_[blind]);
    }
    std::fill(out + first, out + sum_.size(), static_cast<std::uint8_t>(kMaxCost));
  }

 private:
  /// Writes the weighted averages for the disparities first .. last - 1, which `cameras` can see.
  void average(std::size_t cameras, int first, int last, std::uint8_t* __restrict out) {
    // Every camera is in the sum once. The better ones are added kBetterHalfWeight - 1 more times.
    const std::size_t better = (cameras + 1) / 2;
    std::uint16_t* __restrict sum = sum_.data();
    for (std::size_t i = 0; i < better; ++i) {
      const std::uint8_t* __restrict costs = best_[i].data();
      for (int d = first; d < last; ++d) {
        sum[d] = static_cast<std::uint16_t>(sum[d] + (kBetterHalfWeight - 1) * costs[d]);
      }
    }
    // SIMD can multiply but not divide. Multiplying by 2^24 / weights, rounded up, and dropping 24
    // bits gives exactly the same result for numbers of this size.
    const auto weights = static_cast<std::uint32_t>(cameras + (kBetterHalfWeight - 1) * better);
    const std::uint32_t factor = (1U << 24) / weights + 1;
    for (int d = first; d < last; ++d) {
      out[d] = static_cast<std::uint8_t>(((sum[d] + weights / 2) * factor) >> 24);
    }
  }

  std::vector<std::vector<std::uint8_t>> best_;  // the smallest costs, the second smallest, ...
  std::vector<std::uint16_t> sum_;
  std::vector<int> seen_;
};

}  // namespace

void matching_cost(const View& reference, const std::vector<OtherCamera>& others, int first_row,
                   int last_row, Volume<std::uint8_t>& cost) {
  const int disparities = cost.depth();
  std::vector<RowComparison> comparisons;
  for (const OtherCamera& other : others) {
    comparisons.emplace_back(other, disparities);
  }
  CameraAverage average(others.size(), disparities);
  std::vector<std::uint8_t> costs(static_cast<std::size_t>(disparities));

  for (int y = first_row; y < last_row; ++y) {
    for (RowComparison& comparison : comparisons) {
      comparison.start_row(y);
    }
    for (int x = 0; x < reference.gray.width(); ++x) {
      const std::uint64_t answers = reference.census.at(x, y);
      const std::uint8_t brightness = reference.gray.at(x, y);
      std::uint8_t* out = cost.at(x, y);
      if (comparisons.size() == 1) {
        const int seen = comparisons[0].compare(x, answers, brightness, out);
        std::fill(out + seen, out + disparities, static_cast<std::uint8_t>(kMaxCost));
        continue;
      }
      average.start_pixel();
      for (RowComparison& comparison : comparisons) {
        average.add(costs, comparison.compare(x, answers, brightness, costs.data()));
      }
      average.write(out);
    }
  }
}

}  // namespace stereo
