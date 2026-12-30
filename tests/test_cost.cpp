#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <random>
#include <utility>
#include <vector>

#include "stereo/cost.hpp"

namespace {

stereo::GrayImage random_image(int width, int height, int lowest, int highest) {
  std::mt19937 rng(1);
  std::uniform_int_distribution<int> value(lowest, highest);
  stereo::GrayImage image(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      image.at(x, y) = static_cast<std::uint8_t>(value(rng));
    }
  }
  return image;
}

/// Fills the cost volume for a reference picture and any number of other pictures and positions.
void compare(const stereo::GrayImage& reference,
             const std::vector<std::pair<stereo::GrayImage, float>>& others,
             stereo::Volume<std::uint8_t>& cost) {
  std::vector<stereo::OtherCamera> cameras;
  for (const auto& [image, position] : others) {
    cameras.push_back({{image, stereo::census_transform(image)}, position});
  }
  stereo::matching_cost({reference, stereo::census_transform(reference)}, cameras, 0,
                        reference.height(), cost);
}

/// The picture of a camera at `position` that looks at a flat wall: everything moves to the left.
stereo::GrayImage moved(const stereo::GrayImage& image, int columns) {
  stereo::GrayImage result(image.width(), image.height());
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      result.at(x, y) = image.at(std::clamp(x + columns, 0, image.width() - 1), y);
    }
  }
  return result;
}

TEST(Census, CountsDarkerNeighbours) {
  stereo::GrayImage image(15, 15, 50);
  EXPECT_EQ(stereo::census_transform(image).at(7, 7), 0U);  // nobody is darker on an even area

  image.at(7, 7) = 90;
  const stereo::CensusImage census = stereo::census_transform(image);
  EXPECT_EQ(std::popcount(census.at(7, 7)), 62);  // all 62 neighbours are darker

  image.at(7, 7) = 10;
  // Each of the 62 pixels around it now has exactly one darker neighbour.
  int answers = 0;
  for (int y = 0; y < 15; ++y) {
    for (int x = 0; x < 15; ++x) {
      answers += std::popcount(stereo::census_transform(image).at(x, y));
    }
  }
  EXPECT_EQ(answers, 62);
}

TEST(Census, IgnoresBrightnessAndContrast) {
  const stereo::GrayImage image = random_image(40, 30, 0, 100);
  stereo::GrayImage brighter(40, 30);
  for (int y = 0; y < 30; ++y) {
    for (int x = 0; x < 40; ++x) {
      brighter.at(x, y) = static_cast<std::uint8_t>(2 * image.at(x, y) + 30);
    }
  }
  const stereo::CensusImage a = stereo::census_transform(image);
  const stereo::CensusImage b = stereo::census_transform(brighter);
  for (int y = 0; y < 30; ++y) {
    for (int x = 0; x < 40; ++x) {
      ASSERT_EQ(a.at(x, y), b.at(x, y));
    }
  }
}

TEST(MatchingCost, IsZeroAtTheTrueShift) {
  constexpr int kShift = 6;
  const stereo::GrayImage left = random_image(60, 20, 0, 255);
  stereo::GrayImage right(60, 20);
  for (int y = 0; y < 20; ++y) {
    for (int x = 0; x < 60; ++x) {
      right.at(x, y) = left.at(std::min(x + kShift, 59), y);
    }
  }
  stereo::Volume<std::uint8_t> cost;
  cost.resize(60, 20, 16);
  compare(left, {{right, 1.0F}}, cost);
  // Away from the border, where the census windows see the same pixels.
  for (int y = 0; y < 20; ++y) {
    for (int x = 12; x < 50; ++x) {
      ASSERT_EQ(cost.at(x, y)[kShift], 0);
      ASSERT_GT(cost.at(x, y)[kShift + 1], 0);
    }
  }
  // The partner of pixel 3 at disparity 4 would be pixel -1.
  EXPECT_EQ(cost.at(3, 5)[4], stereo::kMaxCost);
  EXPECT_LT(cost.at(4, 5)[4], stereo::kMaxCost);
}

