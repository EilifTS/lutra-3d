#include <gtest/gtest.h>
#include <lutra-3d-gltf/Gltf.h>
#include "SceneRendering.h"
#include "TestFolder.h"
#include "VectorComparison.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace
{
	const lma::mat4 identity = l3d::Transform{}.ToMatrix();
	const l3d::Transform in_front_of_the_camera{ .position = { 0.0f, 0.0f, -3.0f } };
	const lma::vec3 towards_camera{ 0.0f, 0.0f, 1.0f };

	/* A strip from -1 to 1 along x, which follows the first joint at the left end and the second at the right end */
	const std::vector<l3d::Vertex> strip_vertices = {
		{ { -1.0f, -0.5f, 0.0f }, towards_camera },
		{ { -1.0f, 0.5f, 0.0f }, towards_camera },
		{ { 0.0f, -0.5f, 0.0f }, towards_camera },
		{ { 0.0f, 0.5f, 0.0f }, towards_camera },
		{ { 1.0f, -0.5f, 0.0f }, towards_camera },
		{ { 1.0f, 0.5f, 0.0f }, towards_camera },
	};
	const std::vector<u32> strip_indices = { 0, 2, 3, 0, 3, 1, 2, 4, 5, 2, 5, 3 };
	const std::vector<float> strip_weights = { 1, 0, 0, 0, 1, 0, 0, 0, 0.5f, 0.5f, 0, 0, 0.5f, 0.5f, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0 };
	const std::vector<uint8_t> strip_joints = { 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0 };
	const std::vector<l3d::JointWeights> strip_joint_weights = {
		{ .joints = { 0 }, .weights = { 1.0f } },
		{ .joints = { 0 }, .weights = { 1.0f } },
		{ .joints = { 0, 1 }, .weights = { 0.5f, 0.5f } },
		{ .joints = { 0, 1 }, .weights = { 0.5f, 0.5f } },
		{ .joints = { 1 }, .weights = { 1.0f } },
		{ .joints = { 1 }, .weights = { 1.0f } },
	};

	constexpr int gltf_u8 = 5121;
	constexpr int gltf_s16 = 5122;
	constexpr int gltf_u16 = 5123;
	constexpr int gltf_u32 = 5125;
	constexpr int gltf_float = 5126;

	/* A glTF file with the strip, whose accessors can be added in any order */
	class StripFile
	{
	public:
		StripFile()
		{
			std::vector<float> positions{};
			std::vector<float> normals{};
			for (const l3d::Vertex& vertex : strip_vertices)
			{
				positions.insert(positions.end(), { vertex.position.x(), vertex.position.y(), vertex.position.z() });
				normals.insert(normals.end(), { vertex.normal.x(), vertex.normal.y(), vertex.normal.z() });
			}
			const std::string position_accessor = Add("VEC3", gltf_float, positions);
			const std::string normal_accessor = Add("VEC3", gltf_float, normals);
			indices = Add("SCALAR", gltf_u32, strip_indices);
			position_attribute = R"("POSITION": )" + position_accessor;
			normal_attribute = R"(, "NORMAL": )" + normal_accessor;
		}

		/* Returns the index of the accessor */
		template <typename T>
		std::string Add(const std::string& type, int component_type, const std::vector<T>& values, bool is_normalized = false)
		{
			const int component_count = type == "SCALAR" ? 1 : type == "MAT4" ? 16 : type.back() - '0';
			const std::string separator = accessor_count > 0 ? ", " : "";
			buffer_views += separator + R"({ "buffer": 0, "byteOffset": )" + std::to_string(bytes.size()) + R"(, "byteLength": )" + std::to_string(values.size() * sizeof(T)) + " }";
			accessors += separator + R"({ "bufferView": )" + std::to_string(accessor_count) + R"(, "componentType": )" + std::to_string(component_type) + R"(, "count": )"
				+ std::to_string(values.size() / component_count) + R"(, "type": ")" + type + R"(", "normalized": )" + (is_normalized ? "true" : "false") + " }";
			Append(bytes, values);
			bytes.resize((bytes.size() + 3) / 4 * 4);
			return std::to_string(accessor_count++);
		}

		void AddJointWeights() { AddJointWeights(Add("VEC4", gltf_u8, strip_joints), Add("VEC4", gltf_float, strip_weights)); }

		void AddJointWeights(const std::string& joint_accessor, const std::string& weight_accessor)
		{
			const std::string set = std::to_string(joint_set_count++);
			joint_attributes += R"(, "JOINTS_)" + set + R"(": )" + joint_accessor + R"(, "WEIGHTS_)" + set + R"(": )" + weight_accessor;
		}

		/* The last node has the skin, and the two joints are the first ones */
		void AddSkin()
		{
			AddJointWeights();
			skins = R"({ "joints": [0, 1] })";
		}

		/* An animation with one channel for the first node */
		void AddAnimation(const std::string& property, const std::string& interpolation, const std::string& times, const std::string& values)
		{
			animations = R"({ "name": "Wave", "channels": [{ "sampler": 0, "target": { "node": 0, "path": ")" + property + R"(" } }],
				"samplers": [{ "input": )" + times + R"(, "output": )" + values + R"(, "interpolation": ")" + interpolation + R"(" }] })";
		}

		std::string WriteTo(const TestFolder& folder) const
		{
			folder.Write("strip.bin", bytes);
			return folder.Write("strip.gltf", R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [{ "nodes": )" + scene_nodes + R"( }],
				"nodes": [)" + nodes + R"(],
				"meshes": [{ "primitives": [{ "attributes": {)" + position_attribute + normal_attribute + joint_attributes + R"(}, "indices": )" + indices + R"( }] }],
				"skins": [)" + skins + R"(],
				"animations": [)" + animations + R"(],
				"accessors": [)" + accessors + R"(],
				"bufferViews": [)" + buffer_views + R"(],
				"buffers": [{ "uri": "strip.bin", "byteLength": )" + std::to_string(bytes.size()) + " }] }");
		}

		/* The left end stays, and the right end is moved up by 1 */
		std::string nodes{ R"({ "name": "Left" }, { "name": "Right", "translation": [0, 1, 0] }, { "mesh": 0, "skin": 0 })" };
		std::string scene_nodes{ "[0, 1, 2]" };
		std::string normal_attribute{};
		std::string joint_attributes{};
		std::string skins{};
		std::string animations{};

	private:
		std::string position_attribute{};
		std::string indices{};
		std::string bytes{};
		std::string buffer_views{};
		std::string accessors{};
		int accessor_count{};
		int joint_set_count{};
	};

	/* The matrix has its columns after each other */
	std::vector<float> CreateGltfMatrix(const lma::vec3& translation)
	{
		return { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, translation.x(), translation.y(), translation.z(), 1 };
	}

	std::vector<float> Combine(std::vector<float> first, const std::vector<float>& second)
	{
		first.insert(first.end(), second.begin(), second.end());
		return first;
	}

	lma::mat4 Move(const lma::vec3& offset)
	{
		return l3d::Transform{ .position = offset }.ToMatrix();
	}

	/* Has to be possible without warnings */
	l3d::Model LoadFile(l3d::Scene& scene, const StripFile& file, const TestFolder& folder)
	{
		l3d::GltfResult result = l3d::LoadGltf(scene, file.WriteTo(folder));
		EXPECT_TRUE(result.model.has_value()) << result.error;
		EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
		return result.model.value_or(l3d::Model{});
	}

	struct GltfTest : SceneWithoutRenderer
	{
		l3d::Model Load(const StripFile& file) { return LoadFile(scene, file, folder); }

		TestFolder folder{};
	};

	RenderedImage RenderFile(const StripFile& file)
	{
		SceneTest test{};
		const TestFolder folder{};
		l3d::AddInstances(test.scene, LoadFile(test.scene, file, folder), in_front_of_the_camera.ToMatrix());
		return test.Render();
	}

	/* What the file should look like, with the default material of glTF */
	RenderedImage RenderStrip(const std::vector<lma::mat4>& pose, const std::vector<l3d::JointWeights>& joint_weights = strip_joint_weights)
	{
		SceneTest test{};
		const l3d::MeshHandle mesh = test.scene.AddMesh(strip_vertices, strip_indices, joint_weights);
		const l3d::MaterialHandle material = test.scene.AddMaterial({ .metallic = 1.0f, .roughness = 1.0f });
		test.scene.SetPose(test.scene.AddInstance({ .mesh = mesh, .material = material, .transform = in_front_of_the_camera.ToMatrix() }), pose);
		return test.Render();
	}

	const std::vector<lma::mat4> raised_right_end = { identity, Move({ 0.0f, 1.0f, 0.0f }) };

	void ExpectNear(const lma::mat4& actual, const lma::mat4& expected)
	{
		for (int i = 0; i < 16; i++)
		{
			EXPECT_NEAR(actual[i], expected[i], 1e-5f) << "at " << i;
		}
	}

	/* The transform from each node to the model, as an engine would calculate it */
	std::vector<lma::mat4> GetWorldTransforms(const std::vector<l3d::ModelNode>& nodes)
	{
		std::vector<lma::mat4> transforms{};
		for (const l3d::ModelNode& node : nodes)
		{
			const lma::mat4 local = node.transform.ToMatrix();
			transforms.push_back(node.parent ? transforms.at(*node.parent) * local : local);
		}
		return transforms;
	}
}

