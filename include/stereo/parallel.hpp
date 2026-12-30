#pragma once

#include <future>

namespace stereo {

/// Runs both jobs, at the same time if two threads are allowed, and returns when both are done.
/// If a job throws, the exception arrives here.
template <typename One, typename Two>
void side_by_side(int threads, One&& one, Two&& two) {
  if (threads > 1) {
    std::future<void> other = std::async(std::launch::async, two);
    one();
    other.get();
  } else {
    one();
    two();
  }
}

/// Runs work(first, last) for the first and the second half of 0 .. count - 1.
template <typename Work>
void split(int count, int threads, Work&& work) {
  side_by_side(threads, [&] { work(0, count / 2); }, [&] { work(count / 2, count); });
}

}  // namespace stereo
