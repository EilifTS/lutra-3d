#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <string>
#include <vector>

/* The camera of a SceneTest sees as far to each side as something is in front of it */
namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	const l3d::Lighting only_sun{ .sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = { 1.0f, 1.0f, 1.0f }, .shadow_distance = 0.0f }, .sky = l3d::Sky::Uniform({}) };

	/* The number of instances that are drawn of a square with this transform */
	u32 CountDrawnSquares(SceneTest& test, const l3d::Transform& transform)
	{
		test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}), .transform = transform.ToMatrix() });
		test.Render();
		return test.scene.CountDrawnInstances(test.ctx);
	}
}

struct Placement
{
	std::string name{};
	l3d::Transform transform{};

	friend void PrintTo(const Placement& placement, std::ostream* stream) { *stream << placement.name; }
};

static std::string get_name(const testing::TestParamInfo<Placement>& test)
{
	return test.param.name;
}

class CullingOutsideOfTheView : public testing::TestWithParam<Placement>
{
};

TEST_P(CullingOutsideOfTheView, Render_DoesNotDrawTheInstance)
{
	SceneTest test{};

	EXPECT_EQ(CountDrawnSquares(test, GetParam().transform), 0u);
}

/* The square goes one unit to each side of its position */
INSTANTIATE_TEST_SUITE_P(, CullingOutsideOfTheView, testing::Values(
	Placement{ "Left", { .position = { -11.1f, 0.0f, -10.0f } } },
	Placement{ "Right", { .position = { 11.1f, 0.0f, -10.0f } } },
	Placement{ "Above", { .position = { 0.0f, 11.1f, -10.0f } } },
	Placement{ "Below", { .position = { 0.0f, -11.1f, -10.0f } } },
	Placement{ "Behind", { .position = { 0.0f, 0.0f, 10.0f } } },
	Placement{ "NearerThanTheNearPlane", { .position = { 0.0f, 0.0f, -0.001f }, .scale = { 0.0001f, 0.0001f, 1.0f } } },
	Placement{ "ThinAndTurnedAway", { .position = { 12.0f, 0.0f, -10.0f }, .scale = { 0.1f, 5.0f, 1.0f } } }),
	get_name);

class CullingPartlyInsideOfTheView : public testing::TestWithParam<Placement>
{
};

TEST_P(CullingPartlyInsideOfTheView, Render_DrawsTheInstance)
{
	SceneTest test{};

	EXPECT_EQ(CountDrawnSquares(test, GetParam().transform), 1u);
}

INSTANTIATE_TEST_SUITE_P(, CullingPartlyInsideOfTheView, testing::Values(
	Placement{ "Left", { .position = { -10.9f, 0.0f, -10.0f } } },
	Placement{ "Right", { .position = { 10.9f, 0.0f, -10.0f } } },
	Placement{ "Above", { .position = { 0.0f, 10.9f, -10.0f } } },
	Placement{ "Below", { .position = { 0.0f, -10.9f, -10.0f } } },
	Placement{ "FarAway", { .position = { 0.0f, 0.0f, -1000000.0f } } },
	Placement{ "AroundTheCamera", { .rotation = lma::quat::RotationX(1.0f), .scale = { 100.0f, 100.0f, 1.0f } } },
	Placement{ "StretchedIntoTheView", { .position = { 40.0f, 0.0f, -10.0f }, .scale = { 31.0f, 0.1f, 1.0f } } },
	Placement{ "StretchedAndTurnedIntoTheView", { .position = { 0.0f, 40.0f, -10.0f }, .rotation = lma::quat::RotationZ(static_cast<float>(lma::pi / 2.0)), .scale = { 31.0f, 0.1f, 1.0f } } }),
	get_name);

TEST(Culling, WithAMeshThatIsNotAroundItsOrigin_UsesWhereItsVerticesAre)
{
	SceneTest test{};
	const lma::vec3 normal{ 0.0f, 0.0f, 1.0f };
	const std::array<l3d::Vertex, 3> vertices = { { { { 19.0f, -1.0f, 0.0f }, normal }, { { 21.0f, -1.0f, 0.0f }, normal }, { { 20.0f, 1.0f, 0.0f }, normal } } };
	const std::array<u32, 3> indices = { 0, 1, 2 };
	const auto mesh = test.scene.AddMesh(vertices, indices);
	const auto material = test.scene.AddMaterial({});

	const auto instance = test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -5.0f } }.ToMatrix() });
	test.Render();
	const u32 count_with_origin_in_view = test.scene.CountDrawnInstances(test.ctx);
	test.scene.SetTransform(instance, l3d::Transform{ .position = { -20.0f, 0.0f, -5.0f } }.ToMatrix());
	test.Render();
	const u32 count_with_vertices_in_view = test.scene.CountDrawnInstances(test.ctx);

	EXPECT_EQ(count_with_origin_in_view, 0u);
	EXPECT_EQ(count_with_vertices_in_view, 1u);
}

