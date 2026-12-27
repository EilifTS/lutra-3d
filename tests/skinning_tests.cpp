#include <gtest/gtest.h>
#include "SceneRendering.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <ostream>
#include <string>
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	const lma::vec3 white{ 1.0f, 1.0f, 1.0f };
	const lma::vec3 towards_camera{ 0.0f, 0.0f, 1.0f };
	const lma::mat4 identity = l3d::Transform{}.ToMatrix();
	const l3d::Lighting only_sun{ .sun = { .direction = { 0.0f, 0.0f, -1.0f }, .illuminance = { 3.0f, 3.0f, 3.0f }, .shadow_distance = 0.0f }, .sky = l3d::Sky::Uniform({}) };

	/* Joint 0 holds the left end, and joint 1 the right one */
	l3d::JointWeights FollowRightJoint(float weight)
	{
		return { .joints = { 0, 1 }, .weights = { 1.0f - weight, weight } };
	}

	constexpr int strip_part_count = 8;

	/* A strip from -1 to 1 along x that is half as high, and bends more the further to the right it is */
	l3d::MeshHandle AddStrip(l3d::Scene& scene, bool is_skinned = true)
	{
		std::vector<l3d::Vertex> vertices{};
		std::vector<l3d::JointWeights> joint_weights{};
		std::vector<u32> indices{};
		for (u32 i = 0; i <= strip_part_count; i++)
		{
			const float share = static_cast<float>(i) / strip_part_count;
			for (const float y : { -0.5f, 0.5f })
			{
				vertices.push_back({ .position = { 2.0f * share - 1.0f, y, 0.0f }, .normal = towards_camera, .texture_coordinates = { share, 0.5f - y } });
				joint_weights.push_back(FollowRightJoint(share));
			}
			if (i < strip_part_count)
			{
				const u32 first = 2 * i;
				indices.insert(indices.end(), { first, first + 2, first + 3, first, first + 3, first + 1 });
			}
		}
		return is_skinned ? scene.AddMesh(vertices, indices, joint_weights) : scene.AddMesh(vertices, indices);
	}

	/* The lower right half of the strip, where joint 1 holds the left end instead */
	l3d::MeshHandle AddTriangleWithSwappedJoints(l3d::Scene& scene)
	{
		const std::array<l3d::Vertex, 3> vertices = { { { { -1.0f, -0.5f, 0.0f }, towards_camera }, { { 1.0f, -0.5f, 0.0f }, towards_camera }, { { 1.0f, 0.5f, 0.0f }, towards_camera } } };
		const std::array<u32, 3> indices = { 0, 1, 2 };
		const std::array<l3d::JointWeights, 3> joint_weights = { FollowRightJoint(1.0f), FollowRightJoint(0.0f), FollowRightJoint(0.0f) };
		return scene.AddMesh(vertices, indices, joint_weights);
	}

	lma::mat4 Move(const lma::vec3& offset)
	{
		return l3d::Transform{ .position = offset }.ToMatrix();
	}

	/* Things that are lit from where the camera is, in front of a black sky */
	struct SkinningTest : SceneTest
	{
		SkinningTest() { scene.lighting = only_sun; }

		l3d::InstanceHandle AddInstance(l3d::MeshHandle mesh, const lma::vec3& position = { 0.0f, 0.0f, -2.0f })
		{
			return scene.AddInstance({ .mesh = mesh, .material = material, .transform = Move(position) });
		}

		void SetPose(l3d::InstanceHandle instance, const std::vector<lma::mat4>& joint_matrices) { scene.SetPose(instance, joint_matrices); }

		u32 CountDrawnInstances()
		{
			Render();
			return scene.CountDrawnInstances(ctx);
		}

		l3d::MaterialHandle material{ scene.AddMaterial({ .base_color = white, .roughness = 1.0f }) };
	};

	bool IsLit(const Pixel& pixel)
	{
		return pixel.r > 50;
	}

	void ExpectSameImage(const RenderedImage& actual, const RenderedImage& expected, int tolerance)
	{
		int largest_difference = 0;
		for (size_t i = 0; i < actual.pixels.size(); i++)
		{
			largest_difference = std::max(largest_difference, std::abs(actual.pixels[i].r - expected.pixels[i].r));
		}
		EXPECT_LE(largest_difference, tolerance);
	}
}