TEST(GltfSkin, AddInstances_HasThePoseOfTheFile)
{
	StripFile file{};
	file.AddSkin();

	const RenderedImage image = RenderFile(file);

	EXPECT_EQ(image.pixels, RenderStrip(raised_right_end).pixels);
	EXPECT_NE(image.pixels, RenderStrip({ identity, identity }).pixels);
}

TEST(GltfSkin, ReadGltfTriangles_HasThePoseOfTheFile)
{
	StripFile file{};
	file.AddSkin();
	const TestFolder folder{};
	const std::string path = file.WriteTo(folder);
	SceneWithoutRenderer test{};
	const l3d::GltfResult model = l3d::LoadGltf(test.scene, path);
	ASSERT_TRUE(model.model.has_value()) << model.error;

	const l3d::GltfTrianglesResult result = l3d::ReadGltfTriangles(path);

	ASSERT_TRUE(result.triangles.has_value()) << result.error;
	const float highest = std::ranges::max(result.triangles->positions, {}, [](const lma::vec3& position) { return position.y(); }).y();
	EXPECT_EQ(highest, model.model->upper_corner.y());
	EXPECT_GT(highest, 1.0f);
}

TEST(GltfSkin, LoadGltf_TakesTheVerticesToTheirJointsFirst)
{
	StripFile file{};
	file.AddJointWeights();
	const std::string matrices = file.Add("MAT4", gltf_float, Combine(CreateGltfMatrix({}), CreateGltfMatrix({ -1.0f, 0.0f, 0.0f })));
	file.skins = R"({ "joints": [0, 1], "inverseBindMatrices": )" + matrices + " }";

	/* A quarter turn around the right end */
	file.nodes = R"({}, { "translation": [1, 0, 0], "rotation": [0, 0, 0.70710678, 0.70710678] }, { "mesh": 0, "skin": 0 })";
	const lma::quat quarter_turn(0.70710678f, 0.0f, 0.0f, 0.70710678f);
	const lma::mat4 turned = l3d::Transform{ .position = { 1.0f, 0.0f, 0.0f }, .rotation = quarter_turn }.ToMatrix() * Move({ -1.0f, 0.0f, 0.0f });

	EXPECT_EQ(RenderFile(file).pixels, RenderStrip({ identity, turned }).pixels);
}

