# Lutra3D

## Purpose
Lutra3D is a 3D renderer built on [LutraGFX](https://github.com/EilifTS/lutra-gfx), with
[LutraMath](https://github.com/EilifTS/lutra-math) for vectors and rotations. It uses deferred shading with metallic-roughness
materials.

## CMake support
Lutra3D can be integrated as a static library using cmake. It brings LutraGFX and LutraMath along.

```cmake

include(FetchContent)
FetchContent_Declare(lutra-3d
    GIT_REPOSITORY https://github.com/EilifTS/lutra-3d.git
    GIT_TAG <Some tag>
    GIT_SHALLOW ON
    EXCLUDE_FROM_ALL
    SYSTEM)
FetchContent_MakeAvailable(lutra-3d)
target_link_libraries(<Your target> lutra-3d)

```

The tests and samples are only built by default when Lutra3D is the main project.

If your project also uses LutraGFX directly, declare it with `FetchContent_Declare(lutra-gfx ...)` before Lutra3D is made
available. There is then only one LutraGFX, in the version that you chose. The same goes for LutraMath.

## Rendering a scene
A `Scene` holds meshes and materials, and instances that put them somewhere. A `Renderer` draws it from a `Camera`:

```cpp
l3d::Scene scene(graphics_context);
const l3d::MeshHandle mesh = scene.AddMesh(vertices, indices);
const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = { 0.7f, 0.05f, 0.04f }, .roughness = 0.4f });
const l3d::InstanceHandle instance = scene.AddInstance({ .mesh = mesh, .material = material });

l3d::Renderer renderer(graphics_context, width, height, graphics_context.SwapchainFormat());
l3d::Camera camera{ .position = { 0.0f, 2.0f, 5.0f } };
camera.LookAt({ 0.0f, 0.0f, 0.0f });
```

Then for every frame:

```cpp
scene.SetTransform(instance, l3d::Transform{ .position = position }.ToMatrix());
scene.UploadChanges(graphics_context, cmd_buf);
renderer.Render(cmd_buf, scene, camera, frame_manager.GetCurrentTetureView());
```

Materials can have textures, which are added to the scene first:

```cpp
lgx::Image image;
if (image.Load("bricks.jpg"))
{
    const l3d::TextureHandle texture = scene.AddTexture(image, l3d::TextureContent::Color);
    scene.SetMaterial(material, { .base_color_texture = texture });
}
```

The content is `Values` for textures that are not colors, such as normals and roughness.

The axes are those of glTF: right-handed with y up, and a camera that is not rotated looks along negative z. The front of a
triangle is where its vertices go counterclockwise.

`samples/sample1.cpp` is a complete program.

## Building
```
cmake -B build
cmake --build build
ctest --test-dir build
```

To work on LutraGFX at the same time, configure with `-DFETCHCONTENT_SOURCE_DIR_LUTRA-GFX=<path to lutra-gfx>`, which
uses your local copy instead of downloading it.

## Compiling the shaders
The compiled shaders are committed as headers, so you only need DXC to change them. If it is not in the path or the Vulkan
SDK, configure with `-DLUTRA_GFX_DXC=<path to dxc>`. Then compile all of them with:

```
cmake --build build --target compile-shaders
```