TEST(Skinning, WithoutAPose_LooksLikeTheMesh)
{
	SkinningTest rigid{};
	rigid.AddInstance(AddStrip(rigid.scene, false));
	SkinningTest skinned{};
	skinned.AddInstance(AddStrip(skinned.scene));

	const RenderedImage image = skinned.Render();

	EXPECT_TRUE(IsLit(image.Middle()));
	EXPECT_EQ(image.pixels, rigid.Render().pixels);
}

TEST(Skinning, SetPose_MovesVerticesByTheirWeights)
{
	/* The strip goes from -0.5 to 0.5 in the image */
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene));

	test.SetPose(strip, { identity, Move({ 0.0f, 1.0f, 0.0f }) });
	const RenderedImage image = test.Render();

	/* It is 0.5 higher at the right end and half of that in the middle, and is 0.25 high to each side */
	EXPECT_TRUE(IsLit(image.At(-0.45f, 0.0f)));
	EXPECT_FALSE(IsLit(image.At(-0.45f, 0.4f)));
	EXPECT_TRUE(IsLit(image.At(0.0f, 0.45f)));
	EXPECT_TRUE(IsLit(image.At(0.0f, 0.05f)));
	EXPECT_FALSE(IsLit(image.At(0.0f, -0.05f)));
	EXPECT_FALSE(IsLit(image.At(0.0f, 0.55f)));
	EXPECT_TRUE(IsLit(image.At(0.45f, 0.5f)));
	EXPECT_FALSE(IsLit(image.At(0.45f, 0.1f)));
}

TEST(Skinning, SetPose_StartsFromTheMeshEachTime)
{
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene));
	const RenderedImage image_before = test.Render();
	const std::vector<lma::mat4> pose = { identity, Move({ 0.0f, 1.0f, 0.0f }) };

	test.SetPose(strip, pose);
	const RenderedImage posed_image = test.Render();
	test.SetPose(strip, pose);
	const RenderedImage image_with_the_same_pose = test.Render();
	test.SetPose(strip, { identity, identity });
	const RenderedImage image_after = test.Render();

	EXPECT_NE(posed_image.pixels, image_before.pixels);
	EXPECT_EQ(image_with_the_same_pose.pixels, posed_image.pixels);
	EXPECT_EQ(image_after.pixels, image_before.pixels);
}

struct JointMotion
{
	std::string name{};
	l3d::Transform transform{};

	friend void PrintTo(const JointMotion& motion, std::ostream* stream) { *stream << motion.name; }
};

class SkinningWithOneJoint : public testing::TestWithParam<JointMotion>
{
};

INSTANTIATE_TEST_SUITE_P(, SkinningWithOneJoint, testing::Values(
	JointMotion{ "Moved", { .position = { 0.3f, -0.2f, 0.4f } } },
	JointMotion{ "Turned", { .rotation = lma::quat::RotationY(0.8f) } },
	JointMotion{ "TurnedTheOtherWay", { .rotation = lma::quat::RotationY(-0.6f) * lma::quat::RotationX(-0.6f) } },
	JointMotion{ "TurnedAround", { .rotation = lma::quat::RotationY(static_cast<float>(lma::pi)) } },
	JointMotion{ "Stretched", { .rotation = lma::quat::RotationY(0.8f), .scale = { 0.4f, 1.0f, 3.0f } } }),
	[](const testing::TestParamInfo<JointMotion>& test) { return test.param.name; });

TEST_P(SkinningWithOneJoint, Render_LooksLikeTheSameTransformOfTheInstance)
{
	const lma::mat4 matrix = GetParam().transform.ToMatrix();
	SkinningTest rigid{};
	rigid.scene.AddInstance({ .mesh = AddSquare(rigid.scene), .material = rigid.material, .transform = Move({ 0.0f, 0.0f, -2.0f }) * matrix });
	SkinningTest skinned{};
	const l3d::InstanceHandle square = skinned.AddInstance(AddSquare(skinned.scene, { .has_joint = true }));

	skinned.SetPose(square, { matrix });

	ExpectSameImage(skinned.Render(), rigid.Render(), 1);
}

