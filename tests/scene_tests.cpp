#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };

	/* A black sky that leaves only what the sun shines on, from behind the camera */
	const l3d::Lighting only_sun{ .sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = { 1.0f, 1.0f, 1.0f } }, .sky = l3d::Sky::Uniform({}) };

	lma::mat4 At(const lma::vec3& position)
	{
		return l3d::Transform{ .position = position }.ToMatrix();
	}
}

TEST(Scene, SetTransform_MovesTheInstance)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto instance = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}), .transform = At({ -2.0f, 0.0f, -4.0f }) });
	const RenderedImage before = test.Render();

	test.scene.SetTransform(instance, At({ 2.0f, 0.0f, -4.0f }));
	const RenderedImage after = test.Render();

	EXPECT_NE(before.At(-0.5f, 0.0f), black);
	EXPECT_EQ(before.At(0.5f, 0.0f), black);
	EXPECT_EQ(after.At(-0.5f, 0.0f), black);
	EXPECT_NE(after.At(0.5f, 0.0f), black);
}

TEST(Scene, SetTransform_OfEveryOtherInstance_LeavesThoseBetweenThem)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto mesh = AddSquare(test.scene);
	const auto material = test.scene.AddMaterial({});
	const auto left = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ 1000.0f, 0.0f, -8.0f }) });
	test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ 0.0f, 0.0f, -8.0f }) });
	const auto right = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ 1000.0f, 0.0f, -8.0f }) });
	test.Render();

	test.scene.SetTransform(right, At({ 4.0f, 0.0f, -8.0f }));
	test.scene.SetTransform(left, At({ -4.0f, 0.0f, -8.0f }));
	const RenderedImage image = test.Render();

	EXPECT_NE(image.At(-0.5f, 0.0f), black);
	EXPECT_EQ(image.At(-0.25f, 0.0f), black);
	EXPECT_NE(image.Middle(), black);
	EXPECT_EQ(image.At(0.25f, 0.0f), black);
	EXPECT_NE(image.At(0.5f, 0.0f), black);
}

TEST(Scene, SetTransforms_IsTheSameAsSettingEach)
{
	SceneTest test{};
	SceneTest expected{};
	for (SceneTest* const scene_test : { &test, &expected })
	{
		scene_test->scene.lighting = only_sun;
	}
	const std::vector<lma::mat4> transforms = { At({ -2.0f, 0.0f, -4.0f }), At({ 2.0f, 1.0f, -4.0f }) };
	const auto left = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}) });
	const auto right = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({ .base_color = { 1.0f, 0.0f, 0.0f } }) });
	const auto expected_left = expected.scene.AddInstance({ .mesh = AddSquare(expected.scene), .material = expected.scene.AddMaterial({}) });
	const auto expected_right = expected.scene.AddInstance({ .mesh = AddSquare(expected.scene), .material = expected.scene.AddMaterial({ .base_color = { 1.0f, 0.0f, 0.0f } }) });

	test.scene.SetTransforms(std::vector{ left, right }, transforms);
	expected.scene.SetTransform(expected_left, transforms[0]);
	expected.scene.SetTransform(expected_right, transforms[1]);

	const RenderedImage image = test.Render();
	EXPECT_NE(image.At(-0.5f, 0.0f), black);
	EXPECT_EQ(image.pixels, expected.Render().pixels);
}

TEST(Scene, AddInstances_GivesTheHandlesInTheSameOrder)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto mesh = AddSquare(test.scene);
	const auto material = test.scene.AddMaterial({});
	const std::vector<l3d::Instance> instances = {
		{ .mesh = mesh, .material = material, .transform = At({ -2.0f, 0.0f, -4.0f }) },
		{ .mesh = mesh, .material = material, .transform = At({ 2.0f, 0.0f, -4.0f }) },
	};

	const std::vector<l3d::InstanceHandle> handles = test.scene.AddInstances(instances);
	const RenderedImage image = test.Render();
	ASSERT_EQ(handles.size(), 2u);
	test.scene.RemoveInstance(handles[0]);
	const RenderedImage image_after_removal = test.Render();

	EXPECT_NE(image.At(-0.5f, 0.0f), black);
	EXPECT_NE(image.At(0.5f, 0.0f), black);
	EXPECT_EQ(image_after_removal.At(-0.5f, 0.0f), black);
	EXPECT_NE(image_after_removal.At(0.5f, 0.0f), black);
}

