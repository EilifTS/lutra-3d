#include <lutra-3d/Camera.h>
#include <lutra-3d/Renderer.h>
#include <lutra-3d/Scene.h>
#include <lutra-gfx/FrameManager.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/Window.h>
#include <chrono>
#include <cmath>

#include "Shapes.h"

/* Spheres that get rougher to the right, with metals in the row at the back */
static void add_spheres(l3d::Scene& scene)
{
	constexpr int sphere_count = 7;
	constexpr float distance = 2.4f;
	const l3d::MeshHandle sphere = AddSphere(scene);
	for (int i = 0; i < sphere_count; i++)
	{
		const float roughness = static_cast<float>(i) / (sphere_count - 1);
		const float x = distance * (static_cast<float>(i) - 0.5f * (sphere_count - 1));

		const l3d::MaterialHandle plastic = scene.AddMaterial({ .base_color = { 0.7f, 0.05f, 0.04f }, .roughness = roughness });
		const l3d::MaterialHandle gold = scene.AddMaterial({ .base_color = { 1.0f, 0.77f, 0.34f }, .metallic = 1.0f, .roughness = roughness });
		scene.AddInstance({ .mesh = sphere, .material = plastic, .transform = l3d::Transform{ .position = { x, 1.0f, 1.5f } }.ToMatrix() });
		scene.AddInstance({ .mesh = sphere, .material = gold, .transform = l3d::Transform{ .position = { x, 1.0f, -1.5f } }.ToMatrix() });
	}
}

int main()
{
	constexpr u32 window_width = 1280;
	constexpr u32 window_height = 720;
	lgx::Window window(window_width, window_height, "Lutra3D");
	lgx::GraphicsContext graphics_context("Lutra3D", window);
	lgx::FrameManager frame_manager(graphics_context, window_width, window_height);
	l3d::Renderer renderer(graphics_context, window_width, window_height, graphics_context.SwapchainFormat());
	renderer.SetAntialiasing(graphics_context, l3d::Antialiasing::Temporal);

	l3d::Scene scene(graphics_context);
	add_spheres(scene);
	const l3d::MeshHandle cube = AddCube(scene);
	const l3d::MaterialHandle ground_material = scene.AddMaterial({ .base_color = { 0.3f, 0.32f, 0.3f }, .roughness = 0.9f });
	const l3d::MaterialHandle cube_material = scene.AddMaterial({ .base_color = { 0.1f, 0.25f, 0.6f }, .roughness = 0.4f });
	const l3d::Transform ground{ .position = { 0.0f, -0.5f, 0.0f }, .scale = { 14.0f, 0.5f, 8.0f } };
	scene.AddInstance({ .mesh = cube, .material = ground_material, .transform = ground.ToMatrix() });
	scene.AddLight(l3d::SpotLight{ .position = { -9.0f, 6.0f, 5.0f }, .direction = { 0.3f, -1.0f, -0.4f }, .intensity = { 20.0f, 60.0f, 120.0f }, .range = 15.0f, .casts_shadows = true });
	const l3d::LightHandle circling_light = scene.AddLight(l3d::PointLight{});
	const l3d::InstanceHandle spinning_cube = scene.AddInstance({ .mesh = cube, .material = cube_material });

	const auto start = std::chrono::steady_clock::now();
	while (window.IsOpen())
	{
		window.RetrieveEvents();
		if (!frame_manager.StartFrame(graphics_context))
		{
			continue;
		}

		const u32 width = frame_manager.FrameWidth();
		const u32 height = frame_manager.FrameHeight();
		if (width != renderer.Width() || height != renderer.Height())
		{
			renderer.Resize(graphics_context, width, height);
		}

		const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
		const l3d::Transform cube_transform{ .position = { 0.0f, 3.8f, 0.0f }, .rotation = lma::quat::RotationY(seconds) * lma::quat::RotationX(0.6f) };
		scene.SetTransform(spinning_cube, cube_transform.ToMatrix());

		const lma::vec3 light_position{ 7.0f * std::cos(seconds), 1.0f, 3.5f * std::sin(seconds) };
		scene.SetLight(circling_light, l3d::PointLight{ .position = light_position, .intensity = { 12.0f, 5.0f, 1.0f }, .range = 8.0f, .casts_shadows = true });

		l3d::Camera camera{ .position = { 5.0f * std::sin(0.2f * seconds), 5.5f, 14.0f }, .vertical_field_of_view = lma::Angle::FromDegrees(45.0f), .bloom = 0.05f };
		camera.LookAt({ 0.0f, 1.2f, 0.0f });

		lgx::CommandBuffer& cmd_buf = frame_manager.GetCurrentCommandBuffer();
		scene.UploadChanges(graphics_context, cmd_buf);
		renderer.Render(cmd_buf, scene, camera, frame_manager.GetCurrentTetureView());

		frame_manager.EndFrame(graphics_context);
	}

	graphics_context.WaitIdle();

	return 0;
}
