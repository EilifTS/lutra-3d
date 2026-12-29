# Lutra3D
Lutra3D is a 3D renderer for games in C++, made for low-poly worlds. It is built on Vulkan with
[LutraGFX](https://github.com/EilifTS/lutra-gfx), and uses [LutraMath](https://github.com/EilifTS/lutra-math) for vectors and
rotations.

![A cabin in the woods at dusk, with a campfire, smoke and falling leaves](docs/campfire.jpg)

## Features
- **Low-poly looks:** flat shading, solid particles, trees and grass that sway in the wind, color grading
- **Materials:** metallic-roughness textures, cutouts, glass and fading
- **Light:** sun, sky, panoramas, point and spot lights, shadows, ambient occlusion and reflections
- **Surroundings:** water with waves, fog, smoke and sparks
- **Image:** temporal antialiasing, bloom, tone mapping
- **Many things at once:** the GPU skips what is not seen and moves the joints of characters, and everything can be changed in
  bulk
- **glTF files:** models with their materials, skins and animations, in a library of its own

The [guide](docs/guide.md) shows how to use each of them.

## Requirements
- CMake 3.28 and a compiler with C++20
- A GPU and driver with Vulkan 1.3

The tests run on Linux with GCC. It is also built on Windows with Visual Studio 2022 and on macOS, but not tested there.

The interface can still change from one version to the next.

## Adding it to a project
```cmake
include(FetchContent)
FetchContent_Declare(lutra-3d
    GIT_REPOSITORY https://github.com/EilifTS/lutra-3d.git
    GIT_TAG main # Use the hash of a commit to stay on one version
    EXCLUDE_FROM_ALL
    SYSTEM)
FetchContent_MakeAvailable(lutra-3d)
target_link_libraries(<Your target> lutra-3d)
```

This brings LutraGFX and LutraMath along. If your project also uses one of them directly, declare it with
`FetchContent_Declare` before Lutra3D is made available. There is then only one of it, in the version that you chose.

## Example
A `Scene` holds what there is to see, and a `Renderer` draws it from a `Camera`:

```cpp
l3d::Scene scene(graphics_context);
const l3d::MeshHandle mesh = scene.AddMesh(vertices, indices);
const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = { 0.7f, 0.05f, 0.04f }, .flat_shading = true });
const l3d::InstanceHandle instance = scene.AddInstance({ .mesh = mesh, .material = material });

l3d::Renderer renderer(graphics_context, width, height, graphics_context.SwapchainFormat());
l3d::Camera camera{ .position = { 0.0f, 2.0f, 5.0f } };
camera.LookAt({ 0.0f, 0.0f, 0.0f });

/* In every frame */
scene.SetTransform(instance, l3d::Transform{ .position = position }.ToMatrix());
scene.UploadChanges(graphics_context, cmd_buf);
renderer.Render(cmd_buf, scene, camera, frame_manager.GetCurrentTetureView());
```

[`samples/sample1.cpp`](samples/sample1.cpp) is a complete program.

## Building
```
cmake -B build
cmake --build build
ctest --test-dir build
```

The tests and samples are only built by default when Lutra3D is the main project. To work on LutraGFX at the same time,
configure with `-DFETCHCONTENT_SOURCE_DIR_LUTRA-GFX=<path to lutra-gfx>`, which uses your local copy instead of downloading it.

The compiled shaders are committed as headers, so you only need DXC to change them, or `BufferLayouts.h` and
`PushConstants.h`, which both C++ and HLSL include. If it is not in the path or the Vulkan SDK, configure with
`-DLUTRA_GFX_DXC=<path to dxc>`. Then compile all of them with:

```
cmake --build build --target compile-shaders
```

## License
[MIT](LICENSE)
