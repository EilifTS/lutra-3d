#include <lutra-3d/Camera.h>
#include <lutra-3d/Renderer.h>
#include <lutra-3d/Scene.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/RenderTarget.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Shapes.h"

/* Rows of spheres on an island, where every third one is glass */
static void add_island(l3d::Scene& scene)
{
	const l3d::MeshHandle cube = AddCube(scene);
	const l3d::MaterialHandle ground = scene.AddMaterial({ .base_color = { 0.3f, 0.32f, 0.3f }, .roughness = 0.9f });
	scene.AddInstance({ .mesh = cube, .material = ground, .transform = l3d::Transform{ .position = { 0.0f, -0.5f, 0.0f }, .scale = { 14.0f, 0.5f, 8.0f } }.ToMatrix() });

	const l3d::MeshHandle sphere = AddSphere(scene);
	const l3d::MaterialHandle gold = scene.AddMaterial({ .base_color = { 1.0f, 0.77f, 0.34f }, .metallic = 1.0f, .roughness = 0.3f });
	const l3d::MaterialHandle glass = scene.AddMaterial({ .base_color = { 0.6f, 0.8f, 0.9f }, .roughness = 0.1f, .transparency = l3d::Transparency::Glass, .opacity = 0.2f });
	constexpr int row_count = 6;
	constexpr int column_count = 11;
	for (int row = 0; row < row_count; row++)
	{
		for (int column = 0; column < column_count; column++)
		{
			const bool is_glass = (row + column) % 3 == 0;
			const l3d::Transform transform{ .position = { 2.4f * (column - 0.5f * (column_count - 1)), 1.0f, 2.4f * (row - 0.5f * (row_count - 1)) } };
			scene.AddInstance({ .mesh = sphere, .material = is_glass ? glass : gold, .transform = transform.ToMatrix() });
		}
	}
}

static std::vector<l3d::Particle> create_smoke()
{
	constexpr int particle_count = 1000;
	std::vector<l3d::Particle> particles{};
	for (int i = 0; i < particle_count; i++)
	{
		const float height = 4.0f * static_cast<float>(i) / particle_count;
		const float angle = 2.4f * static_cast<float>(i);
		particles.push_back({ .position = { height * std::cos(angle), 1.0f + height, height * std::sin(angle) }, .size = 0.5f, .opacity = 0.1f });
	}
	return particles;
}

static std::vector<l3d::PolygonParticle> create_debris(l3d::MeshHandle mesh)
{
	constexpr int particle_count = 1000;
	std::vector<l3d::PolygonParticle> particles{};
	for (int i = 0; i < particle_count; i++)
	{
		const float distance = 10.0f * static_cast<float>(i) / particle_count;
		const float angle = 2.4f * static_cast<float>(i);
		particles.push_back({ .mesh = mesh, .position = { distance * std::cos(angle), 2.5f + std::sin(5.0f * angle), distance * std::sin(angle) }, .size = 0.05f, .rotation = lma::quat::RotationX(angle), .color = { 0.5f, 0.3f, 0.2f } });
	}
	return particles;
}

struct MedianTime
{
	std::string name{};
	std::vector<double> milliseconds{};

	double Median()
	{
		const auto middle = milliseconds.begin() + milliseconds.size() / 2;
		std::ranges::nth_element(milliseconds, middle);
		return *middle;
	}
};

static void add_times(std::vector<MedianTime>& medians, const std::vector<lgx::GpuTime>& times)
{
	for (const lgx::GpuTime& time : times)
	{
		auto median = std::ranges::find(medians, time.name, &MedianTime::name);
		if (median == medians.end())
		{
			median = medians.insert(medians.end(), { .name = time.name });
		}
		median->milliseconds.push_back(time.milliseconds);
	}
}

/* Draws the same scene many times without a window, and prints how long the GPU took for each part */
int main(int argument_count, char** arguments)
{
	if (argument_count != 1 && argument_count != 3)
	{
		std::fprintf(stderr, "Usage: gpu-times [width] [height]\n");
		return 1;
	}
	const u32 width = argument_count == 3 ? static_cast<u32>(std::strtoul(arguments[1], nullptr, 10)) : 1920;
	const u32 height = argument_count == 3 ? static_cast<u32>(std::strtoul(arguments[2], nullptr, 10)) : 1080;
	if (width == 0 || height == 0)
	{
		std::fprintf(stderr, "The width and height have to be more than 0\n");
		return 1;
	}

	lgx::GraphicsContext ctx("Lutra3D GPU times");
	lgx::RenderTarget target(ctx, width, height);
	l3d::Renderer renderer(ctx, width, height, target.Format());
	renderer.SetAntialiasing(ctx, l3d::Antialiasing::Temporal);

	l3d::Scene scene(ctx);
	add_island(scene);
	scene.AddLight(l3d::SpotLight{ .position = { -9.0f, 6.0f, 5.0f }, .direction = { 0.3f, -1.0f, -0.4f }, .intensity = { 20.0f, 60.0f, 120.0f }, .range = 15.0f, .casts_shadows = true });
	scene.AddLight(l3d::PointLight{ .position = { 7.0f, 3.0f, 2.0f }, .intensity = { 12.0f, 5.0f, 1.0f }, .range = 8.0f, .casts_shadows = true });
	scene.water = l3d::Water{ .height = -0.4f };
	scene.fog = l3d::Fog{};
	const std::vector<l3d::Particle> smoke = create_smoke();
	const std::vector<l3d::PolygonParticle> debris = create_debris(AddCube(scene));

	l3d::Camera camera{ .position = { 0.0f, 5.5f, 18.0f }, .vertical_field_of_view = lma::Angle::FromDegrees(45.0f), .bloom = 0.05f };
	camera.LookAt({ 0.0f, 1.2f, 0.0f });

	/* The first images are not counted, since a GPU that had nothing to do is slower at first */
	constexpr int uncounted_images = 50;
	constexpr int counted_images = 100;
	std::vector<MedianTime> medians{};
	lgx::CommandBuffer cmd_buf(ctx);
	for (int image = 0; image < uncounted_images + counted_images; image++)
	{
		constexpr double seconds_per_image = 1.0 / 60.0;
		scene.water->time = seconds_per_image * image;
		scene.SetParticles(smoke);
		scene.SetPolygonParticles(debris);

		cmd_buf.Reset();
		scene.UploadChanges(ctx, cmd_buf);
		cmd_buf.Barrier(target, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ColorAttachment);
		renderer.Render(cmd_buf, scene, camera, target.DefaultView());
		cmd_buf.Barrier(target, lgx::ResourceUsage::ColorAttachment, lgx::ResourceUsage::ShaderRead);
		lgx::SubmitAndWait(ctx, cmd_buf);

		if (image >= uncounted_images)
		{
			add_times(medians, cmd_buf.GpuTimes());
		}
	}

	if (medians.empty())
	{
		std::fprintf(stderr, "The GPU can not measure time\n");
		return 1;
	}

	std::printf("GPU times at %u x %u, medians of %d images:\n", width, height, counted_images);
	double sum = 0.0;
	for (MedianTime& median : medians)
	{
		const double milliseconds = median.Median();
		std::printf("%-36s%8.3f ms\n", median.name.c_str(), milliseconds);
		sum += milliseconds;
	}
	std::printf("%-36s%8.3f ms\n", "Sum", sum);
	return 0;
}