TEST(Culling, WithACameraThatIsMovedAndTurned_DrawsWhatIsInFrontOfIt)
{
	SceneTest test{};
	test.camera.position = { 50.0f, 0.0f, 0.0f };
	test.camera.LookAt({ 100.0f, 0.0f, 0.0f });
	const auto mesh = AddSquare(test.scene);
	const auto material = test.scene.AddMaterial({});
	for (const float x : { 0.0f, 40.0f, 60.0f, 70.0f, 80.0f })
	{
		test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = l3d::Transform{ .position = { x, 0.0f, 0.0f } }.ToMatrix() });
	}

	test.Render();

	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), 3u);
}

/* A grid with a color for each column, where most of the instances are behind the camera. The columns have two meshes and
   all types of surfaces, and there are more instances than what fits in the first buffers of a scene. */
TEST(Culling, WithManyDraws_KeepsTheInstancesOfEach)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	constexpr int column_count = 8;
	constexpr int row_count = 40;
	const std::array<l3d::MeshHandle, 2> meshes = { AddSquare(test.scene), AddSquare(test.scene) };
	std::vector<l3d::MaterialHandle> materials{};
	for (int column = 0; column < column_count; column++)
	{
		const bool is_red = column % 3 == 0;
		materials.push_back(test.scene.AddMaterial({
			.base_color = is_red ? lma::vec3{ 1.0f, 0.0f, 0.0f } : lma::vec3{ 0.0f, 1.0f, 0.0f },
			.alpha_cutoff = column % 2 == 0 ? 0.0f : 0.5f,
			.double_sided = column % 4 >= 2,
		}));
	}

	for (int row = 0; row < row_count; row++)
	{
		for (int column = 0; column < column_count; column++)
		{
			const float x = (2.0f * column + 1.0f) / column_count - 1.0f;
			const float y = (2.0f * row + 1.0f) / row_count - 1.0f;
			for (const float z : { 1.0f, 2.0f, 3.0f, 4.0f, -1.0f })
			{
				const l3d::Transform transform{ .position = { x, y, z }, .scale = { 1.0f / column_count, 1.0f / row_count, 1.0f } };
				test.scene.AddInstance({ .mesh = meshes[column / 4], .material = materials[column], .transform = transform.ToMatrix() });
			}
		}
	}
	const RenderedImage image = test.Render();

	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), u32(column_count * row_count));
	for (int column = 0; column < column_count; column++)
	{
		const float x = (2.0f * column + 1.0f) / column_count - 1.0f;
		for (const float y : { -0.95f, -0.3f, 0.3f, 0.95f })
		{
			const Pixel pixel = image.At(x, y);
			const bool is_red = column % 3 == 0;
			EXPECT_GT(is_red ? pixel.r : pixel.g, 100) << "column " << column << " at " << y;
			EXPECT_LT(is_red ? pixel.g : pixel.r, 100) << "column " << column << " at " << y;
		}
	}
}

TEST(Culling, WithMoreMeshesThanFitInTheFirstBuffers_DrawsEach)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const auto material = test.scene.AddMaterial({});
	constexpr u32 hidden_mesh_count = 1000;
	for (u32 i = 0; i < hidden_mesh_count; i++)
	{
		test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, 2.0f } }.ToMatrix() });
	}
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = material, .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });

	const RenderedImage image = test.Render();

	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), 1u);
	EXPECT_NE(image.Middle(), black);
}

TEST(Culling, SetTransform_MovesTheInstanceInAndOutOfTheView)
{
	SceneTest test{};
	test.scene.lighting = only_sun;
	const lma::mat4 inside = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix();
	const lma::mat4 outside = l3d::Transform{ .position = { 0.0f, 0.0f, 2.0f } }.ToMatrix();
	const auto instance = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}), .transform = outside });
	const RenderedImage first = test.Render();

	test.scene.SetTransform(instance, inside);
	const RenderedImage second = test.Render();
	test.scene.SetTransform(instance, outside);
	const RenderedImage third = test.Render();

	EXPECT_EQ(first.Middle(), black);
	EXPECT_NE(second.Middle(), black);
	EXPECT_EQ(third.Middle(), black);
}

TEST(Culling, CountDrawnInstances_WithoutInstances_IsZero)
{
	SceneTest test{};
	const auto instance = test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial({}), .transform = l3d::Transform{ .position = { 0.0f, 0.0f, -2.0f } }.ToMatrix() });
	test.Render();

	test.scene.RemoveInstance(instance);
	test.Render();

	EXPECT_EQ(test.scene.CountDrawnInstances(test.ctx), 0u);
}
