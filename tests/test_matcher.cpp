#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <utility>
#include <vector>

#include "stereo/matcher.hpp"

namespace {

constexpr int kWidth = 160;
constexpr int kHeight = 100;

constexpr int kWall = 5;
constexpr int kSquare = 14;

/// A square (disparity 14) in front of a wall (disparity 5), both covered with random dots.
class Scene {
 public:
  Scene() {
    std::mt19937 rng(3);
    std::uniform_int_distribution<int> dot(20, 220);
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth + 2 * kMargin; ++x) {
        wall_.at(x, y) = static_cast<std::uint8_t>(dot(rng));
        square_.at(x, y) = static_cast<std::uint8_t>(dot(rng));
      }
    }
  }

  /// What a camera sees that stands `position` baselines to the right of the reference camera.
  stereo::GrayImage seen_from(int position) const {
    stereo::GrayImage image(kWidth, kHeight);
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        const int on_square = x + position * kSquare;
        const int on_wall = x + position * kWall;
        image.at(x, y) = in_square(on_square, y) ? square_.at(on_square + kMargin, y)
                                                 : wall_.at(on_wall + kMargin, y);
      }
    }
    return image;
  }

  static float truth(int x, int y) { return static_cast<float>(in_square(x, y) ? kSquare : kWall); }

  /// Can the camera at `position` see what the reference camera sees in this pixel?
  static bool visible_from(int position, int x, int y) {
    const bool near = in_square(x, y);
    const int column = x - position * (near ? kSquare : kWall);
    return column >= 0 && column < kWidth && (near || !in_square(column + position * kSquare, y));
  }

 private:
  static bool in_square(int x, int y) { return x >= 60 && x < 110 && y >= 30 && y < 70; }

  static constexpr int kMargin = 40;
  stereo::GrayImage wall_{kWidth + 2 * kMargin, kHeight};
  stereo::GrayImage square_{kWidth + 2 * kMargin, kHeight};
};

stereo::Options small_scene_options() {
  stereo::Options options;
  options.disparities = 32;
  options.min_island = 50;
  return options;
}

struct Shares {
  double wrong = 0.0;  // off by more than half a pixel, or unknown
  double unknown = 0.0;
};

/// Looks at the pixels that the camera on the right can see, or at those that it cannot see.
Shares check(const stereo::DisparityMap& map, bool visible) {
  int count = 0;
  int wrong = 0;
  int unknown = 0;
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      if (Scene::visible_from(1, x, y) == visible) {
        ++count;
        wrong += std::abs(map.at(x, y) - Scene::truth(x, y)) > 0.5F ? 1 : 0;
        unknown += map.at(x, y) < 0.0F ? 1 : 0;
      }
    }
  }
  EXPECT_GT(count, 500);
  return {static_cast<double>(wrong) / count, static_cast<double>(unknown) / count};
}

TEST(Matcher, FindsASquareInFrontOfAWall) {
  const Scene scene;
  stereo::Matcher matcher(small_scene_options());
  EXPECT_LT(check(matcher.compute(scene.seen_from(0), scene.seen_from(1)), true).wrong, 0.01);
}

TEST(Matcher, KnowsWhatOnlyOneCameraCanSee) {
  const Scene scene;
  stereo::Options options = small_scene_options();
  options.fill = false;
  stereo::Matcher matcher(options);
  EXPECT_GT(check(matcher.compute(scene.seen_from(0), scene.seen_from(1)), false).unknown, 0.9);
}

TEST(Matcher, AThirdCameraSeesWhatTheSecondCannot) {
  const Scene scene;
  stereo::Options options = small_scene_options();
  options.fill = false;
  stereo::Matcher matcher(options);
  const auto map = matcher.compute(scene.seen_from(0),
                                   {{scene.seen_from(1), 1.0F}, {scene.seen_from(-1), -1.0F}});
  EXPECT_LT(check(map, false).wrong, 0.1);
  EXPECT_LT(check(map, true).wrong, 0.01);
}

TEST(Matcher, ManyCamerasOutvoteABrokenOne) {
  const Scene scene;
  const std::vector<stereo::OtherPicture> others{{scene.seen_from(1), 1.0F},
                                                 {scene.seen_from(-1), -1.0F},
                                                 {scene.seen_from(2), 2.0F},
                                                 {stereo::GrayImage(kWidth, kHeight, 0), -2.0F}};
  stereo::Matcher matcher(small_scene_options());
  EXPECT_LT(check(matcher.compute(scene.seen_from(0), others), true).wrong, 0.02);
}

