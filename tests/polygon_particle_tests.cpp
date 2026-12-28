#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

namespace
{
	const Pixel black{ 0, 0, 0, 255 };
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const l3d::Lighting no_light{ .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({}) };

	l3d::MeshHandle add_tetrahedron(l3d::Scene& scene)
	{
		const lma::vec3 any_normal{ 0.0f, 1.0f, 0.0f };
		const std::array<l3d::Vertex, 4> vertices = { { { { 1.0f, 1.0f, 1.0f }, any_normal }, { { -1.0f, -1.0f, 1.0f }, any_normal }, { { -1.0f, 1.0f, -1.0f }, any_normal }, { { 1.0f, -1.0f, -1.0f }, any_normal } } };
		const std::array<u32, 12> indices = { 0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3 };
		return scene.AddMesh(vertices, indices);
	}

	/* What the particle is said to look like */
	void add_as_instance(l3d::Scene& scene, const l3d::PolygonParticle& particle)
	{
		const l3d::Transform transform{ .position = particle.position, .rotation = particle.rotation, .scale = white * particle.size };
		const l3d::MaterialHandle material = scene.AddMaterial({ .base_color = particle.color, .roughness = 1.0f, .flat_shading = true, .emissive = particle.emissive, .double_sided = true });
		scene.AddInstance({ .mesh = particle.mesh, .material = material, .transform = transform.ToMatrix() });
	}

	int GetLargestDifference(const RenderedImage& a, const RenderedImage& b)
	{
		int largest_difference = 0;
		for (size_t i = 0; i < a.pixels.size(); i++)
		{
			largest_difference = std::max({ largest_difference, std::abs(a.pixels[i].r - b.pixels[i].r), std::abs(a.pixels[i].g - b.pixels[i].g), std::abs(a.pixels[i].b - b.pixels[i].b) });
		}
		return largest_difference;
	}

	/* A wall in the light of the sky, the sun and a lamp, which all come from behind the camera */
	struct LitWallTest : SceneTest
	{
		LitWallTest()
		{
			scene.lighting = { .sun = { .direction = { 0.3f, -0.5f, -1.0f }, .illuminance = white, .shadow_distance = 20.0f }, .sky = { .zenith = { 0.1f, 0.2f, 0.5f }, .horizon = { 0.3f, 0.3f, 0.3f }, .ground = { 0.2f, 0.1f, 0.0f } } };
			scene.AddLight(l3d::PointLight{ .position = { -2.0f, 1.0f, 1.0f }, .intensity = { 8.0f, 4.0f, 2.0f }, .range = 20.0f, .casts_shadows = true });
			scene.AddInstance({ .mesh = AddSquare(scene), .material = scene.AddMaterial({}), .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -5.0f }, .scale = white * 10.0f }.ToMatrix() });
		}
	};
}

TEST(PolygonParticles, OfSeveralMeshes_LookLikeInstances)
{
	LitWallTest test{};
	const l3d::MeshHandle tetrahedron = add_tetrahedron(test.scene);
	const l3d::MeshHandle square = AddSquare(test.scene);
	const std::array<l3d::PolygonParticle, 5> particles = { {
		{ .mesh = square, .position = { -1.5f, 1.0f, -3.0f }, .size = 0.4f, .rotation = lma::quat::RotationZ(0.5f), .color = { 0.8f, 0.2f, 0.1f } },
		{ .mesh = tetrahedron, .position = { 1.2f, 1.0f, -3.0f }, .size = 0.5f, .rotation = lma::quat::FromYawPitchRoll(0.4f, 1.3f, 2.0f), .color = { 0.1f, 0.7f, 0.3f } },
		{ .mesh = square, .position = { 0.0f, -1.0f, -2.5f }, .size = 0.3f, .rotation = lma::quat::RotationY(2.5f), .color = { 0.2f, 0.3f, 0.9f } },
		{ .mesh = tetrahedron, .position = { -1.0f, -1.0f, -3.5f }, .size = 0.6f, .emissive = { 0.3f, 0.2f, 0.0f } },
		{ .mesh = tetrahedron, .position = { 0.0f, 3.0f, 0.5f }, .size = 0.5f },
	} };
	const RenderedImage empty_wall = test.Render();

	test.scene.SetPolygonParticles(particles);
	const RenderedImage image = test.Render();
	test.scene.SetPolygonParticles({});
	const RenderedImage image_without = test.Render();
	for (const l3d::PolygonParticle& particle : particles)
	{
		add_as_instance(test.scene, particle);
	}

	EXPECT_LE(GetLargestDifference(image, test.Render()), 1);
	EXPECT_GT(GetLargestDifference(image, empty_wall), 50);
	EXPECT_EQ(image_without.pixels, empty_wall.pixels);
}

TEST(PolygonParticles, WithARotationOfAnyLength_AreTurnedTheSameWay)
{
	LitWallTest test{};
	const lma::quat rotation = lma::quat::FromYawPitchRoll(0.4f, 1.3f, 2.0f);
	l3d::PolygonParticle particle{ .mesh = add_tetrahedron(test.scene), .position = { 0.0f, 0.0f, -3.0f }, .rotation = rotation };
	test.scene.SetPolygonParticles({ &particle, 1 });
	const RenderedImage image = test.Render();

	particle.rotation = lma::quat(rotation.ToVector() * 3.0f);
	test.scene.SetPolygonParticles({ &particle, 1 });

	EXPECT_LE(GetLargestDifference(test.Render(), image), 1);
}