TEST(GltfSkin, LoadGltf_IgnoresWhereTheNodeWithTheMeshIs)
{
	StripFile file{};
	file.AddSkin();
	file.nodes = R"({}, { "translation": [0, 1, 0] }, { "mesh": 0, "skin": 0, "translation": [5, 5, 5], "scale": [-1, 1, 1] })";

	EXPECT_EQ(RenderFile(file).pixels, RenderStrip(raised_right_end).pixels);
}

TEST(GltfSkin, LoadGltf_ReadsNormalizedWeights)
{
	/* 51 and 204 of 255 are a fifth and four fifths */
	StripFile file{};
	const std::vector<uint8_t> weights = { 255, 0, 0, 0, 255, 0, 0, 0, 51, 204, 0, 0, 51, 204, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0 };
	file.AddJointWeights(file.Add("VEC4", gltf_u16, std::vector<uint16_t>(strip_joints.begin(), strip_joints.end())), file.Add("VEC4", gltf_u8, weights, true));
	file.skins = R"({ "joints": [0, 1] })";

	std::vector<l3d::JointWeights> expected_weights = strip_joint_weights;
	expected_weights[2].weights = { 0.2f, 0.8f };
	expected_weights[3].weights = { 0.2f, 0.8f };
	EXPECT_EQ(RenderFile(file).pixels, RenderStrip(raised_right_end, expected_weights).pixels);
}