TEST(Scene, SetMaterial_ChangesEveryInstanceWithIt)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto mesh = AddSquare(test.scene);
	const auto material = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ -2.0f, 0.0f, -4.0f }) });
	test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ 2.0f, 0.0f, -4.0f }) });
	test.Render();

	test.scene.SetMaterial(material, { .base_color = { 1.0f, 0.0f, 0.0f } });
	const RenderedImage image = test.Render();

	EXPECT_GT(image.At(-0.5f, 0.0f).r, 2 * image.At(-0.5f, 0.0f).g);
	EXPECT_GT(image.At(0.5f, 0.0f).r, 2 * image.At(0.5f, 0.0f).g);
}

TEST(Scene, RemoveInstance_LeavesTheOthers)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto mesh = AddSquare(test.scene);
	const auto material = test.scene.AddMaterial({});
	const auto removed = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ -2.0f, 0.0f, -4.0f }) });
	const auto kept = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = At({ 2.0f, 0.0f, -4.0f }) });
	test.Render();

	test.scene.RemoveInstance(removed);
	const RenderedImage image = test.Render();

	EXPECT_FALSE(test.scene.Contains(removed));
	EXPECT_TRUE(test.scene.Contains(kept));
	EXPECT_EQ(image.At(-0.5f, 0.0f), black);
	EXPECT_NE(image.At(0.5f, 0.0f), black);
}

TEST(Scene, RemoveLastInstance_LeavesTheSky)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto instance = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}), .transform = At({ 0.0f, 0.0f, -2.0f }) });
	test.Render();

	test.scene.RemoveInstance(instance);

	EXPECT_EQ(test.Render().Middle(), black);
}

TEST(Scene, AddedAfterRemoval_DoesNotGetTheRemovedHandle)
{
	SceneWithoutRenderer test{};
	const auto removed = test.scene.AddMaterial({});
	test.scene.RemoveMaterial(removed);

	const auto added = test.scene.AddMaterial({});

	EXPECT_NE(added, removed);
	EXPECT_FALSE(test.scene.Contains(removed));
	EXPECT_TRUE(test.scene.Contains(added));
}

TEST(Scene, AddMesh_InThePlaceOfARemovedOne_DrawsTheAddedMesh)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto material = test.scene.AddMaterial({});
	const auto kept = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = At({ 2.0f, 0.0f, -4.0f }) });
	const auto removed_mesh = AddSquare(test.scene);
	const auto removed_instance = test.scene.AddInstance({ .mesh = removed_mesh, .material = material, .transform = At({ -2.0f, 0.0f, -4.0f }) });
	test.Render();
	test.scene.RemoveInstance(removed_instance);
	test.scene.RemoveMesh(removed_mesh);

	/* Fits in what the square leaves behind */
	const lma::vec3 normal{ 0.0f, 0.0f, 1.0f };
	const std::array<l3d::Vertex, 3> lower_left_triangle = { { { { -1.0f, -1.0f, 0.0f }, normal }, { { 1.0f, -1.0f, 0.0f }, normal }, { { -1.0f, 1.0f, 0.0f }, normal } } };
	const std::array<u32, 3> indices = { 0, 1, 2 };
	test.scene.AddInstance({ .mesh = test.scene.AddMesh(lower_left_triangle, indices), .material = material, .transform = At({ 0.0f, 0.0f, -2.0f }) });
	const RenderedImage image = test.Render();

	EXPECT_TRUE(test.scene.Contains(kept));
	EXPECT_NE(image.At(-0.2f, -0.2f), black);
	EXPECT_EQ(image.At(0.2f, 0.3f), black);
	EXPECT_NE(image.At(0.6f, 0.0f), black);
}

