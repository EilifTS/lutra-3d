FetchContent_Declare(GTest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.16.0
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL
    SYSTEM)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(GTest)

add_executable(tests ambient_occlusion_tests.cpp antialiasing_tests.cpp bloom_tests.cpp camera_tests.cpp culling_tests.cpp environment_tests.cpp instance_transforms_tests.cpp light_tests.cpp material_tests.cpp range_allocator_tests.cpp renderer_tests.cpp scene_tests.cpp shader_layout_tests.cpp shadow_tests.cpp skinning_tests.cpp sky_tests.cpp transform_tests.cpp)
target_link_libraries(tests lutra-3d GTest::gtest GTest::gtest_main)
target_compile_definitions(tests PRIVATE SHADER_DIR="${SHADER_DIR}")
if (LUTRA_3D_ENABLE_GLTF)
    target_sources(tests PRIVATE gltf_motion_tests.cpp gltf_tests.cpp)
    target_link_libraries(tests lutra-3d-gltf)
endif()

include(GoogleTest)

# Only GPU-assisted validation notices a wrong resource index in a shader, and only synchronization validation a missing
# barrier. They need a build with asserts and an installed validation layer to do anything.
set(GPU_ASSISTED_VALIDATION VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT)
set(SYNCHRONIZATION_VALIDATION VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT)

# GPU-assisted validation reports a buffer that was destroyed after its last use, if something else is rendered after that,
# and crashes if it was a render target. The tests that do so only get synchronization validation.
set(TESTS_THAT_DESTROY_USED_RESOURCES "Antialiasing.TurnedOffAgain_LeavesNoHistory:Bloom.InALargerImage_GoesEquallyFar:Bloom.InATinyImage_KeepsTheLight:Environment.RemoveEnvironment_LeavesTheOthers:InstanceTransforms.GrowingBeyondTheInitialBuffers_KeepsWhatWasThere:Scene.GrowingBeyondTheInitialBuffers_KeepsWhatWasThere:Skinning.GrowingBeyondTheInitialBuffers_KeepsThePoses")

# Tests that run at the same time can corrupt the cache of the validation layer, which makes every test after that fail
gtest_discover_tests(tests
    TEST_FILTER "-${TESTS_THAT_DESTROY_USED_RESOURCES}"
    PROPERTIES
    ENVIRONMENT VK_LAYER_ENABLES=${GPU_ASSISTED_VALIDATION},${SYNCHRONIZATION_VALIDATION}
    ENVIRONMENT_MODIFICATION VK_LAYER_USE_INSTRUMENTED_SHADER_CACHE=set:false
    FAIL_REGULAR_EXPRESSION "VL ERROR")
gtest_discover_tests(tests
    TEST_FILTER "${TESTS_THAT_DESTROY_USED_RESOURCES}"
    PROPERTIES
    ENVIRONMENT VK_LAYER_ENABLES=${SYNCHRONIZATION_VALIDATION}
    FAIL_REGULAR_EXPRESSION "VL ERROR")
