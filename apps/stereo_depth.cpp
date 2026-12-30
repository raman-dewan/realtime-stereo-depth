// Computes the depth of a scene from two or more photos.
//
//   stereo_depth LEFT RIGHT OUTPUT.png [--name value ...]

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "stereo/cloud.hpp"
#include "stereo/matcher.hpp"

namespace {

constexpr const char* kUsage =
    "usage: stereo_depth LEFT RIGHT OUTPUT.png [options]\n"
    "\n"
    "The pictures must be rectified (same row = same height). OUTPUT.png shows near things in red\n"
    "and far things in blue.\n"
    "\n"
    "  --camera POSITION=FILE   a further picture from a camera in the same row; may be repeated.\n"
    "                      LEFT stands at 0 and RIGHT at 1, so 2 is as far again to the right\n"
    "                      and -0.5 half as far to the left\n"
    "  --disparities N     search range in pixels, 2 to 256 (default 64)\n"
    "  --threads N         1 or 2 (default 2)\n"
    "  --fill 0            leave pixels without a reliable match black\n"
    "  --pfm FILE          also write the exact disparities\n"
    "  --ply FILE          also write a coloured 3-D point cloud; needs --focal and --baseline\n"
    "  --focal PIXELS      focal length of the cameras\n"
    "  --baseline LENGTH   distance between the cameras, in the unit wanted for the depth\n"
    "\n"
    "Tuning: --small-step N, --jump N, --jump-at-edge N, --uniqueness PERCENT,\n"
    "--max-disagreement N, --min-island PIXELS (see docs/DESIGN.md)\n";

int to_int(const std::string& text) {
  std::size_t used = 0;
  const int value = std::stoi(text, &used);
  if (used != text.size()) {
    throw std::invalid_argument(text);
  }
  return value;
}

float to_float(const std::string& text) {
  std::size_t used = 0;
  const float value = std::stof(text, &used);
  if (used != text.size()) {
    throw std::invalid_argument(text);
  }
  return value;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4 || argc % 2 != 0) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  stereo::Options options;
  stereo::Camera camera;
  std::string pfm;
  std::string ply;
  std::vector<std::pair<float, std::string>> cameras{{1.0F, argv[2]}};
  const std::map<std::string, std::function<void(const std::string&)>> settings{
      {"--camera",
       [&](const std::string& v) {
         const std::size_t equals = v.find('=');
         if (equals == std::string::npos) {
           throw std::invalid_argument(v);
         }
         cameras.emplace_back(to_float(v.substr(0, equals)), v.substr(equals + 1));
       }},
      {"--disparities", [&](const std::string& v) { options.disparities = to_int(v); }},
      {"--threads", [&](const std::string& v) { options.threads = to_int(v); }},
      {"--fill", [&](const std::string& v) { options.fill = to_int(v) != 0; }},
      {"--pfm", [&](const std::string& v) { pfm = v; }},
      {"--ply", [&](const std::string& v) { ply = v; }},
      {"--focal", [&](const std::string& v) { camera.focal = to_float(v); }},
      {"--baseline", [&](const std::string& v) { camera.baseline = to_float(v); }},
      {"--small-step", [&](const std::string& v) { options.penalties.small = to_int(v); }},
      {"--jump", [&](const std::string& v) { options.penalties.large = to_int(v); }},
      {"--jump-at-edge",
       [&](const std::string& v) { options.penalties.large_at_edge = to_int(v); }},
      {"--uniqueness", [&](const std::string& v) { options.uniqueness = to_int(v); }},
      {"--max-disagreement", [&](const std::string& v) { options.max_disagreement = to_int(v); }},
      {"--min-island", [&](const std::string& v) { options.min_island = to_int(v); }},
  };
  for (int i = 4; i < argc; i += 2) {
    const auto setting = settings.find(argv[i]);
    if (setting == settings.end()) {
      std::fprintf(stderr, "error: unknown option %s\n\n%s", argv[i], kUsage);
      return 2;
    }
    try {
      setting->second(argv[i + 1]);
    } catch (const std::exception&) {
      std::fprintf(stderr, "error: %s does not accept \"%s\"\n", argv[i], argv[i + 1]);
      return 2;
    }
  }

  try {
    const stereo::ColorImage left = stereo::load_image(argv[1]);
    std::vector<stereo::OtherPicture> others;
    for (const auto& [position, file] : cameras) {
      others.push_back({stereo::to_gray(stereo::load_image(file)), position});
    }
    stereo::Matcher matcher(options);
    const stereo::DisparityMap map = matcher.compute(stereo::to_gray(left), others);
    stereo::save_png(argv[3], stereo::colorize(map, static_cast<float>(options.disparities)));
    if (!pfm.empty()) {
      stereo::save_pfm(pfm, map);
    }
    if (!ply.empty()) {
      stereo::save_ply(ply, stereo::point_cloud(map, left, camera));
    }
  } catch (const std::exception& error) {
    std::fprintf(stderr, "error: %s\n", error.what());
    return 1;
  }
  return 0;
}
