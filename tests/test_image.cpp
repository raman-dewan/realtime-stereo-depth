#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "stereo/cloud.hpp"
#include "stereo/image.hpp"

namespace {

std::string temporary(const std::string& name) {
  return (std::filesystem::temp_directory_path() / ("stereo_test_" + name)).string();
}

std::string read_all(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

TEST(Image, SurvivesAPngFile) {
  stereo::ColorImage image(3, 2);
  image.at(0, 0) = {255, 0, 0};
  image.at(2, 1) = {1, 2, 3};
  const std::string path = temporary("image.png");
  stereo::save_png(path, image);
  const stereo::ColorImage copy = stereo::load_image(path);
  std::filesystem::remove(path);
  ASSERT_EQ(copy.width(), 3);
  ASSERT_EQ(copy.height(), 2);
  EXPECT_EQ(copy.at(0, 0).r, 255);
  EXPECT_EQ(copy.at(2, 1).b, 3);
}

TEST(Image, ReportsMissingAndDamagedFiles) {
  EXPECT_THROW(stereo::load_image("does/not/exist.png"), std::runtime_error);
  const std::string path = temporary("broken.png");
  std::ofstream(path) << "this is not a picture";
  EXPECT_THROW(stereo::load_image(path), std::runtime_error);
  std::filesystem::remove(path);
  EXPECT_THROW(stereo::save_png("does/not/exist/out.png", stereo::ColorImage(2, 2)),
               std::runtime_error);
}

TEST(Image, TurnsColoursIntoGrey) {
  stereo::ColorImage image(3, 1);
  image.at(0, 0) = {255, 255, 255};
  image.at(1, 0) = {0, 255, 0};
  EXPECT_EQ(stereo::to_gray(image).at(0, 0), 255);
  EXPECT_EQ(stereo::to_gray(image).at(1, 0), 149);  // green counts 58.6 %
  EXPECT_EQ(stereo::to_gray(image).at(2, 0), 0);
}

TEST(Image, WritesExactDisparities) {
  stereo::DisparityMap map(2, 2);
  map.at(0, 0) = 1.25F;
  map.at(0, 1) = stereo::kUnknown;
  const std::string path = temporary("map.pfm");
  stereo::save_pfm(path, map);
  const std::string bytes = read_all(path);
  std::filesystem::remove(path);
  const std::string header = "Pf\n2 2\n-1.0\n";
  ASSERT_EQ(bytes.size(), header.size() + 16);
  EXPECT_EQ(bytes.substr(0, header.size()), header);
  float values[4];
  std::memcpy(values, bytes.data() + header.size(), sizeof(values));
  EXPECT_FLOAT_EQ(values[0], stereo::kUnknown);  // PFM files start with the bottom row
  EXPECT_FLOAT_EQ(values[2], 1.25F);
}

TEST(Image, ColoursNearRedAndFarBlue) {
  stereo::DisparityMap map(3, 1);
  map.at(0, 0) = 10.0F;
  map.at(1, 0) = 50.0F;
  map.at(2, 0) = stereo::kUnknown;
  const stereo::ColorImage image = stereo::colorize(map, 64.0F);
  EXPECT_GT(image.at(0, 0).b, image.at(0, 0).r);
  EXPECT_GT(image.at(1, 0).r, image.at(1, 0).b);
  EXPECT_EQ(image.at(2, 0).r + image.at(2, 0).g + image.at(2, 0).b, 0);
}

TEST(Cloud, UsesTheCameraGeometry) {
  // Focal length 100 pixels, cameras 0.2 m apart: a shift of 10 pixels means 2 m.
  const stereo::Camera camera{100.0F, 0.2F};
  EXPECT_FLOAT_EQ(stereo::depth_from_disparity(10.0F, camera), 2.0F);

  stereo::DisparityMap map(3, 1, 10.0F);
  map.at(1, 0) = stereo::kUnknown;
  const auto points = stereo::point_cloud(map, stereo::ColorImage(3, 1), camera);
  ASSERT_EQ(points.size(), 2U);
  EXPECT_FLOAT_EQ(points[0].x, -0.02F);  // one pixel left of the centre, 2 m away
  EXPECT_FLOAT_EQ(points[0].y, 0.0F);
  EXPECT_FLOAT_EQ(points[0].z, 2.0F);
}

TEST(Cloud, NeedsACameraAndMatchingSizes) {
  const stereo::DisparityMap map(3, 1, 10.0F);
  EXPECT_THROW(stereo::point_cloud(map, stereo::ColorImage(3, 1), {}), std::invalid_argument);
  EXPECT_THROW(stereo::point_cloud(map, stereo::ColorImage(4, 1), {100.0F, 0.2F}),
               std::invalid_argument);
}

TEST(Cloud, WritesPlyFiles) {
  const std::string path = temporary("cloud.ply");
  stereo::save_ply(path, {{1.0F, 2.0F, 3.0F, {4, 5, 6}}});
  const std::string text = read_all(path);
  std::filesystem::remove(path);
  EXPECT_NE(text.find("element vertex 1\n"), std::string::npos);
  EXPECT_NE(text.find("end_header\n1 2 3 4 5 6\n"), std::string::npos);
}

}  // namespace
