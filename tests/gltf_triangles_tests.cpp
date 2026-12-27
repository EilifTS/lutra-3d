#include <gtest/gtest.h>
#include <lutra-3d-gltf/internal/Triangles.h>
#include <array>
#include <vector>

namespace
{
	const lma::vec3 up{ 0.0f, 1.0f, 0.0f };
	const lma::vec3 to_the_right{ 1.0f, 0.0f, 0.0f };

	/* The corners of two triangles with an edge in common, without sharing any vertices */
	l3d::Triangles CreateTwoTriangles()
	{
		const std::array<lma::vec3, 4> corners = { { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } } };
		l3d::Triangles triangles{ .indices = { 0, 1, 2, 3, 4, 5 } };
		for (const u32 corner : { 0u, 1u, 2u })
		{
			triangles.vertices.push_back({ .position = corners[corner], .normal = up });
		}
		for (const u32 corner : { 0u, 2u, 3u })
		{
			triangles.vertices.push_back({ .position = corners[corner], .normal = to_the_right });
		}
		return triangles;
	}
}

TEST(GltfTriangles, MergeVertices_ThatOnlyDifferInTheirNormal_SharesThem)
{
	const l3d::Triangles merged = l3d::MergeVertices(CreateTwoTriangles());

	EXPECT_EQ(merged.vertices.size(), 4u);
	EXPECT_EQ(merged.indices, (std::vector<u32>{ 0, 1, 2, 0, 2, 3 }));
	EXPECT_EQ(merged.vertices[3].position.y(), 1.0f);
}

TEST(GltfTriangles, MergeVertices_WithDifferentTextureCoordinates_KeepsThemApart)
{
	l3d::Triangles triangles = CreateTwoTriangles();
	triangles.vertices[3].texture_coordinates = { 0.5f, 0.0f };

	const l3d::Triangles merged = l3d::MergeVertices(triangles);

	EXPECT_EQ(merged.indices, (std::vector<u32>{ 0, 1, 2, 3, 2, 4 }));
	EXPECT_EQ(merged.vertices[3].texture_coordinates.x(), 0.5f);
}

TEST(GltfTriangles, MergeVertices_WithDifferentJoints_KeepsThemApart)
{
	l3d::Triangles triangles = CreateTwoTriangles();
	triangles.joint_weights.resize(triangles.vertices.size());
	triangles.joint_weights[4].joints[0] = 7;

	const l3d::Triangles merged = l3d::MergeVertices(triangles);

	EXPECT_EQ(merged.indices, (std::vector<u32>{ 0, 1, 2, 0, 3, 4 }));
	ASSERT_EQ(merged.joint_weights.size(), merged.vertices.size());
	EXPECT_EQ(merged.joint_weights[2].joints[0], 0u);
	EXPECT_EQ(merged.joint_weights[3].joints[0], 7u);
}

TEST(GltfTriangles, MergeVertices_LeavesOutThoseThatNoneUse)
{
	l3d::Triangles triangles = CreateTwoTriangles();
	triangles.indices = { 3, 4, 5 };

	const l3d::Triangles merged = l3d::MergeVertices(triangles);

	EXPECT_EQ(merged.vertices.size(), 3u);
	EXPECT_EQ(merged.indices, (std::vector<u32>{ 0, 1, 2 }));
}
