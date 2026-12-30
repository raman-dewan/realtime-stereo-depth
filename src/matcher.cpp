#include "stereo/matcher.hpp"

#include <cmath>
#include <stdexcept>

#include "stereo/clean.hpp"
#include "stereo/cost.hpp"
#include "stereo/parallel.hpp"
#include "stereo/select.hpp"

namespace stereo {
Matcher::Matcher(const Options& options) : options_(options) {
  if (options.disparities < 2 || options.disparities > 256) {
    throw std::invalid_argument("disparities must be between 2 and 256");
  }
  if (options.threads < 1 || options.threads > 2) {
    throw std::invalid_argument("threads must be 1 or 2");
  }
  if (options.uniqueness < 0 || options.uniqueness > 100) {
    throw std::invalid_argument("uniqueness must be between 0 and 100 percent");
  }
  if (options.max_disagreement < 0 || options.min_island < 0) {
    throw std::invalid_argument("max_disagreement and min_island cannot be negative");
  }
  options.penalties.check();
}

DisparityMap Matcher::compute(const GrayImage& left, const GrayImage& right) {
  return compute(left, {{right, 1.0F}});
}

DisparityMap Matcher::compute(const GrayImage& reference, const std::vector<OtherPicture>& others) {
  const int width = reference.width();
  const int height = reference.height();
  if (width < 1 || height < 1) {
    throw std::invalid_argument("the pictures are empty");
  }
  if (others.empty() || others.size() > 32) {
    throw std::invalid_argument("the number of other pictures must be between 1 and 32");
  }
  for (const OtherPicture& other : others) {
    if (other.image.width() != width || other.image.height() != height) {
      throw std::invalid_argument("the pictures have different sizes");
    }
    if (!(std::abs(other.position) >= 0.01F && std::abs(other.position) <= 100.0F)) {
      throw std::invalid_argument("a camera stands at the reference camera or too far away");
    }
  }
  const int threads = options_.threads;

  // 1. How different is each pixel from its possible partners in the other pictures?
  View reference_view{reference, census_transform(reference)};
  std::vector<OtherCamera> cameras;
  for (const OtherPicture& other : others) {
    cameras.push_back({{other.image, {}}, other.position});
  }
  split(static_cast<int>(cameras.size()), threads, [&](int first, int last) {
    for (int i = first; i < last; ++i) {
      View& view = cameras[static_cast<std::size_t>(i)].view;
      view.census = census_transform(view.gray);
    }
  });
  cost_.resize(width, height, options_.disparities);
  split(height, threads,
        [&](int first, int last) { matching_cost(reference_view, cameras, first, last, cost_); });

  // 2. Let neighbouring pixels agree with each other.
  aggregate(cost_, reference, options_.penalties, threads, sum_);

  // 3. Take the best disparity where the result can be trusted.
  DisparityMap map(width, height, kUnknown);
  split(height, threads, [&](int first, int last) {
    select_disparities(sum_, cameras, options_.uniqueness, options_.max_disagreement, first, last,
                       map);
  });

  // 4. Tidy up.
  remove_islands(map, options_.min_island, 1.0F);
  DisparityMap result(width, height, kUnknown);
  split(height, threads, [&](int first, int last) { median_filter(map, first, last, result); });
  if (options_.fill) {
    fill_holes(result);
  }
  return result;
}

}  // namespace stereo
