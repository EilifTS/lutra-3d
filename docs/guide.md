# Guide to Lutra3D

Every feature with an example. `samples/sample1.cpp` is a complete program.

- [Scenes and rendering](#scenes-and-rendering)
- [Conventions](#conventions)
- [Antialiasing](#antialiasing)
- [Bloom and color grading](#bloom-and-color-grading)
- [Textures](#textures)
- [Flat shading and palettes](#flat-shading-and-palettes)
- [Wind](#wind)
- [Characters and other things with joints](#characters-and-other-things-with-joints)
- [Sun, sky and surroundings](#sun-sky-and-surroundings)
- [Ambient occlusion](#ambient-occlusion)
- [Reflections](#reflections)
- [Lamps](#lamps)
- [Fog](#fog)
- [Transparency](#transparency)
- [Particles](#particles)
- [Lines](#lines)
- [Water](#water)
- [Loading glTF files](#loading-gltf-files)
- [How long it takes on the GPU](#how-long-it-takes-on-the-gpu)

## Scenes and rendering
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

Both create all of their pipelines at once, so that no effect makes a game stutter when it is first used. Programs that only
render a few images, such as tests, start faster with `l3d::PipelineCreation::OnFirstUse` as the last argument of each.

Then for every frame:

```cpp
scene.SetTransform(instance, l3d::Transform{ .position = position }.ToMatrix());
scene.UploadChanges(graphics_context, cmd_buf);
renderer.Render(cmd_buf, scene, camera, frame_manager.GetCurrentTetureView());
```

Programs that keep what they move in arrays can hand over all of it at once, which `AddInstances`, `SetTransforms`,
`SetPoses` and `SetLights` are for:

```cpp
const std::vector<l3d::InstanceHandle> trees = scene.AddInstances(instances);
scene.SetTransforms(trees, transforms);
```

The GPU skips the instances that are outside of what the camera sees, so a scene can be much larger than that.

## Conventions
The axes are those of glTF: right-handed with y up, and a camera that is not rotated looks along negative z. The front of a
triangle is where its vertices go counterclockwise.

## Antialiasing
Edges are jagged unless antialiasing is turned on:

```cpp
renderer.SetAntialiasing(graphics_context, l3d::Antialiasing::Temporal);
```

It blends each image with those before it, so the renderer can then only be used for one scene and camera, and once for
each `UploadChanges`. Without it, one renderer can draw several of them.

## Bloom and color grading
Bright things glow with `camera.bloom`, for which 0.05 is a good start. It spreads a part of all the light, so only what is
much brighter than white glows visibly. Give materials an `emissive` of 5 or more for that.

`camera.color_grading` changes the colors of the whole image, for example to those of a warm evening:

```cpp
camera.color_grading = { .tint = { 1.1f, 1.0f, 0.85f }, .contrast = 1.1f, .saturation = 1.1f };
```

## Textures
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

## Flat shading and palettes
Low-poly models look best when every triangle is flat, which `flat_shading` does. It works out the normals from the triangles,
so they can share vertices, which takes about a third of the memory:

```cpp
const l3d::MaterialHandle material = scene.AddMaterial({ .base_color_texture = palette, .roughness = 0.9f, .flat_shading = true });
```

A palette is a small image with a square for each color. Give all three corners of a triangle the texture coordinates of the
middle of a square, and a whole model can be drawn with one mesh and one material.

## Wind
Trees and grass sway in the wind of the scene if their material has a `sway`, which is how easily they bend:

```cpp
const l3d::MaterialHandle leaves = scene.AddMaterial({ .base_color = { 0.04f, 0.26f, 0.13f }, .flat_shading = true, .sway = 0.01f });
const l3d::MaterialHandle grass = scene.AddMaterial({ .base_color = { 0.3f, 0.5f, 0.05f }, .flat_shading = true, .sway = 0.5f });

scene.wind = { .direction = { 1.0f, 0.3f }, .speed = 5.0f, .time = seconds_since_the_start };
```

They bend more the higher something is above the origin of its instance, which has to be at the foot. So every tree needs an
instance of its own, while a patch of grass can be one. The trunk and the leaves of a tree stay together if they have the same
`sway`. Shadows follow, and gusts move across the scene when the program changes the `time`. The GPU does all of this, so
nothing has to be done for each tree.

## Characters and other things with joints
Meshes can bend with joints, for characters and other things that move by themselves. Each vertex follows up to four joints,
with weights that add up to 1:

```cpp
const std::vector<l3d::JointWeights> joint_weights = { { .joints = { 0, 1 }, .weights = { 0.25f, 0.75f } }, ... };
const l3d::MeshHandle arm = scene.AddMesh(vertices, indices, joint_weights);
const l3d::InstanceHandle instance = scene.AddInstance({ .mesh = arm, .material = material });

scene.SetPose(instance, joint_matrices);
```

The joint matrices take the vertices from where they are in the mesh to where they are in the pose, so an instance without a
pose looks like the mesh. Every instance has a pose of its own, and needs memory on the GPU for its vertices.

`SetPoses` takes the joint matrices of many instances in one array, and where those of each instance start. The parts of a
character that move together can start at the same one:

```cpp
const std::array<l3d::InstanceHandle, 3> instances = { body, clothes, other_character };
const std::array<u32, 3> first_joints = { 0, 0, joint_count };
scene.SetPoses(instances, first_joints, joint_matrices);
```

## Sun, sky and surroundings
The sun and the sky light the scene, and can be changed at any time:

```cpp
scene.lighting.sun = { .direction = { -0.4f, -1.0f, -0.6f }, .illuminance = { 3.0f, 2.8f, 2.5f }, .shadow_distance = 50.0f };
scene.lighting.sky = { .zenith = { 0.3f, 0.4f, 0.7f }, .horizon = { 0.6f, 0.7f, 0.85f }, .ground = { 0.2f, 0.2f, 0.2f } };
```

An image of the surroundings can replace the colors of the sky. It is seen behind the objects and in their reflections, and
lights them:

```cpp
lgx::HdrImage image;
if (image.Load("studio.hdr"))
{
    scene.lighting.sky.environment = scene.AddEnvironment(std::move(image));
    scene.lighting.sky.environment_turn = lma::Angle::FromDegrees(90.0f);
}
```

These are panoramas with every direction in them, which many sites have as `.hdr` files. `environment_brightness` makes them
fit the rest of the light. If there is a sun in the image, it lights the scene without shadows, so turn the light of
`lighting.sun` off or use an image without one. The surroundings are infinitely far away, so this is best outdoors and to
show single objects.

The GPU prepares an image in the `UploadChanges` after it was added. With 2048 x 1024 pixels it takes about 33 MB of memory on
the GPU, and with 4096 x 2048 about 96 MB.

Everything casts shadows up to `shadow_distance` from the camera. They are sharper the shorter it is, and zero turns them
off, which saves time. `l3d::Sky::Uniform` makes a sky with a single color.

## Ambient occlusion
Corners, creases and places where things touch get less light from the sky, which is called ambient occlusion. The sky has
an `occlusion_distance` for how far apart things can be to shade each other like that, which is 0.5 by default. Zero turns
it off, which saves time. It only knows what is in the image, and does not affect the sun and other lights.

Reflections of the sky are hidden in the same way, by what is in the way of them. Neither gets all dark, since what hides
the sky also reflects some light. It is taken to have the same color as the surface itself, so bright surfaces get less
dark in corners than dark ones do.

## Reflections
Smooth surfaces also reflect the other things in the image, up to the `reflection_distance` of the lighting, which is 100 by
default. Zero turns that off, which saves time:

```cpp
scene.lighting.reflection_distance = 0.0f;
```

They can not reflect what is outside of the image, behind something else or facing away from them, and only show the sky
there. Reflections that go back towards the camera fade out, since the image has little of what is in them. Transparent
things, square particles and water are not reflected either, and transparent things only reflect the sky and the lights. The
rougher a surface is, the blurrier its reflections are, and from a `roughness` of 0.5 there are none. Their outlines are only
blurry with temporal antialiasing. The memory for this is about 39 MB on the GPU for an image of 2560 x 1440.

## Lamps
Point lights and spot lights are added to the scene, and can be changed or removed with their handle:

```cpp
const l3d::LightHandle lamp = scene.AddLight(l3d::PointLight{ .position = { 0.0f, 2.0f, 0.0f }, .intensity = { 8.0f, 6.0f, 3.0f }, .range = 12.0f });
scene.AddLight(l3d::SpotLight{ .position = { 4.0f, 5.0f, 0.0f }, .direction = { 0.0f, -1.0f, 0.0f }, .intensity = { 20.0f, 20.0f, 20.0f } });

scene.SetLight(lamp, l3d::PointLight{ .position = { 1.0f, 2.0f, 0.0f } });
```

How long a light takes depends on how much of the view its `range` covers. It lights what is behind other things too, unless
it `casts_shadows`:

```cpp
scene.AddLight(l3d::PointLight{ .position = { 0.0f, 2.0f, 0.0f }, .casts_shadows = true, .shadow_start = 0.1f });
```

What is nearer to the light than `shadow_start` casts no shadows, so that it can be inside of a bulb. Shadows cost much more
than the light itself, since the scene is drawn again for each light that has its range in view: once for a spot light, and
six times for a point light or a spot light with an `outer_angle` above 60 degrees. So use them for the lights where they are
seen the most.

## Fog
A scene can have fog, from a thin haze that shows how far away things are to a mist that lies on the ground:

```cpp
scene.fog = l3d::Fog{ .visibility = 700.0f, .thickness = 60.0f };
scene.fog = l3d::Fog{ .visibility = 45.0f, .height = 1.0f, .thickness = 1.5f };
```

The `visibility` is how far one can see in it. It gets thinner above the `height`, faster the smaller the `thickness` is. Its
light comes from the sky and the sun, with a glow around the sun, so it fits the time of day without other settings. The
`color` makes it darker, as for smoke. The sun shines on things as strongly as without fog, so give it less `illuminance` for
thick fog. Nothing casts shadows in the fog, and lamps do not light it. Setting `scene.fog` to `std::nullopt` removes it.

## Transparency
Materials can let through what is behind them, by an `opacity` from 0 to 1 that is multiplied with the alpha of their base
color texture:

```cpp
const l3d::MaterialHandle window = scene.AddMaterial({ .base_color = { 0.6f, 0.8f, 0.7f }, .roughness = 0.05f, .transparency = l3d::Transparency::Glass, .opacity = 0.2f });
const l3d::MaterialHandle ghost = scene.AddMaterial({ .transparency = l3d::Transparency::Fade, .opacity = 0.5f });
```

The reflections of `Glass` stay as strong whatever its opacity is, while everything fades with `Fade`. Use an `alpha_cutoff`
instead for leaves and fences, which is faster and casts shadows. Transparent things cast none, and have no ambient occlusion.

They are drawn from back to front together with the particles, sorted by how far the middle of each instance is from the
camera. So those that go through each other can look wrong, and so can very large ones, which are best split into several
instances. Each layer is lit for itself by every light in the scene, so many of them on top of each other take
long.

## Particles
Particles make smoke, fire, sparks and rain. The program moves them, and gives the scene all of them again in every frame:

```cpp
const l3d::ParticleLookHandle puff = scene.AddParticleLook({ .texture = puff_texture, .columns = 4, .rows = 4 });

particles.push_back({ .position = smoke_position, .size = 0.8f, .turn = 1.2f, .color = { 0.5f, 0.5f, 0.5f }, .opacity = 0.4f, .frame = 6.5f, .look = puff });
particles.push_back({ .position = spark_position, .size = 0.02f, .stretch = velocity * 0.016f, .opacity = 0.0f, .emissive = { 25.0f, 9.0f, 2.0f } });
scene.SetParticles(particles);
```

They are squares that face the camera, with the shape in the alpha of the texture, or round spots without a look. A texture can
have the frames of an animation in it. The `emissive` light does not depend on the `opacity`, so sparks have none and only
add light, while a flame can turn into smoke. They fade out where they get close to other things, by the `softness` of the look.

The sun, the sky, the lights and the fog light them, with shadows from other things. They cast none themselves, and are not
reflected by the water. A fire needs a point light to light what is around it. Particles that cover much of the image, with many
of them in front of each other, take the longest.

Low-poly scenes can have solid particles instead, which are small meshes such as tetrahedra or leaves:

```cpp
polygon_particles.push_back({ .mesh = tetrahedron, .position = position, .size = 0.1f, .rotation = rotation, .color = { 0.6f, 0.4f, 0.2f }, .motion = velocity * seconds_per_frame });
polygon_particles.push_back({ .mesh = tetrahedron, .position = flame_position, .size = 0.15f, .emissive = { 8.0f, 3.0f, 0.4f } });
scene.SetPolygonParticles(polygon_particles);
```

They are matte with flat triangles, and otherwise lit, shadowed and reflected like instances, which includes casting shadows.
Unlike those they can all be other ones in every frame, and each has a color of its own. They can not be seen through, so
shrink them until they are gone. Temporal antialiasing needs the `motion`, which is how far they moved since the last image.

## Lines
Lines show what is not a part of the scene itself, such as the shapes of a physics engine or the path of a character. Like
particles, the scene gets all of them again in every frame:

```cpp
lines.push_back({ .start = position, .end = position + velocity, .color = { 1.0f, 0.2f, 0.0f } });
scene.SetLines(lines);
```

They are one pixel wide and hidden by what is in front of them. They are drawn last, so the light, the exposure and the color
grading do not change their color.

## Water
A scene can have water, such as a sea or lakes that are all at the same height:

```cpp
scene.water = l3d::Water{ .height = 1.5f, .wind_direction = { 1.0f, 0.0f }, .wind_speed = 5.0f, .wave_height = 0.5f, .wave_length = 25.0f };

scene.water->time = seconds_since_the_start;
```

The `wave_height` and `wave_length` are those of the large waves, and the `wind_speed` decides how high the short ones are,
so there can be a calm swell, small ripples or a rough sea. The waves only move when the program changes the `time`. They
repeat themselves after eight times the `wave_length`, which can be seen from high above.

The water goes to the horizon in every direction, so the ground has to be above it where there is land. How far one can see
through the water, and its color, come from its `absorption` and `scattering`. Both use meters, and so do the speeds of the
wind and the waves.

The water reflects the sky, the sun, the lights and what else is in the image, like smooth surfaces do. It can only be seen
from above, and what is transparent below the surface is hidden by it. Like for transparent things, every light in the scene
is looked at for each pixel of the water. Temporal antialiasing leaves out waves that move, which stay sharp but can have
rough edges where they meet other things. Setting `scene.water` to `std::nullopt` removes it, which saves time.

## Loading glTF files
The library `lutra-3d-gltf` loads `.gltf` and `.glb` files into a scene. Projects that use Lutra3D have to turn it on:

```cmake
set(LUTRA_3D_ENABLE_GLTF ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(lutra-3d)
target_link_libraries(<Your target> lutra-3d-gltf)
```

```cpp
#include <lutra-3d-gltf/Gltf.h>

const l3d::GltfResult result = l3d::LoadGltf(scene, "helmet.gltf");
if (!result.model)
{
    std::cerr << result.error << std::endl;
    return;
}
l3d::AddInstances(scene, *result.model, l3d::Transform{ .position = position }.ToMatrix());
```

To show every triangle flat, whatever normals the file has, use `l3d::LoadGltf(scene, "helmet.gltf", { .flat_shading = true })`.
Low-poly models should be loaded like this too. Their files have most vertices several times, which this merges.

The model has the pose that it has in the file. To move it, the file's `nodes`, `skins` and `animations` are in the model too.
Playing the animations is up to the program, which has to work out the transform from every node to the model, and then
update the instances:

```cpp
const std::vector<l3d::InstanceHandle> instances = l3d::AddInstances(scene, model, model_transform);

for (size_t i = 0; i < instances.size(); i++)
{
    const l3d::ModelPart& part = model.parts[i];
    if (!part.skin)
    {
        scene.SetTransform(instances[i], model_transform * node_transforms[part.node]);
        continue;
    }

    const l3d::ModelSkin& skin = model.skins[*part.skin];
    std::vector<lma::mat4> joint_matrices{};
    for (size_t joint = 0; joint < skin.joints.size(); joint++)
    {
        joint_matrices.push_back(node_transforms[skin.joints[joint]] * skin.inverse_bind_matrices[joint]);
    }
    scene.SetPose(instances[i], joint_matrices);
}
```

A material sways in the [wind](#wind) if it has a custom property called `sway` in the file. In Blender this is one of the
custom properties of the material, which are left out of the file unless *Custom Properties* is on in the exporter.

`l3d::ReadGltfTriangles("cliff.glb")` reads only the triangles, without a scene or a GPU. It is for a physics library, for
example. It also tells which material each triangle has, by name.

Morph targets are among what is not supported yet. `result.warnings` tells what a file has that is not shown
as it should be.

To look at a file, run the sample `gltf-viewer <path to a file>`. With the path to an `.hdr` file after that, it is
shown in those surroundings.

## How long it takes on the GPU
The scene and the renderer time each part of their work with the `GpuTimer` of LutraGFX. Parts with nothing to do, such as water
in a scene without any, are not in the list:

```cpp
for (const lgx::GpuTime& time : frame_manager.GetCurrentCommandBuffer().GpuTimes())
{
    std::cout << time.name << ": " << time.milliseconds << " ms" << std::endl;
}
```

These are the times of some frames ago, since the GPU has not drawn this one yet. The sample `gpu-times` draws a scene with a bit
of everything and prints the time of each part. It needs no window, so it also runs on a server:

```
build/samples/gpu-times 2560 1440
```
