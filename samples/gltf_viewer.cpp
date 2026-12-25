#include <lutra-3d/Camera.h>
#include <lutra-3d/Renderer.h>
#include <lutra-3d/Scene.h>
#include <lutra-3d-gltf/Gltf.h>
#include <lutra-gfx/FrameManager.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/HdrImage.h>
#include <lutra-gfx/Window.h>
#include <chrono>
#include <cmath>
#include <iostream>
#include <utility>

/* Shows a glTF file, with a camera that goes around it. An image of the surroundings replaces the sun and the sky. */
int main(int argument_count, char** arguments)
{
	const bool has_environment = argument_count == 3;
	if (argument_count != 2 && !has_environment)
	{
		std::cerr << "Usage: gltf-viewer <path to a .gltf or .glb file> [path to an .hdr file]" << std::endl;
		return 1;
	}

	constexpr u32 window_width = 1280;
	constexpr u32 window_height = 720;
	lgx::Window window(window_width, window_height, "Lutra3D glTF viewer");
	lgx::GraphicsContext graphics_context("Lutra3D glTF viewer", window);
	lgx::FrameManager frame_manager(graphics_context, window_width, window_height);
	l3d::Renderer renderer(graphics_context, window_width, window_height, graphics_context.SwapchainFormat());
	renderer.SetAntialiasing(graphics_context, l3d::Antialiasing::Temporal);
	l3d::Scene scene(graphics_context);

	const l3d::GltfResult result = l3d::LoadGltf(scene, arguments[1]);
	for (const std::string& warning : result.warnings)
	{
		std::cerr << "Warning: " << warning << std::endl;
	}
	if (!result.model)
	{
		std::cerr << result.error << std::endl;
		return 1;
	}
	const l3d::Model& model = *result.model;
	l3d::AddInstances(scene, model, l3d::Transform{}.ToMatrix());

	if (has_environment)
	{
		lgx::HdrImage image;
		if (!image.Load(arguments[2]))
		{
			std::cerr << "Could not load " << arguments[2] << std::endl;
			return 1;
		}
		scene.lighting.sun.illuminance = {};
		scene.lighting.sky.environment = scene.AddEnvironment(std::move(image));
	}

	const lma::vec3 middle = (model.lower_corner + model.upper_corner) * 0.5f;
	const lma::vec3 half_size = (model.upper_corner - model.lower_corner) * 0.5f;
	const float radius = std::sqrt(lma::vec3::Dot(half_size, half_size));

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

		const float angle = 0.3f * std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
		const lma::vec3 to_camera = lma::vec3{ std::sin(angle), 0.3f, std::cos(angle) }.GetNormalized();
		l3d::Camera camera{
			.position = middle + to_camera * (2.8f * radius),
			.vertical_field_of_view = lma::Angle::FromDegrees(45.0f),
			.near_plane = 0.01f * radius,
		};
		camera.LookAt(middle);

		lgx::CommandBuffer& cmd_buf = frame_manager.GetCurrentCommandBuffer();
		scene.UploadChanges(graphics_context, cmd_buf);
		renderer.Render(cmd_buf, scene, camera, frame_manager.GetCurrentTetureView());

		frame_manager.EndFrame(graphics_context);
	}

	graphics_context.WaitIdle();

	return 0;
}