TEST(GltfSkin, LoadGltf_WithWeightsThatDoNotAddUpToOne_MakesThem)
{
	StripFile file{};
	std::vector<float> weights = strip_weights;
	std::ranges::for_each(weights, [](float& weight) { weight *= 0.25f; });
	file.AddJointWeights(file.Add("VEC4", gltf_u8, strip_joints), file.Add("VEC4", gltf_float, weights));
	file.skins = R"({ "joints": [0, 1] })";

	EXPECT_EQ(RenderFile(file).pixels, RenderStrip(raised_right_end).pixels);
}

TEST(GltfSkin, LoadGltf_WithoutAnyWeight_FollowsTheFirstJoint)
{
	StripFile file{};
	file.AddJointWeights(file.Add("VEC4", gltf_u8, std::vector<uint8_t>(24, 1)), file.Add("VEC4", gltf_float, std::vector<float>(24, 0.0f)));
	file.skins = R"({ "joints": [1, 0] })";

	EXPECT_EQ(RenderFile(file).pixels, RenderStrip({ Move({ 0.0f, 1.0f, 0.0f }) }, std::vector<l3d::JointWeights>(6)).pixels);
}

TEST(GltfSkin, LoadGltf_WithMoreThanFourJoints_KeepsTheStrongest)
{
	/* The weights of the first set are 0.3, 0.05, 0.1 and 0.05, and those of the second 0.4 and 0.1. The strongest four have
	   a sum of 0.9. */
	StripFile file{};
	std::vector<uint8_t> first_joints{}, second_joints{};
	std::vector<float> first_weights{}, second_weights{};
	for (size_t i = 0; i < strip_vertices.size(); i++)
	{
		first_joints.insert(first_joints.end(), { 0, 1, 2, 3 });
		second_joints.insert(second_joints.end(), { 4, 5, 0, 0 });
		first_weights.insert(first_weights.end(), { 0.3f, 0.05f, 0.1f, 0.05f });
		second_weights.insert(second_weights.end(), { 0.4f, 0.1f, 0.0f, 0.0f });
	}
	file.AddJointWeights(file.Add("VEC4", gltf_u8, first_joints), file.Add("VEC4", gltf_float, first_weights));
	file.AddJointWeights(file.Add("VEC4", gltf_u8, second_joints), file.Add("VEC4", gltf_float, second_weights));
	file.nodes = R"({}, { "translation": [0, 100, 0] }, { "translation": [0, 0.9, 0] }, { "translation": [0, 100, 0] }, { "translation": [1.8, 0, 0] }, { "translation": [0, -2.7, 0] }, { "mesh": 0, "skin": 0 })";
	file.scene_nodes = "[0, 1, 2, 3, 4, 5, 6]";
	file.skins = R"({ "joints": [0, 1, 2, 3, 4, 5] })";

	GltfTest test{};
	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(test.folder));

	/* It is moved by 1.8 * 4 / 9 and (0.9 - 2.7) / 9 */
	ASSERT_TRUE(result.model.has_value()) << result.error;
	ExpectNear(result.model->lower_corner, { -1.0f + 0.8f, -0.5f - 0.2f, 0.0f });
	ExpectNear(result.model->upper_corner, { 1.0f + 0.8f, 0.5f - 0.2f, 0.0f });
	ASSERT_EQ(result.warnings.size(), 1u);
	EXPECT_TRUE(result.warnings.front().starts_with("Vertices can not follow more than four joints"));
}

TEST(GltfSkin, LoadGltf_WithoutNormals_KeepsTheWeightsOfEachVertex)
{
	StripFile file{};
	file.AddSkin();
	file.normal_attribute = "";

	EXPECT_EQ(RenderFile(file).pixels, RenderStrip(raised_right_end).pixels);
}

TEST(GltfSkin, LoadGltf_GivesTheCornersOfThePose)
{
	GltfTest test{};
	StripFile file{};
	file.AddSkin();

	const l3d::Model model = test.Load(file);

	ExpectNear(model.lower_corner, { -1.0f, -0.5f, 0.0f });
	ExpectNear(model.upper_corner, { 1.0f, 1.5f, 0.0f });
}

