find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
    GIT_SHALLOW TRUE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_executable(stereo_tests test_aggregate.cpp test_clean.cpp test_cost.cpp test_image.cpp
                            test_matcher.cpp test_select.cpp)
target_link_libraries(stereo_tests PRIVATE stereo GTest::gtest_main)
gtest_discover_tests(stereo_tests NO_PRETTY_VALUES)