TEST(Skinning, NormalsOfAStretchedJoint_StayPerpendicular)
{
	/* A slope of 45 degrees that is stretched to the side faces the camera less than before */
	const float diagonal = std::sqrt(0.5f);
	const std::array<l3d::Vertex, 4> vertices = { {
		{ { -1.0f, -1.0f, -1.0f }, { -diagonal, 0.0f, diagonal } },
		{ { 1.0f, -1.0f, 1.0f }, { -diagonal, 0.0f, diagonal } },
		{ { 1.0f, 1.0f, 1.0f }, { -diagonal, 0.0f, diagonal } },
		{ { -1.0f, 1.0f, -1.0f }, { -diagonal, 0.0f, diagonal } },
	} };
	const std::array<u32, 6> indices = { 0, 1, 2, 0, 2, 3 };
	const l3d::Transform stretched{ .scale = { 0.3f, 1.0f, 1.0f } };
	SkinningTest rigid{};
	rigid.scene.AddInstance({ .mesh = rigid.scene.AddMesh(vertices, indices), .material = rigid.material, .transform = Move({ 0.0f, 0.0f, -3.0f }) * stretched.ToMatrix() });
	SkinningTest skinned{};
	const l3d::InstanceHandle slope = skinned.AddInstance(skinned.scene.AddMesh(vertices, indices, std::array<l3d::JointWeights, 4>{}), { 0.0f, 0.0f, -3.0f });

	skinned.SetPose(slope, { stretched.ToMatrix() });
	const RenderedImage image = skinned.Render();

	EXPECT_GT(image.Middle().r, black.r);
	ExpectNear(image.Middle(), rigid.Render().Middle(), 1);
}

TEST(Skinning, FlatShading_FollowsThePose)
{
	/* Moving the right end towards the camera turns the triangle, although neither of the joints turns */
	const float diagonal = std::sqrt(0.5f);
	const std::array<l3d::Vertex, 3> turned_vertices = { { { { -1.0f, -0.5f, 0.0f }, { -diagonal, 0.0f, diagonal } }, { { 1.0f, -0.5f, 2.0f }, { -diagonal, 0.0f, diagonal } }, { { 1.0f, 0.5f, 2.0f }, { -diagonal, 0.0f, diagonal } } } };
	const std::array<u32, 3> indices = { 0, 1, 2 };
	SkinningTest rigid{};
	rigid.AddInstance(rigid.scene.AddMesh(turned_vertices, indices), { 0.0f, 0.0f, -4.0f });
	SkinningTest skinned{};
	skinned.scene.SetMaterial(skinned.material, { .base_color = white, .roughness = 1.0f, .flat_shading = true });
	const l3d::InstanceHandle triangle = skinned.AddInstance(AddTriangleWithSwappedJoints(skinned.scene), { 0.0f, 0.0f, -4.0f });

	skinned.SetPose(triangle, { Move({ 0.0f, 0.0f, 2.0f }), identity });
	const RenderedImage image = skinned.Render();

	EXPECT_TRUE(IsLit(image.At(0.1f, 0.0f)));
	ExpectSameImage(image, rigid.Render(), 1);
}

TEST(Skinning, JointsThatTurnAVertexInOppositeDirections_LeaveTheRestAsItIs)
{
	/* The middle of the strip gets flat, and has no normal to turn */
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene));
	const l3d::Transform half_a_turn{ .rotation = lma::quat(0.0f, 1.0f, 0.0f, 0.0f) };

	test.scene.SetMaterial(test.material, { .base_color = white, .roughness = 1.0f, .double_sided = true });
	test.SetPose(strip, { identity, half_a_turn.ToMatrix() });
	const RenderedImage image = test.Render();

	/* The second one is between the flat vertices and those next to them. On their other side the strip is seen from behind,
	   where it is dark until its normals have turned. */
	EXPECT_TRUE(IsLit(image.At(-0.45f, 0.0f)));
	EXPECT_TRUE(IsLit(image.At(-0.05f, 0.0f)));
	EXPECT_TRUE(IsLit(image.At(0.45f, 0.0f)));
}