TEST(Matcher, CopesWithADarkerSecondCamera) {
  const Scene scene;
  stereo::GrayImage right = scene.seen_from(1);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      right.at(x, y) = static_cast<std::uint8_t>(0.7 * right.at(x, y));
    }
  }
  stereo::Matcher matcher(small_scene_options());
  EXPECT_LT(check(matcher.compute(scene.seen_from(0), right), true).wrong, 0.02);
}

TEST(Matcher, MeasuresFractionsOfAPixelOnASlope) {
  // A smooth pattern on a wall that comes closer from left to right: disparity 4 + 0.05 x.
  const auto pattern = [](double x, int y) {
    return 128.0 + 40.0 * std::sin(0.9 * x + 0.3 * y) + 40.0 * std::sin(0.37 * x - 0.5 * y) +
           30.0 * std::sin(0.61 * x + 0.8 * y);
  };
  stereo::GrayImage left(kWidth, kHeight);
  stereo::GrayImage right(kWidth, kHeight);
  for (int y = 0; y < kHeight; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      left.at(x, y) = static_cast<std::uint8_t>(std::lround(pattern(x, y)));
      right.at(x, y) = static_cast<std::uint8_t>(std::lround(pattern((x + 4.0) / 0.95, y)));
    }
  }
  const auto map = stereo::Matcher(small_scene_options()).compute(left, right);
  double error = 0.0;
  int count = 0;
  for (int y = 10; y < kHeight - 10; ++y) {
    for (int x = 20; x < kWidth - 20; ++x) {
      error += std::abs(map.at(x, y) - (4.0 + 0.05 * x));
      ++count;
    }
  }
  EXPECT_LT(error / count, 0.15);  // whole numbers alone would give 0.25
}

TEST(Matcher, GivesTheSameResultWithOneAndTwoThreads) {
  const Scene scene;
  const std::vector<stereo::OtherPicture> others{{scene.seen_from(1), 1.0F},
                                                 {scene.seen_from(-1), -1.0F}};
  stereo::Options options = small_scene_options();
  options.threads = 1;
  const auto one = stereo::Matcher(options).compute(scene.seen_from(0), others);
  options.threads = 2;
  stereo::Matcher matcher(options);
  for (int frame = 0; frame < 3; ++frame) {  // the second and third frame reuse the memory
    const auto two = matcher.compute(scene.seen_from(0), others);
    for (int y = 0; y < kHeight; ++y) {
      for (int x = 0; x < kWidth; ++x) {
        ASSERT_EQ(one.at(x, y), two.at(x, y));
      }
    }
  }
}

TEST(Matcher, AcceptsTinyPictures) {
  for (const auto& [width, height] : {std::pair{1, 1}, {5, 1}, {1, 5}, {3, 2}}) {
    const stereo::GrayImage image(width, height, 9);
    const auto map = stereo::Matcher(stereo::Options{}).compute(image, image);
    EXPECT_EQ(map.width(), width);
    EXPECT_EQ(map.height(), height);
  }
}

TEST(Matcher, RejectsBadInput) {
  const auto with = [](auto change) {
    stereo::Options options;
    change(options);
    return options;
  };
  EXPECT_THROW(stereo::Matcher(with([](auto& o) { o.disparities = 1; })), std::invalid_argument);
  EXPECT_THROW(stereo::Matcher(with([](auto& o) { o.disparities = 257; })), std::invalid_argument);
  EXPECT_THROW(stereo::Matcher(with([](auto& o) { o.threads = 0; })), std::invalid_argument);
  EXPECT_THROW(stereo::Matcher(with([](auto& o) { o.uniqueness = -1; })), std::invalid_argument);
  EXPECT_THROW(stereo::Matcher(with([](auto& o) { o.min_island = -1; })), std::invalid_argument);
  EXPECT_THROW(stereo::Matcher(with([](auto& o) { o.penalties.large = 200; })),
               std::invalid_argument);
  stereo::Matcher matcher(stereo::Options{});
  EXPECT_THROW(matcher.compute(stereo::GrayImage(10, 10), stereo::GrayImage(11, 10)),
               std::invalid_argument);
  EXPECT_THROW(matcher.compute(stereo::GrayImage(), stereo::GrayImage()), std::invalid_argument);
  const stereo::GrayImage image(10, 10);
  EXPECT_THROW(matcher.compute(image, std::vector<stereo::OtherPicture>{}), std::invalid_argument);
  EXPECT_THROW(matcher.compute(image, {{image, 0.0F}}), std::invalid_argument);
  EXPECT_THROW(matcher.compute(image, {{image, std::nanf("")}}), std::invalid_argument);
  EXPECT_THROW(matcher.compute(image, std::vector<stereo::OtherPicture>(33, {image, 1.0F})),
               std::invalid_argument);
}

}  // namespace
