#include "stereo/select.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>

namespace stereo {
namespace {

constexpr std::uint16_t kInfinity = std::numeric_limits<std::uint16_t>::max();

/// The disparity with the lowest cost, and the smallest one if there are several.
int cheapest(const std::uint16_t* sum, int disparities) {
  // Cost and disparity are packed into one number. The minimum then finds both in a single loop
  // without branches.
  std::uint32_t lowest = std::numeric_limits<std::uint32_t>::max();
  for (int d = 0; d < disparities; ++d) {
    lowest =
        std::min(lowest, static_cast<std::uint32_t>(sum[d]) << 8 | static_cast<std::uint32_t>(d));
  }
  return static_cast<int>(lowest & 0xFF);
}

/// Is every disparity outside best - 1 .. best + 1 at least `uniqueness` percent more expensive?
bool is_unique(const std::uint16_t* sum, int disparities, int best, int uniqueness) {
  std::uint16_t second = kInfinity;
  for (int d = 0; d < best - 1; ++d) {
    second = std::min(second, sum[d]);
  }
  for (int d = best + 2; d < disparities; ++d) {
    second = std::min(second, sum[d]);
  }
  return 100 * second >= (100 + uniqueness) * sum[best];
}

/// Puts a parabola through the costs at best - 1, best and best + 1 and returns its lowest point.
float refine(const std::uint16_t* sum, int disparities, int best) {
  if (best == 0 || best == disparities - 1) {
    return static_cast<float>(best);
  }
  const int below = sum[best - 1];
  const int above = sum[best + 1];
  const int curvature = below + above - 2 * sum[best];
  if (curvature == 0) {
    return static_cast<float>(best);
  }
  return static_cast<float>(best) +
         static_cast<float>(below - above) / static_cast<float>(2 * curvature);
}

/// The winner of one pixel.
struct Winner {
  int disparity = 0;
  std::uint16_t cost = 0;
  int cameras = 0;  // that have the partner in their picture
  int agree = 0;    // how many of them agree
};

/// Asks one camera whether it agrees with the winners of a row.
void ask_camera(const OtherCamera& camera, int max_disagreement, std::vector<Winner>& winners) {
  struct Claim {
    std::uint16_t cost = kInfinity;
    int disparity = 0;
  };
  // If the camera stands closer than one baseline, several disparities lead to the same partner
  // and cannot be told apart.
  const int same_partner = static_cast<int>(std::lround(0.5F / std::abs(camera.position)));
  const int tolerance = std::max(max_disagreement, same_partner);
  const int width = static_cast<int>(winners.size());

  // A partner can only belong to one pixel: the one that fits best.
  std::vector<Claim> claims(winners.size());
  for (int x = 0; x < width; ++x) {
    const Winner& winner = winners[static_cast<std::size_t>(x)];
    const int partner = camera.partner(x, winner.disparity);
    if (partner >= 0 && partner < width) {
      Claim& claim = claims[static_cast<std::size_t>(partner)];
      if (winner.cost < claim.cost) {
        claim = {winner.cost, winner.disparity};
      }
    }
  }
  for (int x = 0; x < width; ++x) {
    Winner& winner = winners[static_cast<std::size_t>(x)];
    const int partner = camera.partner(x, winner.disparity);
    if (partner >= 0 && partner < width) {
      const Claim& claim = claims[static_cast<std::size_t>(partner)];
      ++winner.cameras;
      winner.agree += std::abs(claim.disparity - winner.disparity) <= tolerance ? 1 : 0;
    }
  }
}

}  // namespace

void select_disparities(const Volume<std::uint16_t>& sum, const std::vector<OtherCamera>& others,
                        int uniqueness, int max_disagreement, int first_row, int last_row,
                        DisparityMap& map) {
  const int disparities = sum.depth();
  std::vector<Winner> winners(static_cast<std::size_t>(sum.width()));
  for (int y = first_row; y < last_row; ++y) {
    for (int x = 0; x < sum.width(); ++x) {
      const std::uint16_t* costs = sum.at(x, y);
      const int best = cheapest(costs, disparities);
      winners[static_cast<std::size_t>(x)] = {best, costs[best], 0, 0};
      const bool unique = is_unique(costs, disparities, best, uniqueness);
      map.at(x, y) = unique ? refine(costs, disparities, best) : kUnknown;
    }
    for (const OtherCamera& camera : others) {
      ask_camera(camera, max_disagreement, winners);
    }
    for (int x = 0; x < sum.width(); ++x) {
      const Winner& winner = winners[static_cast<std::size_t>(x)];
      if (winner.cameras == 0 || 2 * winner.agree < winner.cameras) {
        map.at(x, y) = kUnknown;
      }
    }
  }
}

}  // namespace stereo