TEST(Skinning, InstancesOfTheSameMesh_HaveTheirOwnPoses)
{
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle upper = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });
	const l3d::InstanceHandle lower = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });

	test.SetPose(upper, { Move({ 0.0f, 2.0f, 0.0f }), Move({ 0.0f, 2.0f, 0.0f }) });
	test.SetPose(lower, { Move({ 0.0f, -2.0f, 0.0f }), Move({ 0.0f, -2.0f, 0.0f }) });
	const RenderedImage image = test.Render();
	test.scene.RemoveInstance(upper);
	const RenderedImage image_after_removal = test.Render();

	EXPECT_TRUE(IsLit(image.At(0.0f, 0.5f)));
	EXPECT_TRUE(IsLit(image.At(0.0f, -0.5f)));
	EXPECT_FALSE(IsLit(image.Middle()));
	EXPECT_FALSE(IsLit(image_after_removal.At(0.0f, 0.5f)));
	EXPECT_TRUE(IsLit(image_after_removal.At(0.0f, -0.5f)));
}

TEST(Skinning, SetPose_AgainBeforeTheImage_UsesTheLast)
{
	SkinningTest test{};
	SkinningTest expected{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle left = test.AddInstance(mesh, { -1.5f, 0.0f, -4.0f });
	const l3d::InstanceHandle right = test.AddInstance(mesh, { 1.5f, 0.0f, -4.0f });
	const l3d::MeshHandle expected_mesh = AddStrip(expected.scene);
	const l3d::InstanceHandle expected_left = expected.AddInstance(expected_mesh, { -1.5f, 0.0f, -4.0f });
	const l3d::InstanceHandle expected_right = expected.AddInstance(expected_mesh, { 1.5f, 0.0f, -4.0f });
	const std::vector<lma::mat4> up = { identity, Move({ 0.0f, 1.0f, 0.0f }) };
	const std::vector<lma::mat4> down = { identity, Move({ 0.0f, -1.0f, 0.0f }) };

	test.SetPose(left, down);
	test.SetPose(right, down);
	test.SetPose(left, up);
	expected.SetPose(expected_left, up);
	expected.SetPose(expected_right, down);

	EXPECT_EQ(test.Render().pixels, expected.Render().pixels);
}

TEST(Skinning, SetPose_OfOneInstance_LeavesThePosesOfTheOthers)
{
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle still = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });
	const l3d::InstanceHandle moving = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });
	const lma::mat4 up = Move({ 0.0f, 2.0f, 0.0f });
	test.SetPose(still, { up, up });
	test.Render();

	for (const float height : { -1.0f, -2.0f })
	{
		const lma::mat4 down = Move({ 0.0f, height, 0.0f });
		test.SetPose(moving, { down, down });
		test.Render();
	}
	const RenderedImage image = test.Render();

	EXPECT_TRUE(IsLit(image.At(0.0f, 0.5f)));
	EXPECT_FALSE(IsLit(image.Middle()));
	EXPECT_TRUE(IsLit(image.At(0.0f, -0.5f)));
}

TEST(Skinning, StoppingWhileAnotherMoves_KeepsThePose)
{
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle stopping = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });
	const l3d::InstanceHandle moving = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });
	const lma::mat4 up = Move({ 0.0f, 2.0f, 0.0f });
	const lma::mat4 down = Move({ 0.0f, -2.0f, 0.0f });
	test.Render();
	test.SetPose(stopping, { up, up });
	test.Render();

	test.SetPose(moving, { down, down });
	const RenderedImage image = test.Render();

	EXPECT_TRUE(IsLit(image.At(0.0f, 0.5f)));
	EXPECT_FALSE(IsLit(image.Middle()));
	EXPECT_TRUE(IsLit(image.At(0.0f, -0.5f)));
}

TEST(Skinning, PosesInTheSameImage_MoveTheirOwnBoxes)
{
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle leaving = test.AddInstance(mesh);
	const l3d::InstanceHandle staying = test.AddInstance(mesh);
	const lma::mat4 far_away = Move({ 100.0f, 0.0f, 0.0f });

	test.SetPose(leaving, { far_away, far_away });
	test.SetPose(staying, { identity, identity });

	EXPECT_EQ(test.CountDrawnInstances(), 1u);
}

