cmake_minimum_required (VERSION 3.28)
project(lutra-3d LANGUAGES CXX)

option(LUTRA_3D_ENABLE_GLTF "Add the library lutra-3d-gltf, which loads glTF files" ${PROJECT_IS_TOP_LEVEL})
option(LUTRA_3D_BUILD_SAMPLES "Build samples" ${PROJECT_IS_TOP_LEVEL})
option(LUTRA_3D_BUILD_TESTS "Build tests" ${PROJECT_IS_TOP_LEVEL})

# Define library files
file(GLOB LUTRA_3D_INCLUDES CONFIGURE_DEPENDS
    include/lutra-3d/*.h
    include/lutra-3d/internal/*.h
)

file(GLOB LUTRA_3D_SOURCES CONFIGURE_DEPENDS
    src/lutra-3d/*.h
    src/lutra-3d/*.cpp
)

# Create library
add_library(lutra-3d STATIC ${LUTRA_3D_INCLUDES} ${LUTRA_3D_SOURCES})
target_include_directories(lutra-3d PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(lutra-3d PUBLIC cxx_std_20)

include(FetchContent)

# LutraGFX. A project that declares it before lutra-3d decides the version for both. GIT_SHALLOW can not be used, since
# it only works with branches and tags.
FetchContent_Declare(
    lutra-gfx
    GIT_REPOSITORY https://github.com/EilifTS/lutra-gfx.git
    GIT_TAG 24db053da46ac83ee92132d07c8753f558fca91b
    EXCLUDE_FROM_ALL
    SYSTEM)
FetchContent_MakeAvailable(lutra-gfx)
target_link_libraries(lutra-3d PUBLIC lutra-gfx)

# LutraMath
FetchContent_Declare(
    lutra-math
    GIT_REPOSITORY https://github.com/EilifTS/lutra-math.git
    GIT_TAG 260e1c5d7ff74fdb8878a3dddf73cdca4d4ac113
    EXCLUDE_FROM_ALL
    SYSTEM)
FetchContent_MakeAvailable(lutra-math)
target_link_libraries(lutra-3d PUBLIC lutra-math)

# Shaders
set(SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/lutra-3d/shaders)
set(SHADER_INCLUDES -I ${CMAKE_CURRENT_SOURCE_DIR}/include)
foreach(SHADER AmbientOcclusion AmbientOcclusionBlur Fog Geometry Lighting Lines LocalLights Particles PolygonParticles ScreenReflections ShadowMap TemporalAntialiasing Tonemapping Transparent Water WaterBackground)
    lutra_gfx_compile_shader(${SHADER_DIR}/${SHADER}.hlsl vs ${SHADER_DIR}/${SHADER}.vs.h ${SHADER_INCLUDES})
    lutra_gfx_compile_shader(${SHADER_DIR}/${SHADER}.hlsl ps ${SHADER_DIR}/${SHADER}.ps.h ${SHADER_INCLUDES})
endforeach()
lutra_gfx_compile_shader(${SHADER_DIR}/Geometry.hlsl ps ${SHADER_DIR}/GeometryCutout.ps.h ${SHADER_INCLUDES} -D IS_CUTOUT)
lutra_gfx_compile_shader(${SHADER_DIR}/Transparent.hlsl ps ${SHADER_DIR}/TransparentBack.ps.h ${SHADER_INCLUDES} -D IS_BACK)
lutra_gfx_compile_shader(${SHADER_DIR}/ShadowMap.hlsl vs ${SHADER_DIR}/ShadowMapCutout.vs.h ${SHADER_INCLUDES} -D IS_CUTOUT)
lutra_gfx_compile_shader(${SHADER_DIR}/ShadowMap.hlsl ps ${SHADER_DIR}/ShadowMapCutout.ps.h ${SHADER_INCLUDES} -D IS_CUTOUT)
lutra_gfx_compile_shader(${SHADER_DIR}/PolygonParticles.hlsl vs ${SHADER_DIR}/PolygonParticlesShadow.vs.h ${SHADER_INCLUDES} -D IS_SHADOW)
lutra_gfx_compile_shader(${SHADER_DIR}/BloomDownsample.hlsl cs ${SHADER_DIR}/BloomDownsample.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/BloomUpsample.hlsl cs ${SHADER_DIR}/BloomUpsample.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/BlurredLight.hlsl cs ${SHADER_DIR}/BlurredLight.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/Culling.hlsl cs ${SHADER_DIR}/Culling.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/EnvironmentDiffuse.hlsl cs ${SHADER_DIR}/EnvironmentDiffuse.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/EnvironmentReflections.hlsl cs ${SHADER_DIR}/EnvironmentReflections.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/InstanceUpdates.hlsl cs ${SHADER_DIR}/InstanceUpdates.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/Skinning.hlsl cs ${SHADER_DIR}/Skinning.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/SkyWeights.hlsl cs ${SHADER_DIR}/SkyWeights.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/WaveSpectrum.hlsl cs ${SHADER_DIR}/WaveSpectrum.cs.h ${SHADER_INCLUDES})
lutra_gfx_compile_shader(${SHADER_DIR}/WaveTransform.hlsl cs ${SHADER_DIR}/WaveTransform.cs.h ${SHADER_INCLUDES})

# Loading of glTF files
if (LUTRA_3D_ENABLE_GLTF)
    add_subdirectory(gltf)
endif()

# Samples
if (LUTRA_3D_BUILD_SAMPLES)
    add_subdirectory(samples)
endif()

# Tests
if (LUTRA_3D_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
