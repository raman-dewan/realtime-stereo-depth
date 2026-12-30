#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <random>
#include <vector>

#include "stereo/aggregate.hpp"
#include "stereo/cost.hpp"

namespace {

/// The formula from the paper, written down directly: one direction at a time, with whole numbers
/// and no tricks. Slow, but easy to compare with the text.
std::vector<int> textbook_sum(const stereo::Volume<std::uint8_t>& cost,
                              const stereo::GrayImage& guide, const stereo::Penalties& penalties) {
  const int w = cost.width();
  const int h = cost.height();
  const int n = cost.depth();
  const auto index = [&](int x, int y, int d) {
    return static_cast<std::size_t>((y * w + x) * n + d);
  };
  std::vector<int> sum(static_cast<std::size_t>(w * h * n), 0);
  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      if (dx == 0 && dy == 0) {
        continue;
      }
      std::vector<int> path(sum.size());
      // Visit the pixels so that (x - dx, y - dy) always comes before (x, y).
      for (int i = 0; i < h; ++i) {
        for (int j = 0; j < w; ++j) {
          const bool backwards = dy < 0 || (dy == 0 && dx < 0);
          const int y = backwards ? h - 1 - i : i;
          const int x = backwards ? w - 1 - j : j;
          const int px = x - dx;
          const int py = y - dy;
          const bool starts_here = px < 0 || px >= w || py < 0 || py >= h;
          int lowest = 1'000'000;
          for (int k = 0; !starts_here && k < n; ++k) {
            lowest = std::min(lowest, path[index(px, py, k)]);
          }
          for (int d = 0; d < n; ++d) {
            int value = cost.at(x, y)[d];
            if (!starts_here) {
              const int jump = penalties.jump(std::abs(guide.at(x, y) - guide.at(px, py)));
              int cheapest = std::min(path[index(px, py, d)], lowest + jump);
              if (d > 0) {
                cheapest = std::min(cheapest, path[index(px, py, d - 1)] + penalties.small);
              }
              if (d < n - 1) {
                cheapest = std::min(cheapest, path[index(px, py, d + 1)] + penalties.small);
              }
              value += cheapest - lowest;
            }
            path[index(x, y, d)] = value;
            sum[index(x, y, d)] += value;
          }
        }
      }
    }
  }
  return sum;
}

struct Case {
  const char* name;
  int width, height, disparities, threads;
};

class AggregateSizes : public testing::TestWithParam<Case> {};

TEST_P(AggregateSizes, EqualsTheTextbookFormula) {
  const Case c = GetParam();
  std::mt19937 rng(5);
  std::uniform_int_distribution<int> any_cost(0, stereo::kMaxCost);
  std::uniform_int_distribution<int> any_gray(0, 255);
  stereo::Volume<std::uint8_t> cost;
  cost.resize(c.width, c.height, c.disparities);
  stereo::GrayImage guide(c.width, c.height);
  for (int y = 0; y < c.height; ++y) {
    for (int x = 0; x < c.width; ++x) {
      guide.at(x, y) = static_cast<std::uint8_t>(any_gray(rng) / (y % 2 == 0 ? 1 : 8));
      for (int d = 0; d < c.disparities; ++d) {
        cost.at(x, y)[d] = static_cast<std::uint8_t>(any_cost(rng));
      }
    }
  }
  // The largest penalties that are allowed, so that an overflow of the 8-bit values would show.
  const stereo::Penalties penalties{56, 106, 60};
  stereo::Volume<std::uint16_t> sum;
  stereo::aggregate(cost, guide, penalties, c.threads, sum);

  const std::vector<int> expected = textbook_sum(cost, guide, penalties);
  const std::uint16_t* actual = sum.at(0, 0);
  for (std::size_t i = 0; i < expected.size(); ++i) {
    ASSERT_EQ(actual[i], expected[i]) << "value " << i;
  }
}

INSTANTIATE_TEST_SUITE_P(
    Sizes, AggregateSizes,
    testing::Values(Case{"OnePixel", 1, 1, 8, 1}, Case{"OneRow", 30, 1, 16, 1},
                    Case{"OneColumn", 1, 30, 16, 2}, Case{"TwoDisparities", 9, 7, 2, 1},
                    Case{"OddDisparities", 17, 13, 45, 1}, Case{"OneThread", 40, 31, 64, 1},
                    Case{"TwoThreads", 40, 31, 64, 2}, Case{"ManyDisparities", 12, 9, 256, 2}),
    [](const auto& test) { return std::string(test.param.name); });

TEST(Aggregate, FollowsTheExampleInTheDesignNotes) {
  stereo::Volume<std::uint8_t> cost;
  cost.resize(2, 1, 3);
  const std::vector<int> first{5, 0, 9};
  const std::vector<int> second{1, 2, 8};
  for (std::size_t d = 0; d < 3; ++d) {
    cost.at(0, 0)[d] = static_cast<std::uint8_t>(first[d]);
    cost.at(1, 0)[d] = static_cast<std::uint8_t>(second[d]);
  }
  stereo::Volume<std::uint16_t> sum;
  stereo::aggregate(cost, stereo::GrayImage(2, 1), {2, 6, 6}, 1, sum);
  // Seven of the eight paths start at the second pixel and only see its own cost.
  const std::vector<int> along_the_path{3, 2, 10};
  for (std::size_t d = 0; d < 3; ++d) {
    EXPECT_EQ(sum.at(1, 0)[d], along_the_path[d] + 7 * second[d]);
  }
}

TEST(Penalties, FallAtBrightnessEdges) {
  const stereo::Penalties p{10, 100, 40};
  EXPECT_EQ(p.jump(0), 100);
  EXPECT_EQ(p.jump(16), 70);  // halfway
  EXPECT_EQ(p.jump(32), 40);
  EXPECT_EQ(p.jump(255), 40);
}

TEST(Penalties, RejectValuesThatWouldOverflow) {
  EXPECT_NO_THROW((stereo::Penalties{56, 106, 60}.check()));
  EXPECT_THROW((stereo::Penalties{56, 107, 60}.check()), std::invalid_argument);
  EXPECT_THROW((stereo::Penalties{-1, 100, 60}.check()), std::invalid_argument);
  EXPECT_THROW((stereo::Penalties{50, 100, 40}.check()), std::invalid_argument);
  EXPECT_THROW((stereo::Penalties{10, 50, 60}.check()), std::invalid_argument);
}

}  // namespace