TEST(Skinning, RemoveInstance_LeavesThePosesOfTheOthers)
{
	/* From the top down, each at a height of its own */
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	std::vector<l3d::InstanceHandle> strips{};
	for (const float height : { 2.0f, 0.0f, -2.0f })
	{
		strips.push_back(test.AddInstance(mesh, { 0.0f, height, -4.0f }));
	}
	const lma::mat4 left = Move({ -1.5f, 0.0f, 0.0f });
	const lma::mat4 right = Move({ 1.5f, 0.0f, 0.0f });
	test.Render();

	test.SetPose(strips[2], { left, left });
	test.scene.RemoveInstance(strips[0]);
	const RenderedImage image = test.Render();
	test.SetPose(strips[2], { right, right });
	const RenderedImage image_after_another_pose = test.Render();

	EXPECT_FALSE(IsLit(image.At(0.0f, 0.5f)));
	EXPECT_TRUE(IsLit(image.At(0.2f, 0.0f)));
	EXPECT_TRUE(IsLit(image.At(-0.5f, -0.5f)));
	EXPECT_FALSE(IsLit(image.At(0.5f, -0.5f)));
	EXPECT_TRUE(IsLit(image_after_another_pose.At(0.2f, 0.0f)));
	EXPECT_FALSE(IsLit(image_after_another_pose.At(-0.5f, -0.5f)));
	EXPECT_TRUE(IsLit(image_after_another_pose.At(0.5f, -0.5f)));
}

TEST(Skinning, SetPoses_StartsEachPoseAtItsFirstJoint)
{
	SkinningTest test{};
	SkinningTest expected{};
	std::vector<l3d::InstanceHandle> strips{};
	std::vector<l3d::InstanceHandle> expected_strips{};
	for (const float height : { -2.0f, 0.0f, 2.0f })
	{
		strips.push_back(test.AddInstance(AddStrip(test.scene), { 0.0f, height, -4.0f }));
		expected_strips.push_back(expected.AddInstance(AddStrip(expected.scene), { 0.0f, height, -4.0f }));
	}
	const std::vector<lma::mat4> right_pose = { Move({ 0.5f, 0.0f, 0.0f }), Move({ 1.0f, 0.5f, 0.0f }) };
	const std::vector<lma::mat4> left_pose = { Move({ -1.0f, 0.0f, 0.0f }), Move({ -0.5f, -0.5f, 0.0f }) };
	const std::vector<lma::mat4> joint_matrices = { right_pose[0], right_pose[1], left_pose[0], left_pose[1] };

	test.scene.SetPoses(strips, std::vector<u32>{ 2, 0, 2 }, joint_matrices);
	expected.SetPose(expected_strips[0], left_pose);
	expected.SetPose(expected_strips[1], right_pose);
	expected.SetPose(expected_strips[2], left_pose);

	EXPECT_EQ(test.Render().pixels, expected.Render().pixels);
}

TEST(Skinning, AddedInThePlaceOfARemovedInstance_DoesNotHaveItsPose)
{
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle removed = test.AddInstance(mesh);
	const RenderedImage image_before = test.Render();
	test.SetPose(removed, { identity, Move({ 0.0f, 1.0f, 0.0f }) });
	test.Render();

	test.scene.RemoveInstance(removed);
	test.AddInstance(mesh);

	EXPECT_EQ(test.Render().pixels, image_before.pixels);
}

TEST(Skinning, MeshInThePlaceOfARemovedOne_HasItsOwnWeights)
{
	SkinningTest test{};
	const l3d::MeshHandle removed_mesh = AddStrip(test.scene);
	const l3d::InstanceHandle removed = test.AddInstance(removed_mesh);
	test.Render();
	test.scene.RemoveInstance(removed);
	test.scene.RemoveMesh(removed_mesh);

	const l3d::InstanceHandle triangle = test.AddInstance(AddTriangleWithSwappedJoints(test.scene));
	test.SetPose(triangle, { identity, Move({ 0.0f, 1.0f, 0.0f }) });
	const RenderedImage image = test.Render();

	/* The left corner is the one that is higher now */
	EXPECT_TRUE(IsLit(image.At(-0.4f, 0.22f)));
	EXPECT_FALSE(IsLit(image.At(-0.4f, -0.22f)));
	EXPECT_TRUE(IsLit(image.At(0.45f, -0.15f)));
}

TEST(Skinning, SeveralMeshes_HaveTheirOwnWeights)
{
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene), { 0.0f, 2.0f, -4.0f });
	const l3d::InstanceHandle triangle = test.AddInstance(AddTriangleWithSwappedJoints(test.scene), { 0.0f, -2.0f, -4.0f });

	const std::vector<lma::mat4> pose = { identity, Move({ 0.0f, 1.0f, 0.0f }) };
	test.SetPose(strip, pose);
	test.SetPose(triangle, pose);
	const RenderedImage image = test.Render();

	/* Each has one end that is higher now */
	EXPECT_TRUE(IsLit(image.At(0.22f, 0.7f)));
	EXPECT_FALSE(IsLit(image.At(-0.22f, 0.7f)));
	EXPECT_TRUE(IsLit(image.At(-0.2f, -0.41f)));
	EXPECT_FALSE(IsLit(image.At(-0.2f, -0.6f)));
}