TEST(GltfSkin, LoadGltf_WithAMeshThatIsAlsoUsedWithoutTheSkin_PlacesBoth)
{
	GltfTest test{};
	StripFile file{};
	file.AddSkin();
	file.nodes = R"({}, { "translation": [0, 1, 0] }, { "mesh": 0, "translation": [0, -7, 0] }, { "mesh": 0, "skin": 0 })";
	file.scene_nodes = "[0, 1, 2, 3]";

	const l3d::Model model = test.Load(file);

	ASSERT_EQ(model.parts.size(), 2u);
	EXPECT_FALSE(model.parts[0].skin.has_value());
	EXPECT_EQ(model.parts[0].transform, Move({ 0.0f, -7.0f, 0.0f }));
	EXPECT_EQ(model.parts[1].skin, 0u);
	EXPECT_EQ(model.parts[1].transform, identity);
	ExpectNear(model.lower_corner, { -1.0f, -7.5f, 0.0f });
	ExpectNear(model.upper_corner, { 1.0f, 1.5f, 0.0f });
}

TEST(GltfSkin, LoadGltf_WithoutJointsInTheMesh_WarnsAndPlacesItWithItsNode)
{
	GltfTest test{};
	StripFile file{};
	file.skins = R"({ "joints": [0, 1] })";
	file.nodes = R"({}, {}, { "mesh": 0, "skin": 0, "translation": [0, 3, 0] })";

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(test.folder));

	ASSERT_TRUE(result.model.has_value()) << result.error;
	EXPECT_EQ(result.model->parts.at(0).transform, Move({ 0.0f, 3.0f, 0.0f }));
	EXPECT_FALSE(result.model->parts.at(0).skin.has_value());
	ASSERT_EQ(result.warnings.size(), 1u);
	EXPECT_TRUE(result.warnings.front().starts_with("There are parts with a skin but without joints"));
}

TEST(GltfSkin, LoadGltf_WithJointsThatMirror_Warns)
{
	GltfTest test{};
	StripFile file{};
	file.AddSkin();
	file.nodes = R"({}, { "scale": [1, -1, 1] }, { "mesh": 0, "skin": 0 })";

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(test.folder));

	ASSERT_EQ(result.warnings.size(), 1u);
	EXPECT_TRUE(result.warnings.front().starts_with("Mirrored parts"));
}

TEST(GltfNodes, LoadGltf_PutsParentsBeforeTheirChildren)
{
	/* The other way around in the file */
	GltfTest test{};
	StripFile file{};
	file.nodes = R"({ "name": "Hand", "mesh": 0 }, { "name": "Arm", "children": [0], "translation": [1, 2, 3], "scale": [4, 5, 6] }, { "name": "Body", "children": [1, 3] }, {})";
	file.scene_nodes = "[2]";

	const l3d::Model model = test.Load(file);

	ASSERT_EQ(model.nodes.size(), 4u);
	EXPECT_EQ(model.nodes[0].name, "Body");
	EXPECT_FALSE(model.nodes[0].parent.has_value());
	EXPECT_EQ(model.nodes[1].name, "Arm");
	EXPECT_EQ(model.nodes[1].parent, 0u);
	EXPECT_EQ(model.nodes[1].transform.position, lma::vec3(1.0f, 2.0f, 3.0f));
	EXPECT_EQ(model.nodes[1].transform.scale, lma::vec3(4.0f, 5.0f, 6.0f));
	EXPECT_EQ(model.nodes[2].name, "Hand");
	EXPECT_EQ(model.nodes[2].parent, 1u);
	EXPECT_EQ(model.nodes[3].name, "");
	EXPECT_EQ(model.nodes[3].parent, 0u);
	EXPECT_EQ(model.parts.at(0).node, 2u);
}