TEST(Scene, RemoveMesh_BeforeItWasUploaded_DoesNotOverwriteTheNextOne)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const std::array<l3d::Vertex, 4> hidden_vertices{};
	const std::array<u32, 6> hidden_indices{};
	test.scene.RemoveMesh(test.scene.AddMesh(hidden_vertices, hidden_indices));

	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}), .transform = At({ 0.0f, 0.0f, -2.0f }) });

	EXPECT_NE(test.Render().Middle(), black);
}

TEST(Scene, GrowingBeyondTheInitialBuffers_KeepsWhatWasThere)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto material = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = At({ -2.0f, 0.0f, -4.0f }) });
	test.Render();

	/* Each is more than what fits in the first buffers of a scene */
	constexpr u32 instance_count = 5000;
	constexpr u32 vertex_count = 100000;
	constexpr u32 index_count = 300000;
	const std::vector<l3d::Vertex> vertices(vertex_count, { .normal = { 0.0f, 0.0f, 1.0f } });
	const std::vector<u32> indices(index_count);
	test.scene.AddMesh(vertices, indices);
	const auto last_mesh = AddSquare(test.scene);
	for (u32 i = 0; i < instance_count; i++)
	{
		const auto own_material = test.scene.AddMaterial({});
		const bool is_last = i + 1 == instance_count;
		test.scene.AddInstance({ .mesh = last_mesh, .material = own_material, .transform = At({ is_last ? 2.0f : 1000.0f, 0.0f, -4.0f }) });
	}
	const RenderedImage image = test.Render();
	const RenderedImage image_after_growing = test.Render();

	EXPECT_NE(image.At(-0.5f, 0.0f), black);
	EXPECT_NE(image.At(0.5f, 0.0f), black);
	EXPECT_EQ(image.Middle(), black);
	EXPECT_EQ(image_after_growing.pixels, image.pixels);
}

TEST(SceneDeathTest, UsingARemovedHandle_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const auto instance = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}) });
	test.scene.RemoveInstance(instance);

	EXPECT_DEATH(test.scene.SetTransform(instance, At({})), "The instance is not in the scene");
	EXPECT_DEATH(test.scene.RemoveInstance(instance), "The instance is not in the scene");
}

TEST(SceneDeathTest, SetTransforms_WithTooFewTransforms_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const l3d::Instance instance{ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}) };
	const std::vector<l3d::InstanceHandle> handles = test.scene.AddInstances(std::vector{ instance, instance });

	EXPECT_DEATH(test.scene.SetTransforms(handles, std::vector{ At({}) }), "There are 1 transforms for 2 instances");
}

TEST(SceneDeathTest, AddInstance_WithoutAMesh_StopsTheProgram)
{
	SceneWithoutRenderer test{};

	EXPECT_DEATH(test.scene.AddInstance({ .material = test.scene.AddMaterial({}) }), "The mesh is not in the scene");
}

TEST(SceneDeathTest, RemovingWhatAnInstanceUses_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const auto mesh = AddSquare(test.scene);
	const auto material = test.scene.AddMaterial({});
	test.scene.AddInstance({ .mesh = mesh, .material = material });

	EXPECT_DEATH(test.scene.RemoveMesh(mesh), "The mesh can not be removed, it is still used by 1 instances");
	EXPECT_DEATH(test.scene.RemoveMaterial(material), "The material can not be removed, it is still used by 1 instances");
}

TEST(SceneDeathTest, AddMesh_WithWrongIndices_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const std::vector<l3d::Vertex> vertices(3, l3d::Vertex{ .normal = { 0.0f, 0.0f, 1.0f } });

	EXPECT_DEATH(test.scene.AddMesh(vertices, {}), "The indices of a mesh do not make up triangles");
	EXPECT_DEATH(test.scene.AddMesh(vertices, std::vector<u32>{ 0, 1, 2, 0 }), "The indices of a mesh do not make up triangles");
	EXPECT_DEATH(test.scene.AddMesh(vertices, std::vector<u32>{ 0, 1, 3 }), "A mesh has an index without a vertex");
}