TEST(Skinning, WithoutWeight_JointsAreNotNeeded)
{
	SkinningTest test{};
	const std::array<l3d::Vertex, 3> vertices = { { { { -1.0f, -1.0f, 0.0f }, towards_camera }, { { 1.0f, -1.0f, 0.0f }, towards_camera }, { { 0.0f, 1.0f, 0.0f }, towards_camera } } };
	const std::array<u32, 3> indices = { 0, 1, 2 };
	std::array<l3d::JointWeights, 3> joint_weights{};
	joint_weights.fill({ .joints = { 0, 1000000 }, .weights = { 1.0f, 0.0f } });

	const l3d::InstanceHandle triangle = test.AddInstance(test.scene.AddMesh(vertices, indices, joint_weights));
	test.SetPose(triangle, { identity });

	EXPECT_TRUE(IsLit(test.Render().Middle()));
}

TEST(Skinning, WithMoreJointsThanTheMeshNeeds_UsesTheFirst)
{
	SkinningTest test{};
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	const l3d::InstanceHandle right = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });
	const l3d::InstanceHandle left = test.AddInstance(mesh, { 0.0f, 0.0f, -4.0f });

	const lma::mat4 far_away = Move({ 0.0f, 100.0f, 0.0f });
	test.SetPose(right, { Move({ 2.0f, 0.0f, 0.0f }), Move({ 2.0f, 0.0f, 0.0f }), far_away });
	test.SetPose(left, { Move({ -2.0f, 0.0f, 0.0f }), Move({ -2.0f, 0.0f, 0.0f }), far_away });
	const RenderedImage image = test.Render();

	EXPECT_TRUE(IsLit(image.At(0.5f, 0.0f)));
	EXPECT_TRUE(IsLit(image.At(-0.5f, 0.0f)));
	EXPECT_FALSE(IsLit(image.Middle()));
}

TEST(Skinning, Shadow_FollowsThePose)
{
	/* The strip is beside of what the camera sees of the wall, until its joints move it in front of the sun */
	SkinningTest test{};
	test.scene.lighting.sun = { .direction = { 1.0f, 0.0f, -1.0f }, .illuminance = { 3.0f, 3.0f, 3.0f }, .shadow_distance = 20.0f };
	const l3d::Transform wall{ .position = { 0.0f, 0.0f, -4.0f }, .scale = { 10.0f, 10.0f, 1.0f } };
	test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.material, .transform = wall.ToMatrix() });
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene), { -3.0f, 5.0f, -1.0f });
	const RenderedImage image_before = test.Render();

	const lma::mat4 down = Move({ 0.0f, -5.0f, 0.0f });
	test.SetPose(strip, { down, down });
	const RenderedImage image = test.Render();

	EXPECT_TRUE(IsLit(image_before.Middle()));
	EXPECT_FALSE(IsLit(image.Middle()));
	EXPECT_TRUE(IsLit(image.At(0.0f, 0.5f)));
}

TEST(Skinning, SetPose_MovesTheInstanceInAndOutOfTheView)
{
	/* Next to others, to notice boxes that end up at the wrong draw */
	SkinningTest test{};
	const l3d::MaterialHandle double_sided = test.scene.AddMaterial({ .double_sided = true });
	const l3d::MeshHandle mesh = AddStrip(test.scene);
	test.AddInstance(AddSquare(test.scene), { 0.0f, 0.0f, 10.0f });
	test.AddInstance(mesh, { 0.0f, 0.0f, 10.0f });
	const l3d::InstanceHandle strip = test.scene.AddInstance({ .mesh = mesh, .material = double_sided, .transform = Move({ 0.0f, 0.0f, -2.0f }) });
	test.AddInstance(mesh, { 0.0f, 0.0f, 10.0f });
	const u32 count_before = test.CountDrawnInstances();

	const lma::mat4 far_away = Move({ 100.0f, 0.0f, 0.0f });
	test.SetPose(strip, { far_away, far_away });
	const u32 count_with_all_joints_outside = test.CountDrawnInstances();
	test.SetPose(strip, { far_away, identity });
	const u32 count_with_a_joint_inside = test.CountDrawnInstances();
	test.SetPose(strip, { Move({ -100.0f, 0.0f, 0.0f }), far_away });
	const u32 count_with_a_joint_at_each_side = test.CountDrawnInstances();

	EXPECT_EQ(count_before, 1u);
	EXPECT_EQ(count_with_all_joints_outside, 0u);
	EXPECT_EQ(count_with_a_joint_inside, 1u);
	EXPECT_EQ(count_with_a_joint_at_each_side, 1u);
}