TEST(GltfNodes, LoadGltf_GivesWhatAnEngineNeedsForThePose)
{
	GltfTest test{};
	StripFile file{};
	file.AddJointWeights();
	const std::string matrices = file.Add("MAT4", gltf_float, Combine(CreateGltfMatrix({ 0.5f, 0.0f, 0.0f }), CreateGltfMatrix({ -1.0f, 2.0f, 0.0f })));

	/* The second joint is inside of the first one, and comes before it in the file */
	file.skins = R"({ "joints": [1, 0], "inverseBindMatrices": )" + matrices + " }";
	file.nodes = R"({ "translation": [1, 0, 0], "rotation": [0, 0.6, 0, 0.8] }, { "children": [0], "rotation": [0.48, 0, 0.64, 0.6], "scale": [1, 2, 1] }, { "mesh": 0, "skin": 0 })";
	file.scene_nodes = "[1, 2]";

	const l3d::Model model = test.Load(file);

	ASSERT_EQ(model.skins.size(), 1u);
	const l3d::ModelSkin& skin = model.skins[0];
	const std::vector<lma::mat4> world_transforms = GetWorldTransforms(model.nodes);
	ASSERT_EQ(skin.joints, (std::vector<u32>{ 0, 1 }));
	ASSERT_EQ(skin.joint_matrices.size(), 2u);
	EXPECT_EQ(skin.inverse_bind_matrices.at(1), Move({ -1.0f, 2.0f, 0.0f }));
	for (size_t i = 0; i < 2; i++)
	{
		ExpectNear(world_transforms.at(skin.joints[i]) * skin.inverse_bind_matrices.at(i), skin.joint_matrices[i]);
	}
	EXPECT_EQ(model.nodes[0].transform.rotation.ToVector(), lma::vec4(0.6f, 0.48f, 0.0f, 0.64f));
}

struct NodeMatrix
{
	std::string name{};
	l3d::Transform transform{};

	friend void PrintTo(const NodeMatrix& matrix, std::ostream* stream) { *stream << matrix.name; }
};

class GltfNodeMatrix : public testing::TestWithParam<NodeMatrix>
{
};

/* The turns are halfway around for some axis, which leaves the first component of the rotation at 0 */
INSTANTIATE_TEST_SUITE_P(, GltfNodeMatrix, testing::Values(
	NodeMatrix{ "Moved", { .position = { 1.0f, 2.0f, 3.0f } } },
	NodeMatrix{ "TurnedAndScaled", { .rotation = lma::quat(0.8f, 0.0f, -0.6f, 0.0f), .scale = { 2.0f, 0.5f, 3.0f } } },
	NodeMatrix{ "HalfATurnAroundX", { .rotation = lma::quat(0.0f, 1.0f, 0.0f, 0.0f) } },
	NodeMatrix{ "HalfATurnAroundY", { .rotation = lma::quat(0.0f, 0.0f, 1.0f, 0.0f) } },
	NodeMatrix{ "HalfATurnAroundZ", { .rotation = lma::quat(0.0f, 0.0f, 0.0f, 1.0f) } },
	NodeMatrix{ "HalfATurnAroundADiagonal", { .rotation = lma::quat(0.0f, 0.48f, -0.6f, 0.64f) } },
	NodeMatrix{ "Mirrored", { .rotation = lma::quat(0.5f, 0.5f, -0.5f, 0.5f), .scale = { 1.0f, -2.0f, 1.0f } } },
	NodeMatrix{ "Flat", { .scale = { 1.0f, 0.0f, 2.0f } } }),
	[](const testing::TestParamInfo<NodeMatrix>& test) { return test.param.name; });

TEST_P(GltfNodeMatrix, LoadGltf_SplitsItIntoATransform)
{
	GltfTest test{};
	const lma::mat4 matrix = GetParam().transform.ToMatrix();
	StripFile file{};
	std::string columns{};
	for (int i = 0; i < 16; i++)
	{
		columns += (i > 0 ? ", " : "") + std::to_string(matrix[4 * (i % 4) + i / 4]);
	}
	file.nodes = R"({ "matrix": [)" + columns + "] }";
	file.scene_nodes = "[0]";

	const l3d::Model model = test.Load(file);

	ExpectNear(model.nodes.at(0).transform.ToMatrix(), matrix);
}

TEST(GltfAnimation, LoadGltf_ReadsKeyframes)
{
	GltfTest test{};
	StripFile file{};
	file.AddSkin();
	const std::string times = file.Add("SCALAR", gltf_float, std::vector<float>{ 0.5f, 1.0f, 2.5f });
	file.AddAnimation("translation", "LINEAR", times, file.Add("VEC3", gltf_float, std::vector<float>{ 1, 2, 3, 4, 5, 6, 7, 8, 9 }));

	const l3d::Model model = test.Load(file);

	ASSERT_EQ(model.animations.size(), 1u);
	const l3d::ModelAnimation& animation = model.animations[0];
	EXPECT_EQ(animation.name, "Wave");
	EXPECT_EQ(animation.duration, 2.5f);
	ASSERT_EQ(animation.nodes.size(), 1u);
	EXPECT_EQ(animation.nodes[0].node, 0u);
	const l3d::Keyframes<lma::vec3>& positions = animation.nodes[0].positions;
	EXPECT_EQ(positions.interpolation, l3d::Interpolation::Linear);
	EXPECT_EQ(positions.times, (std::vector<float>{ 0.5f, 1.0f, 2.5f }));
	EXPECT_EQ(positions.values, (std::vector<lma::vec3>{ { 1.0f, 2.0f, 3.0f }, { 4.0f, 5.0f, 6.0f }, { 7.0f, 8.0f, 9.0f } }));
	EXPECT_TRUE(positions.in_tangents.empty());
	EXPECT_TRUE(positions.out_tangents.empty());
	EXPECT_TRUE(animation.nodes[0].rotations.times.empty());
	EXPECT_TRUE(animation.nodes[0].scales.times.empty());
}

