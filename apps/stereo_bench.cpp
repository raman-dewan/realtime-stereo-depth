// Measures the time per frame.
//
//   stereo_bench LEFT RIGHT [DISPARITIES] [THREADS] [FRAMES] [CAMERAS]
//
// More than two cameras are only simulated: the right picture is used again at other positions.
// The time does not depend on what the pictures show.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <vector>

#include "stereo/matcher.hpp"

int main(int argc, char** argv) {
  if (argc < 3 || argc > 7) {
    std::fprintf(stderr, "usage: %s LEFT RIGHT [DISPARITIES] [THREADS] [FRAMES] [CAMERAS]\n",
                 argv[0]);
    return 2;
  }
  try {
    const stereo::GrayImage left = stereo::to_gray(stereo::load_image(argv[1]));
    const stereo::GrayImage right = stereo::to_gray(stereo::load_image(argv[2]));
    stereo::Options options;
    options.disparities = argc > 3 ? std::atoi(argv[3]) : 64;
    options.threads = argc > 4 ? std::atoi(argv[4]) : 2;
    const int frames = argc > 5 ? std::max(1, std::atoi(argv[5])) : 30;
    const int cameras = argc > 6 ? std::max(2, std::atoi(argv[6])) : 2;
    std::vector<stereo::OtherPicture> others{{right, 1.0F}};
    for (int i = 2; i < cameras; ++i) {
      others.push_back({right, (i % 2 == 0 ? -0.25F : 0.25F) * static_cast<float>(i / 2)});
    }

    stereo::Matcher matcher(options);
    std::vector<double> times;
    matcher.compute(left, others);  // the first frame also allocates the memory
    for (int i = 0; i < frames; ++i) {
      const auto begin = std::chrono::steady_clock::now();
      matcher.compute(left, others);
      const std::chrono::duration<double, std::milli> time =
          std::chrono::steady_clock::now() - begin;
      times.push_back(time.count());
    }
    std::sort(times.begin(), times.end());
    const double median = times[times.size() / 2];
    std::printf(
        "%d cameras, %d x %d pixels, %d disparities, %d thread(s): %.1f ms per frame (%.0f fps)\n",
        cameras, left.width(), left.height(), options.disparities, options.threads, median,
        1000.0 / median);
  } catch (const std::exception& error) {
    std::fprintf(stderr, "error: %s\n", error.what());
    return 1;
  }
  return 0;
}