TEST(Skinning, SetPose_AfterAMeshWasAdded_StillMovesTheRightBox)
{
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene), { 100.0f, 0.0f, -2.0f });
	test.AddInstance(AddSquare(test.scene), { 0.0f, 0.0f, 10.0f });
	const u32 count_before = test.CountDrawnInstances();

	AddSquare(test.scene);
	const lma::mat4 back = Move({ -100.0f, 0.0f, 0.0f });
	test.SetPose(strip, { back, back });

	EXPECT_EQ(count_before, 0u);
	EXPECT_EQ(test.CountDrawnInstances(), 1u);
}

/* A long triangle that is outside of the view until it is turned */
struct TurnedIntoTheView
{
	std::string name{};
	lma::vec3 position{};
	std::array<lma::vec3, 2> far_corners{};
	float angle{};

	friend void PrintTo(const TurnedIntoTheView& test_case, std::ostream* stream) { *stream << test_case.name; }
};

class SkinningBox : public testing::TestWithParam<TurnedIntoTheView>
{
};

constexpr float quarter_turn = static_cast<float>(lma::pi / 2.0);
INSTANTIATE_TEST_SUITE_P(, SkinningBox, testing::Values(
	TurnedIntoTheView{ "Down", { 0.0f, 11.0f, -2.0f }, { { { 10.0f, 0.0f, 0.0f }, { 10.0f, 1.0f, 0.0f } } }, -quarter_turn },
	TurnedIntoTheView{ "Up", { 0.0f, -11.0f, -2.0f }, { { { 10.0f, 0.0f, 0.0f }, { 10.0f, 1.0f, 0.0f } } }, quarter_turn },
	TurnedIntoTheView{ "Left", { 11.0f, 0.0f, -2.0f }, { { { 1.0f, 10.0f, 0.0f }, { 0.0f, 10.0f, 0.0f } } }, quarter_turn },
	TurnedIntoTheView{ "Right", { -11.0f, 0.0f, -2.0f }, { { { 1.0f, 10.0f, 0.0f }, { 0.0f, 10.0f, 0.0f } } }, -quarter_turn }),
	[](const testing::TestParamInfo<TurnedIntoTheView>& test) { return test.param.name; });

TEST_P(SkinningBox, SetPose_TurnsItWithTheJoint)
{
	SkinningTest test{};
	const std::array<l3d::Vertex, 3> vertices = { { { {}, towards_camera }, { GetParam().far_corners[0], towards_camera }, { GetParam().far_corners[1], towards_camera } } };
	const std::array<u32, 3> indices = { 0, 1, 2 };
	const l3d::InstanceHandle triangle = test.AddInstance(test.scene.AddMesh(vertices, indices, std::array<l3d::JointWeights, 3>{}), GetParam().position);
	const u32 count_before = test.CountDrawnInstances();

	test.SetPose(triangle, { l3d::Transform{ .rotation = lma::quat::RotationZ(GetParam().angle) }.ToMatrix() });

	EXPECT_EQ(count_before, 0u);
	EXPECT_EQ(test.CountDrawnInstances(), 1u);
}