TEST(GltfAnimation, LoadGltf_ReadsRotationsInTheOrderOfLutraMath)
{
	GltfTest test{};
	StripFile file{};
	file.AddSkin();
	const std::string times = file.Add("SCALAR", gltf_float, std::vector<float>{ 0.0f, 1.0f });
	const std::vector<int16_t> values = { 0, 0, 0, 32767, -32767, 0, 0, 0 };
	file.AddAnimation("rotation", "STEP", times, file.Add("VEC4", gltf_s16, values, true));

	const l3d::Keyframes<lma::quat> rotations = test.Load(file).animations.at(0).nodes.at(0).rotations;

	EXPECT_EQ(rotations.interpolation, l3d::Interpolation::Step);
	ASSERT_EQ(rotations.values.size(), 2u);
	EXPECT_EQ(rotations.values[0].ToVector(), lma::vec4(1.0f, 0.0f, 0.0f, 0.0f));
	EXPECT_EQ(rotations.values[1].ToVector(), lma::vec4(0.0f, -1.0f, 0.0f, 0.0f));
}

TEST(GltfAnimation, LoadGltf_SplitsCubicSplinesIntoValuesAndTangents)
{
	GltfTest test{};
	StripFile file{};
	file.AddSkin();
	const std::string times = file.Add("SCALAR", gltf_float, std::vector<float>{ 0.0f, 1.0f });
	file.AddAnimation("scale", "CUBICSPLINE", times, file.Add("VEC3", gltf_float, std::vector<float>{ 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5, 5, 6, 6, 6 }));

	const l3d::Keyframes<lma::vec3> scales = test.Load(file).animations.at(0).nodes.at(0).scales;

	const auto create_vectors = [](float first, float second) { return std::vector<lma::vec3>{ { first, first, first }, { second, second, second } }; };
	EXPECT_EQ(scales.interpolation, l3d::Interpolation::CubicSpline);
	EXPECT_EQ(scales.in_tangents, create_vectors(1.0f, 4.0f));
	EXPECT_EQ(scales.values, create_vectors(2.0f, 5.0f));
	EXPECT_EQ(scales.out_tangents, create_vectors(3.0f, 6.0f));
}

TEST(GltfAnimation, LoadGltf_CollectsTheChannelsOfEachNode)
{
	/* The second node in the file is the first one in the model */
	GltfTest test{};
	StripFile file{};
	const std::string short_times = file.Add("SCALAR", gltf_float, std::vector<float>{ 0.0f, 1.0f });
	const std::string long_times = file.Add("SCALAR", gltf_float, std::vector<float>{ 0.0f, 3.0f });
	const std::string vectors = file.Add("VEC3", gltf_float, std::vector<float>{ 1, 2, 3, 4, 5, 6 });
	file.nodes = R"({ "name": "Child", "mesh": 0 }, { "name": "Parent", "children": [0] })";
	file.scene_nodes = "[1]";
	file.animations = R"({ "channels": [
			{ "sampler": 0, "target": { "node": 0, "path": "scale" } },
			{ "sampler": 1, "target": { "node": 1, "path": "translation" } },
			{ "sampler": 0, "target": { "node": 0, "path": "translation" } },
			{ "sampler": 0, "target": { "path": "translation" } }],
		"samplers": [{ "input": )" + short_times + R"(, "output": )" + vectors + R"( }, { "input": )" + long_times + R"(, "output": )" + vectors + " }] }";

	const l3d::ModelAnimation animation = test.Load(file).animations.at(0);

	EXPECT_EQ(animation.name, "");
	EXPECT_EQ(animation.duration, 3.0f);
	ASSERT_EQ(animation.nodes.size(), 2u);
	EXPECT_EQ(animation.nodes[0].node, 0u);
	EXPECT_EQ(animation.nodes[0].positions.times.size(), 2u);
	EXPECT_TRUE(animation.nodes[0].scales.times.empty());
	EXPECT_EQ(animation.nodes[1].node, 1u);
	EXPECT_EQ(animation.nodes[1].positions.times.size(), 2u);
	EXPECT_EQ(animation.nodes[1].scales.times.size(), 2u);
}

