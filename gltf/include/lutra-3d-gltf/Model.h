#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/Transform.h>
#include <lutra-math/Matrix.h>
#include <lutra-math/Quaternion.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>
#include <optional>
#include <string>
#include <vector>

namespace l3d
{
	/* Something that can move, such as a part or a joint. Its children move along with it. */
	struct ModelNode
	{
		std::string name{};

		/* Always comes before its children */
		std::optional<u32> parent{};

		/* Relative to the parent */
		Transform transform{};
	};

	/* An instance that can be added to the scene */
	struct ModelPart
	{
		MeshHandle mesh{};
		MaterialHandle material{};

		/* From the mesh to the model, which is the transforms of the node and those that it is inside of */
		lma::mat4 transform{ Transform{}.ToMatrix() };
		u32 node{};

		/* The joints of the skin decide where the part is, so its transform does nothing. The node does not matter either. */
		std::optional<u32> skin{};
	};

	/* What the joints are that move the vertices of a part */
	struct ModelSkin
	{
		/* The index of the node that each joint is */
		std::vector<u32> joints{};

		/* From the mesh to each joint. The matrices for Scene::SetPose are those from the joints to the model times these. */
		std::vector<lma::mat4> inverse_bind_matrices{};

		/* The pose that the nodes have in the file, for Scene::SetPose */
		std::vector<lma::mat4> joint_matrices{};
	};

	enum class Interpolation
	{
		/* Each value lasts until the next one */
		Step,

		Linear,

		/* A cubic Hermite spline, which also has tangents */
		CubicSpline,
	};

	/* The value lasts before the first and after the last time */
	template <typename Value>
	struct Keyframes
	{
		Interpolation interpolation{ Interpolation::Linear };

		/* In seconds. None is less than the one before it. */
		std::vector<float> times{};

		/* One for each time. Rotations have a length of 1, and can be on the opposite side of those next to them, which is the
		   same rotation. */
		std::vector<Value> values{};

		/* How much the value changes per second when it gets to each time and when it leaves it, only for CubicSpline */
		std::vector<Value> in_tangents{};
		std::vector<Value> out_tangents{};
	};

	/* Replaces parts of ModelNode::transform. Those without keyframes stay as they are. */
	struct NodeAnimation
	{
		u32 node{};
		Keyframes<lma::vec3> positions{};
		Keyframes<lma::quat> rotations{};
		Keyframes<lma::vec3> scales{};
	};

	struct ModelAnimation
	{
		std::string name{};

		/* The last time of all the keyframes */
		float duration{};

		/* Each node once */
		std::vector<NodeAnimation> nodes{};
	};

	/* What a file added to a scene, and what it takes to move it. Nothing is visible until there are instances of the parts. */
	struct Model
	{
		std::vector<ModelPart> parts{};

		std::vector<TextureHandle> textures{};
		std::vector<MaterialHandle> materials{};
		std::vector<MeshHandle> meshes{};

		std::vector<ModelNode> nodes{};
		std::vector<ModelSkin> skins{};
		std::vector<ModelAnimation> animations{};

		/* The corners of a box around all the parts, as they are in the file. Animations can move them out of it. */
		lma::vec3 lower_corner{};
		lma::vec3 upper_corner{};
	};
}