TEST(MatchingCost, AddsTheBrightnessDifferenceUpToALimit) {
  // On even pictures all census answers are "no", so only the brightness counts.
  const stereo::GrayImage dark(20, 10, 100);
  stereo::Volume<std::uint8_t> cost;
  cost.resize(20, 10, 4);
  for (const auto& [other, expected] : {std::pair{100, 0}, {93, 7}, {107, 7}, {250, 31}}) {
    const stereo::GrayImage right(20, 10, static_cast<std::uint8_t>(other));
    compare(dark, {{right, 1.0F}}, cost);
    EXPECT_EQ(cost.at(10, 5)[2], expected) << other;
  }
}

TEST(MatchingCost, FindsPartnersOfCamerasOnBothSides) {
  const stereo::GrayImage reference = random_image(80, 12, 0, 255);
  stereo::Volume<std::uint8_t> cost;
  cost.resize(80, 12, 16);
  // A wall at disparity 8 seen from half a baseline to the left up to two to the right.
  for (const auto& [position, columns] :
       {std::pair{-0.5F, -4}, {0.25F, 2}, {1.0F, 8}, {2.0F, 16}}) {
    compare(reference, {{moved(reference, columns), position}}, cost);
    for (int x = 25; x < 55; ++x) {
      ASSERT_EQ(cost.at(x, 6)[8], 0) << "position " << position;
      ASSERT_GT(cost.at(x, 6)[0], 0) << "position " << position;
    }
  }
}

TEST(MatchingCost, TrustsTheBetterHalfOfTheCamerasMore) {
  // Even pictures again, so that the cost is the brightness difference.
  const stereo::GrayImage reference(20, 8, 100);
  const auto camera = [](int brightness, float position) {
    return std::pair{stereo::GrayImage(20, 8, static_cast<std::uint8_t>(brightness)), position};
  };
  stereo::Volume<std::uint8_t> cost;
  cost.resize(20, 8, 6);
  // The differences are 10, 30, 4 and 20. 4 and 10 count four times: 106 / 10 is about 11.
  compare(reference, {camera(110, 1.0F), camera(130, -1.0F), camera(104, 1.0F), camera(120, -1.0F)},
          cost);
  EXPECT_EQ(cost.at(10, 4)[5], 11);
  // At the left edge the two cameras on the right see nothing. 30 and 20 remain: 110 / 5.
  EXPECT_EQ(cost.at(2, 4)[5], 22);
  EXPECT_EQ(cost.at(2, 4)[2], 11);
  // Two of three are the better half: 4 and 20 count four times, and 126 / 9 is 14.
  compare(reference, {camera(104, 1.0F), camera(130, 1.0F), camera(120, -1.0F)}, cost);
  EXPECT_EQ(cost.at(10, 4)[5], 14);
  // Here one camera sees the partner, and then none.
  compare(reference, {camera(110, 1.0F), camera(120, 2.0F)}, cost);
  EXPECT_EQ(cost.at(2, 4)[2], 10);
  EXPECT_EQ(cost.at(2, 4)[5], stereo::kMaxCost);
}

TEST(MatchingCost, StaysSharpWithCamerasCloseToTheReference) {
  const stereo::GrayImage reference = random_image(90, 12, 0, 255);
  stereo::Volume<std::uint8_t> cost;
  cost.resize(90, 12, 16);
  // A wall at disparity 8. For the two close cameras 8 and 9 lead to the same partner, and they
  // are half of all cameras. The two far ones must still make a difference.
  compare(reference,
          {{moved(reference, 2), 0.25F},
           {moved(reference, -2), -0.25F},
           {moved(reference, 8), 1.0F},
           {moved(reference, 12), 1.5F}},
          cost);
  for (int x = 30; x < 60; ++x) {
    ASSERT_EQ(cost.at(x, 6)[8], 0);
    ASSERT_GT(cost.at(x, 6)[9], 0);
  }
}

}  // namespace