struct BrokenMotion
{
	std::string name{};
	void (*break_file)(StripFile& file){};
	std::string expected_error{};

	friend void PrintTo(const BrokenMotion& motion, std::ostream* stream) { *stream << motion.name; }
};

class GltfMotionWithAnError : public testing::TestWithParam<BrokenMotion>
{
};

TEST_P(GltfMotionWithAnError, LoadGltf_SaysWhatIsWrong)
{
	GltfTest test{};
	StripFile file{};
	GetParam().break_file(file);

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(test.folder));

	EXPECT_FALSE(result.model.has_value());
	EXPECT_NE(result.error.find(GetParam().expected_error), std::string::npos) << result.error;
}

static const std::string wrong_keyframes = "keyframes that could not be read, or that are not in order";

INSTANTIATE_TEST_SUITE_P(, GltfMotionWithAnError, testing::Values(
	BrokenMotion{ "JointThatIsNotInTheSkin", [](StripFile& file)
		{
			file.AddJointWeights();
			file.skins = R"({ "joints": [0] })";
		}, "follows a joint that is not in the skin" },
	BrokenMotion{ "TooFewInverseBindMatrices", [](StripFile& file)
		{
			file.AddJointWeights();
			file.skins = R"({ "joints": [0, 1], "inverseBindMatrices": )" + file.Add("MAT4", gltf_float, CreateGltfMatrix({})) + " }";
		}, "without an inverse bind matrix for each joint" },
	BrokenMotion{ "InverseBindMatricesOfAnotherType", [](StripFile& file)
		{
			file.AddJointWeights();
			file.skins = R"({ "joints": [0, 1], "inverseBindMatrices": )" + file.Add("VEC4", gltf_float, std::vector<float>(32)) + " }";
		}, "without an inverse bind matrix for each joint" },
	BrokenMotion{ "WeightsOfAnotherType", [](StripFile& file)
		{
			file.AddJointWeights(file.Add("VEC4", gltf_u8, strip_joints), file.Add("VEC3", gltf_float, std::vector<float>(18)));
			file.skins = R"({ "joints": [0, 1] })";
		}, "The joints and weights of a mesh could not be read" },
	BrokenMotion{ "InfiniteWeights", [](StripFile& file)
		{
			file.AddJointWeights(file.Add("VEC4", gltf_u8, strip_joints), file.Add("VEC4", gltf_float, std::vector<float>(24, std::numeric_limits<float>::infinity())));
			file.skins = R"({ "joints": [0, 1] })";
		}, "a weight of a joint that is not a number, or infinite" },
	BrokenMotion{ "JointsThatAreNotIntegers", [](StripFile& file)
		{
			file.AddJointWeights(file.Add("VEC4", gltf_float, std::vector<float>(24, -1.0f)), file.Add("VEC4", gltf_float, strip_weights));
			file.skins = R"({ "joints": [0, 1] })";
		}, "The joints and weights of a mesh could not be read" },
	BrokenMotion{ "TimesThatGoBack", [](StripFile& file)
		{
			file.AddSkin();
			const std::string times = file.Add("SCALAR", gltf_float, std::vector<float>{ 1.0f, 0.5f });
			file.AddAnimation("translation", "LINEAR", times, file.Add("VEC3", gltf_float, std::vector<float>(6)));
		}, wrong_keyframes },
	BrokenMotion{ "RotationsWithThreeComponents", [](StripFile& file)
		{
			file.AddSkin();
			const std::string times = file.Add("SCALAR", gltf_float, std::vector<float>{ 0.0f, 1.0f });
			file.AddAnimation("rotation", "LINEAR", times, file.Add("VEC3", gltf_float, std::vector<float>(6)));
		}, wrong_keyframes }),
	[](const testing::TestParamInfo<BrokenMotion>& test) { return test.param.name; });