TEST(PolygonParticles, OfMoreThanFitInTheFirstBuffer_DrawsEach)
{
	SceneTest test{};
	test.scene.lighting = no_light;
	const l3d::MeshHandle square = AddSquare(test.scene);
	const l3d::PolygonParticle in_the_middle{ .mesh = square, .position = { 0.0f, 0.0f, -2.0f }, .size = 0.2f, .emissive = { 0.4f, 0.0f, 0.0f } };
	const l3d::PolygonParticle behind_the_camera{ .mesh = square, .position = { 0.0f, 0.0f, 2.0f } };
	test.scene.SetPolygonParticles({ &in_the_middle, 1 });
	test.Render();

	constexpr size_t particle_count = 5000;
	std::vector<l3d::PolygonParticle> particles(particle_count, behind_the_camera);
	particles.front() = in_the_middle;
	particles.back() = in_the_middle;
	particles.back().position = { 1.0f, 0.0f, -2.0f };
	test.scene.SetPolygonParticles(particles);
	const RenderedImage image = test.Render();

	const Pixel glowing = test.RenderSky({ 0.4f, 0.0f, 0.0f });
	ExpectNear(image.Middle(), glowing, 1);
	ExpectNear(image.At(0.5f, 0.0f), glowing, 1);
	EXPECT_EQ(image.At(0.25f, 0.0f), black);
}

TEST(PolygonParticles, WithMotion_AreAsSmoothAsMovingInstances)
{
	const lma::vec3 start{ -1.0f, 0.3f, -3.0f };
	const lma::vec3 motion{ 0.11f, 0.04f, 0.02f };
	constexpr int image_count = 12;

	SceneTest particle_test{};
	particle_test.scene.lighting = no_light;
	particle_test.renderer.SetAntialiasing(particle_test.ctx, l3d::Antialiasing::Temporal);
	l3d::PolygonParticle particle{ .mesh = AddSquare(particle_test.scene), .position = start, .size = 0.5f, .rotation = lma::quat::RotationZ(0.3f), .emissive = white * 0.5f, .motion = motion };

	SceneTest instance_test{};
	instance_test.scene.lighting = no_light;
	instance_test.renderer.SetAntialiasing(instance_test.ctx, l3d::Antialiasing::Temporal);
	const l3d::MaterialHandle material = instance_test.scene.AddMaterial({ .base_color = {}, .emissive = particle.emissive });
	l3d::Transform transform{ .position = start, .rotation = particle.rotation, .scale = white * particle.size };
	const l3d::InstanceHandle instance = instance_test.scene.AddInstance({ .mesh = AddSquare(instance_test.scene), .material = material, .transform = transform.ToMatrix() });

	RenderedImage particle_image{};
	RenderedImage instance_image{};
	for (int i = 0; i < image_count; i++)
	{
		particle.position += motion;
		particle_test.scene.SetPolygonParticles({ &particle, 1 });
		particle_image = particle_test.Render();

		transform.position += motion;
		instance_test.scene.SetTransform(instance, transform.ToMatrix());
		instance_image = instance_test.Render();
	}

	EXPECT_LE(GetLargestDifference(particle_image, instance_image), 2);
}

TEST(PolygonParticlesDeathTest, RemoveMesh_ThatTheyUse_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const l3d::MeshHandle mesh = AddSquare(test.scene);
	const l3d::MeshHandle removed_mesh = AddSquare(test.scene);
	test.scene.RemoveMesh(removed_mesh);
	test.scene.SetPolygonParticles(std::array{ l3d::PolygonParticle{ .mesh = mesh } });
	const std::array particles_with_removed_mesh = { l3d::PolygonParticle{ .mesh = removed_mesh } };

	EXPECT_DEATH(test.scene.RemoveMesh(mesh), "still used by 1 polygon particles");
	EXPECT_DEATH(test.scene.SetPolygonParticles(particles_with_removed_mesh), "The mesh is not in the scene");
}

TEST(PolygonParticles, RemoveMesh_AfterTheyAreGone_IsAllowed)
{
	SceneWithoutRenderer test{};
	const l3d::MeshHandle mesh = AddSquare(test.scene);
	test.scene.SetPolygonParticles(std::array{ l3d::PolygonParticle{ .mesh = mesh } });

	test.scene.SetPolygonParticles({});
	test.scene.RemoveMesh(mesh);

	EXPECT_FALSE(test.scene.Contains(mesh));
}

TEST(PolygonParticlesDeathTest, SetPolygonParticles_WithANegativeSize_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const std::array particles = { l3d::PolygonParticle{ .mesh = AddSquare(test.scene), .size = -1.0f } };

	EXPECT_DEATH(test.scene.SetPolygonParticles(particles), "The size of a polygon particle is negative");
}
