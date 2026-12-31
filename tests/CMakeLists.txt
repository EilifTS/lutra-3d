FetchContent_Declare(GTest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.16.0
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL
    SYSTEM)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(GTest)

add_executable(tests ambient_occlusion_tests.cpp antialiasing_tests.cpp bloom_tests.cpp camera_tests.cpp color_grading_tests.cpp culling_tests.cpp distance_sorting_tests.cpp environment_tests.cpp fog_tests.cpp growing_buffer_tests.cpp instance_transforms_tests.cpp light_tests.cpp line_tests.cpp local_shadow_tests.cpp material_tests.cpp particle_tests.cpp polygon_particle_tests.cpp range_allocator_tests.cpp reflection_tests.cpp renderer_tests.cpp scene_tests.cpp shader_layout_tests.cpp shadow_tests.cpp skinning_tests.cpp sky_tests.cpp transform_tests.cpp transparency_tests.cpp water_tests.cpp wind_tests.cpp)
target_link_libraries(tests lutra-3d GTest::gtest GTest::gtest_main)
target_compile_definitions(tests PRIVATE SHADER_DIR="${SHADER_DIR}")
if (LUTRA_3D_ENABLE_GLTF)
    target_sources(tests PRIVATE gltf_motion_tests.cpp gltf_tests.cpp gltf_triangles_tests.cpp)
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

# It also makes a test several times slower, since the driver has much larger shaders to compile. So only these get it,
# which together use every resource that the shaders do. Add one for each shader or resource that is added.
set(TESTS_OF_EVERY_SHADER_RESOURCE
    AmbientOcclusion.AfterResize_LooksTheSame
    AmbientOcclusion.InAReflection_OnlyDarkensWhatIsHidden
    Antialiasing.Resize_StartsAgain
    Antialiasing.StillImage_DoesNotFlicker
    Bloom.AfterResize_LooksTheSame
    Culling.WithManyDraws_KeepsTheInstancesOfEach
    Culling.WithMoreMeshesThanFitInTheFirstBuffers_DrawsEach
    Environment.InAMirror_IsWhatIsInTheReflectedDirection
    Environment.OfTheSky_CanChangeWithoutAnUpload
    Environment.WithOneColor_LooksLikeAUniformSky
    Fog.FarAwayOnWater_HidesTheHorizon
    Fog.InFrontOfGlass_HidesWhatItReflectsAndWhatIsBehindIt
    Fog.OverWater_IsOnlyAboveTheSurface
    InstanceTransforms.*
    Light.RemoveLight_LeavesTheOthers
    Light.Thousands_LightTheirOwnPartOfTheWall
    Line.OfMoreThanFitInTheFirstBuffer_IsDrawn
    LocalShadow.OfACutout_LetsLightThroughTheTransparentParts
    LocalShadow.OnATransparentSurface_IsThereToo
    LocalShadow.OnWater_HidesTheReflectionOfTheLamp
    LocalShadow/LampWithShadows.ThingsThatAreNotInFrontOfIt_CastNoShadows/Point
    Material.AlphaCutoff_ShowsWhatIsBehindTheTransparentParts
    Material.MetallicRoughnessTexture_HasRoughnessInGreenAndMetallicInBlue
    Material.NormalTexture_ActsLikeTheSameNormalInTheMesh
    Material.OcclusionTexture_DarkensTheSkylight
    Material.SetMaterial_ReplacesTheTexture_WhichCanThenBeRemoved
    Material.TextureWrap_DecidesWhatIsOutsideOfTheTexture
    Particles.InShadows_AreNotLit
    Particles.WithAnAnimation_ShowTheFrame
    Particles.WithTemporalAntialiasing_AreAsBrightAsWithout_WhenTheyMove
    PolygonParticles.OfSeveralMeshes_LookLikeInstances
    PolygonParticles.OfMoreThanFitInTheFirstBuffer_DrawsEach
    Reflection.AfterResize_LooksTheSame
    Reflection.OnWater_IsAsStrongAsThatOfASkyWithTheSameColor
    Reflection.WithTemporalAntialiasing_StaysInItsPlace
    Renderer.Render_ScenesAndCamerasInOneCommandBuffer_AreIndependent
    Renderer.Render_WithPipelinesCreatedAtOnce_LooksTheSame
    Renderer.Resize_RendersWithTheOtherSize
    Scene.AddMesh_InThePlaceOfARemovedOne_DrawsTheAddedMesh
    Scene.RemoveInstance_LeavesTheOthers
    Shadow.AtEveryDistance_IsWhereTheCasterIs
    Shadow.OfACutout_LetsLightThroughTheTransparentParts
    Skinning.RemoveInstance_LeavesThePosesOfTheOthers
    Skinning.SetPoses_StartsEachPoseAtItsFirstJoint
    Skinning.SeveralMeshes_HaveTheirOwnWeights
    Skinning.Shadow_FollowsThePose
    Transparency.OfASkinnedInstance_FollowsThePose
    Transparency.OfMoreThanFitInTheFirstBuffers_DrawsEach
    Transparency.SeveralBehindEachOther_AreDrawnFromBackToFront_ForEachCamera
    Transparency/SurfaceWithTransparency.WithFullOpacity_LooksLikeOneWithout/Glossy
    Water.AfterResize_LooksLikeWithoutIt
    Water.AtAnAngle_BendsTheLight
    Water.WithLamps_ReflectsEachWhereItIs
    Wind.OfAGlassPole_MovesItsTop
    Wind/ShadowInTheWind.FollowsThePole/CutoutInLamplight
    Wind/ShadowInTheWind.FollowsThePole/SolidInSunlight)
list(JOIN TESTS_OF_EVERY_SHADER_RESOURCE ":" TESTS_OF_EVERY_SHADER_RESOURCE)

# Tests that run at the same time can corrupt the cache of the validation layer, which makes every test after that fail
gtest_discover_tests(tests
    TEST_FILTER "${TESTS_OF_EVERY_SHADER_RESOURCE}-${TESTS_THAT_DESTROY_USED_RESOURCES}"
    PROPERTIES
    ENVIRONMENT VK_LAYER_ENABLES=${GPU_ASSISTED_VALIDATION},${SYNCHRONIZATION_VALIDATION}
    ENVIRONMENT_MODIFICATION VK_LAYER_USE_INSTRUMENTED_SHADER_CACHE=set:false
    FAIL_REGULAR_EXPRESSION "VL ERROR")
foreach(TEST_FILTER IN ITEMS "${TESTS_THAT_DESTROY_USED_RESOURCES}" "-${TESTS_OF_EVERY_SHADER_RESOURCE}:${TESTS_THAT_DESTROY_USED_RESOURCES}")
    gtest_discover_tests(tests
        TEST_FILTER "${TEST_FILTER}"
        PROPERTIES
        ENVIRONMENT VK_LAYER_ENABLES=${SYNCHRONIZATION_VALIDATION}
        FAIL_REGULAR_EXPRESSION "VL ERROR")
endforeach()