TEST(Skinning, GrowingBeyondTheInitialBuffers_KeepsThePoses)
{
	/* The mesh has as many vertices as fit at first, so that its instances need a larger buffer */
	constexpr u32 vertex_count = 1 << 16;
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene), { 0.0f, 0.0f, -4.0f });
	const lma::mat4 up = Move({ 0.0f, 2.0f, 0.0f });
	test.SetPose(strip, { up, up });
	test.Render();

	std::vector<l3d::Vertex> vertices(vertex_count, { .position = { 0.0f, 0.0f, 0.0f }, .normal = towards_camera });
	vertices[vertex_count - 3].position = { -1.0f, -0.5f, 0.0f };
	vertices[vertex_count - 2].position = { 1.0f, -0.5f, 0.0f };
	vertices[vertex_count - 1].position = { 0.0f, 0.5f, 0.0f };
	const std::array<u32, 3> indices = { vertex_count - 3, vertex_count - 2, vertex_count - 1 };
	const l3d::MeshHandle large_mesh = test.scene.AddMesh(vertices, indices, std::vector<l3d::JointWeights>(vertex_count));
	const l3d::InstanceHandle middle = test.AddInstance(large_mesh, { 0.0f, 0.0f, -4.0f });
	const RenderedImage image_with_mesh = test.Render();
	const l3d::InstanceHandle lower = test.AddInstance(large_mesh, { 0.0f, 0.0f, -4.0f });
	test.SetPose(lower, { Move({ 0.0f, -2.0f, 0.0f }) });
	test.AddInstance(large_mesh, { 0.0f, 0.0f, 100.0f });
	test.AddInstance(large_mesh, { 0.0f, 0.0f, 100.0f });
	const RenderedImage image = test.Render();

	EXPECT_TRUE(test.scene.Contains(middle));
	EXPECT_TRUE(IsLit(image_with_mesh.At(0.0f, 0.5f)));
	EXPECT_TRUE(IsLit(image_with_mesh.Middle()));
	EXPECT_TRUE(IsLit(image.At(0.0f, 0.5f)));
	EXPECT_TRUE(IsLit(image.Middle()));
	EXPECT_TRUE(IsLit(image.At(0.0f, -0.5f)));
}

TEST(SkinningDeathTest, SetPose_OfAMeshWithoutJoints_StopsTheProgram)
{
	SkinningTest test{};
	const l3d::InstanceHandle square = test.AddInstance(AddSquare(test.scene));

	EXPECT_DEATH(test.SetPose(square, { identity }), "has no joint weights");
}

TEST(SkinningDeathTest, SetPose_WithTooFewJoints_StopsTheProgram)
{
	SkinningTest test{};
	const l3d::InstanceHandle strip = test.AddInstance(AddStrip(test.scene));

	EXPECT_DEATH(test.SetPose(strip, { identity }), "has 1 joints, but the mesh needs 2");
}

TEST(SkinningDeathTest, SetPoses_BeyondTheJointMatrices_StopsTheProgram)
{
	SkinningTest test{};
	const std::vector<l3d::InstanceHandle> strips = { test.AddInstance(AddStrip(test.scene)) };
	const std::vector<lma::mat4> joint_matrices = { identity, identity };

	EXPECT_DEATH(test.scene.SetPoses(strips, std::vector<u32>{ 1 }, joint_matrices), "has 1 joints, but the mesh needs 2");
	EXPECT_DEATH(test.scene.SetPoses(strips, std::vector<u32>{ 3 }, joint_matrices), "has 0 joints, but the mesh needs 2");
	EXPECT_DEATH(test.scene.SetPoses(strips, std::vector<u32>{}, joint_matrices), "There are 0 first joints for 1 instances");
}

TEST(SkinningDeathTest, AddMesh_WithWrongJointWeights_StopsTheProgram)
{
	SceneWithoutRenderer test{};
	const std::vector<l3d::Vertex> vertices(3, l3d::Vertex{ .normal = { 0.0f, 0.0f, 1.0f } });
	const std::vector<u32> indices = { 0, 1, 2 };
	const std::vector<l3d::JointWeights> too_few(2);
	const std::vector<l3d::JointWeights> with_half_a_sum(3, l3d::JointWeights{ .weights = { 0.5f } });
	const std::vector<l3d::JointWeights> with_a_negative_one(3, l3d::JointWeights{ .weights = { 1.5f, -0.5f } });

	EXPECT_DEATH(test.scene.AddMesh(vertices, indices, too_few), "A mesh needs joint weights for each of its vertices");
	EXPECT_DEATH(test.scene.AddMesh(vertices, indices, with_half_a_sum), "are negative or do not have a sum of 1");
	EXPECT_DEATH(test.scene.AddMesh(vertices, indices, with_a_negative_one), "are negative or do not have a sum of 1");
}
