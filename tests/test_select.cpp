#include <gtest/gtest.h>

#include <initializer_list>
#include <vector>

#include "stereo/select.hpp"

namespace {

constexpr int kWidth = 12;
constexpr int kDisparities = 6;

/// One row in which every disparity of every pixel costs 1000.
stereo::Volume<std::uint16_t> even_costs() {
  stereo::Volume<std::uint16_t> sum;
  sum.resize(kWidth, 1, kDisparities);
  std::fill(sum.at(0, 0), sum.at(0, 0) + kWidth * kDisparities, std::uint16_t{1000});
  return sum;
}

void set(stereo::Volume<std::uint16_t>& sum, int x, std::initializer_list<int> costs) {
  int d = 0;
  for (const int cost : costs) {
    sum.at(x, 0)[d++] = static_cast<std::uint16_t>(cost);
  }
}

/// The result for pixel x if the other cameras stand at these positions.
float select(const stereo::Volume<std::uint16_t>& sum, int x, int uniqueness = 10,
             const std::vector<float>& positions = {1.0F}) {
  const stereo::GrayImage picture(kWidth, 1);  // only its size matters here
  std::vector<stereo::OtherCamera> cameras;
  for (const float position : positions) {
    cameras.push_back({{picture, {}}, position});
  }
  stereo::DisparityMap map(kWidth, 1);
  stereo::select_disparities(sum, cameras, uniqueness, 1, 0, 1, map);
  return map.at(x, 0);
}

TEST(Select, RefinesWithAParabola) {
  auto sum = even_costs();
  set(sum, 8, {900, 900, 500, 100, 300, 900});
  // The parabola through (2, 500), (3, 100), (4, 300) is lowest at 3 + 200 / (2 * 600).
  EXPECT_NEAR(select(sum, 8), 3.0F + 1.0F / 6.0F, 1e-5F);
}

TEST(Select, DoesNotRefineAtTheEndsOfTheRange) {
  auto sum = even_costs();
  set(sum, 8, {100, 300, 900, 900, 900, 900});
  EXPECT_FLOAT_EQ(select(sum, 8), 0.0F);
  set(sum, 8, {900, 900, 900, 900, 300, 100});
  EXPECT_FLOAT_EQ(select(sum, 8), 5.0F);
}

TEST(Select, RejectsAmbiguousPixels) {
  auto sum = even_costs();
  set(sum, 8, {105, 900, 900, 300, 100, 300});  // disparity 0 is only 5 % more expensive than 4
  EXPECT_FLOAT_EQ(select(sum, 8, 10), stereo::kUnknown);
  EXPECT_FLOAT_EQ(select(sum, 8, 5), 4.0F);
  set(sum, 8, {900, 900, 900, 105, 100, 105});  // direct neighbours do not count as rivals
  EXPECT_FLOAT_EQ(select(sum, 8, 10), 4.0F);
}

TEST(Select, RejectsPixelsThatTheRightImageContradicts) {
  auto sum = even_costs();
  set(sum, 8, {900, 900, 900, 900, 100, 900});  // wants right pixel 8 - 4 = 4
  EXPECT_FLOAT_EQ(select(sum, 8), 4.0F);
  set(sum, 5, {900, 50, 900, 900, 900, 900});  // so does this one, and it fits better
  EXPECT_FLOAT_EQ(select(sum, 8), stereo::kUnknown);
  EXPECT_FLOAT_EQ(select(sum, 5), 1.0F);
}

TEST(Select, FollowsHalfOfTheCameras) {
  auto sum = even_costs();
  set(sum, 5, {900, 50, 900, 900, 900, 900});
  set(sum, 8, {900, 900, 900, 900, 100, 900});
  // As above, the camera at 1 believes pixel 5. The one at -1 sees pixel 8 in column 12, which is
  // outside, and the one at 0.5 in column 6, where nobody else wants to be.
  EXPECT_FLOAT_EQ(select(sum, 8, 10, {1.0F, -1.0F}), stereo::kUnknown);
  EXPECT_FLOAT_EQ(select(sum, 8, 10, {1.0F, -1.0F, 0.5F}), 4.0F);
  EXPECT_FLOAT_EQ(select(sum, 8, 10, {1.0F, 1.0F, 0.5F}), stereo::kUnknown);
}

TEST(Select, DoesNotExpectTooMuchOfACloseCamera) {
  auto sum = even_costs();
  set(sum, 7, {900, 50, 900, 900, 900, 900});
  set(sum, 8, {900, 900, 900, 100, 900, 900});
  // A quarter of a baseline away, both pixels lead to column 7. Pixel 7 fits better, but this
  // camera cannot tell the disparities 1 and 3 apart, so it has no reason to reject pixel 8.
  EXPECT_FLOAT_EQ(select(sum, 8, 10, {0.25F}), 3.0F);
}

TEST(Select, RejectsPartnersOutsideTheRightImage) {
  auto sum = even_costs();
  set(sum, 2, {900, 900, 900, 900, 100, 900});  // right pixel 2 - 4 does not exist
  EXPECT_FLOAT_EQ(select(sum, 2), stereo::kUnknown);
}

}  // namespace
