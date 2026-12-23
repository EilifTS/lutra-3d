FetchContent_Declare(GTest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.16.0
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL
    SYSTEM)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(GTest)

add_executable(tests renderer_tests.cpp)
target_link_libraries(tests lutra-3d GTest::gtest GTest::gtest_main)

include(GoogleTest)

# Only GPU-assisted validation notices a wrong resource index in a shader, and only synchronization validation a missing
# barrier. They need a build with asserts and an installed validation layer to do anything.
gtest_discover_tests(tests PROPERTIES
    ENVIRONMENT VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT,VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT
    FAIL_REGULAR_EXPRESSION "VL ERROR")
