#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

#include "stereo/clean.hpp"

namespace {

using stereo::DisparityMap;
using stereo::kUnknown;

DisparityMap map_from(const std::vector<std::vector<float>>& rows) {
  DisparityMap map(static_cast<int>(rows[0].size()), static_cast<int>(rows.size()));
  for (int y = 0; y < map.height(); ++y) {
    std::copy(rows[static_cast<std::size_t>(y)].begin(), rows[static_cast<std::size_t>(y)].end(),
              map.row(y));
  }
  return map;
}

std::vector<std::vector<float>> rows_of(const DisparityMap& map) {
  std::vector<std::vector<float>> rows;
  for (int y = 0; y < map.height(); ++y) {
    rows.emplace_back(map.row(y), map.row(y) + map.width());
  }
  return rows;
}

TEST(Islands, RemovesSmallGroupsOnly) {
  DisparityMap map = map_from({{5, 5, 5, 9, 9},  //
                               {5, 5, 5, 5, 5},
                               {5, 5, 5, 5, 5}});
  stereo::remove_islands(map, 3, 1.0F);  // the two nines are an island of two pixels
  const std::vector<std::vector<float>> expected{
      {5, 5, 5, kUnknown, kUnknown}, {5, 5, 5, 5, 5}, {5, 5, 5, 5, 5}};
  EXPECT_EQ(rows_of(map), expected);
}

TEST(Islands, FollowSlopes) {
  DisparityMap map = map_from({{1, 2, 3, 4, 5, 6}});  // every step is 1, so this is one surface
  stereo::remove_islands(map, 6, 1.0F);
  EXPECT_FLOAT_EQ(map.at(5, 0), 6.0F);
  stereo::remove_islands(map, 6, 0.5F);
  EXPECT_FLOAT_EQ(map.at(5, 0), kUnknown);
}

TEST(Median, RemovesASpike) {
  const DisparityMap map = map_from({{5, 5, 5, 5}, {5, 30, 5, 5}, {5, 5, 5, 5}});
  DisparityMap result(4, 3);
  stereo::median_filter(map, 0, 3, result);
  EXPECT_FLOAT_EQ(result.at(1, 1), 5.0F);
}

TEST(Median, EqualsSortingWithRandomGaps) {
  std::mt19937 rng(2);
  std::uniform_real_distribution<float> value(0.0F, 60.0F);
  std::uniform_int_distribution<int> dice(1, 10);
  DisparityMap map(50, 40);
  for (int y = 0; y < 40; ++y) {
    for (int x = 0; x < 50; ++x) {
      map.at(x, y) = dice(rng) == 1 ? kUnknown : value(rng);
    }
  }
  DisparityMap result(50, 40);
  stereo::median_filter(map, 0, 17, result);  // in two parts, as two threads would do it
  stereo::median_filter(map, 17, 40, result);

  for (int y = 0; y < 40; ++y) {
    for (int x = 0; x < 50; ++x) {
      std::vector<float> known;
      for (int ny = std::max(0, y - 1); ny <= std::min(39, y + 1); ++ny) {
        for (int nx = std::max(0, x - 1); nx <= std::min(49, x + 1); ++nx) {
          if (map.at(nx, ny) >= 0.0F) {
            known.push_back(map.at(nx, ny));
          }
        }
      }
      std::sort(known.begin(), known.end());
      const float expected = map.at(x, y) < 0.0F ? kUnknown : known[known.size() / 2];
      ASSERT_EQ(result.at(x, y), expected) << x << ' ' << y;
    }
  }
}

TEST(FillHoles, TakesTheFartherSide) {
  DisparityMap map = map_from({{kUnknown, 4, kUnknown, kUnknown, 9, kUnknown},
                               {kUnknown, kUnknown, kUnknown, kUnknown, kUnknown, kUnknown}});
  stereo::fill_holes(map);
  const std::vector<std::vector<float>> expected{
      {4, 4, 4, 4, 9, 9}, {kUnknown, kUnknown, kUnknown, kUnknown, kUnknown, kUnknown}};
  EXPECT_EQ(rows_of(map), expected);
}

}  // namespace
