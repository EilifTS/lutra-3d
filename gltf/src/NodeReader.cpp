#include "NodeReader.h"
#include "Accessors.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace l3d
{
	/* glTF stores the columns after each other */
	static lma::mat4 create_matrix(const std::array<float, 16>& columns)
	{
		lma::mat4 matrix{};
		for (int row = 0; row < 4; row++)
		{
			for (int column = 0; column < 4; column++)
			{
				matrix[4 * row + column] = columns[4 * column + row];
			}
		}
		return matrix;
	}

	lma::mat4 GetTransform(const cgltf_node& node)
	{
		std::array<float, 16> columns{};
		cgltf_node_transform_world(&node, columns.data());
		return create_matrix(columns);
	}

	NodeReader::NodeReader(const cgltf_data& file)
	{
		for (size_t i = 0; i < file.nodes_count; i++)
		{
			if (file.nodes[i].parent == nullptr)
			{
				AddWithChildren(file.nodes[i]);
			}
		}
	}

	void NodeReader::AddWithChildren(const cgltf_node& node)
	{
		indices[&node] = static_cast<u32>(nodes.size());
		nodes.push_back(&node);
		for (size_t i = 0; i < node.children_count; i++)
		{
			AddWithChildren(*node.children[i]);
		}
	}

	/* From x, y, z, w to the order of LutraMath, which has w first */
	static lma::quat create_quaternion(const lma::vec4& xyzw)
	{
		return lma::quat(xyzw.w(), xyzw.x(), xyzw.y(), xyzw.z());
	}

	/* The columns have to be perpendicular to each other, right-handed and have a length of 1 */
	static lma::quat create_quaternion(const lma::vec3& x, const lma::vec3& y, const lma::vec3& z)
	{
		/* These are 4 times the products of each pair of components, so that every row is the quaternion times one of its
		   components. The row of the largest component is the most precise. */
		const std::array<lma::vec4, 4> rows = {
			lma::vec4(1.0f + x.x() + y.y() + z.z(), y.z() - z.y(), z.x() - x.z(), x.y() - y.x()),
			lma::vec4(y.z() - z.y(), 1.0f + x.x() - y.y() - z.z(), x.y() + y.x(), z.x() + x.z()),
			lma::vec4(z.x() - x.z(), x.y() + y.x(), 1.0f - x.x() + y.y() - z.z(), y.z() + z.y()),
			lma::vec4(x.y() - y.x(), z.x() + x.z(), y.z() + z.y(), 1.0f - x.x() - y.y() + z.z()),
		};
		int largest = 0;
		for (int i = 1; i < 4; i++)
		{
			if (rows[i][i] > rows[largest][largest])
			{
				largest = i;
			}
		}
		return lma::quat(rows[largest].GetNormalized());
	}

	/* The matrices of nodes have to be made of a position, rotation and scale */
	static Transform split_matrix(const float* columns)
	{
		lma::vec3 x{ columns[0], columns[1], columns[2] };
		const lma::vec3 y{ columns[4], columns[5], columns[6] };
		const lma::vec3 z{ columns[8], columns[9], columns[10] };
		Transform transform{
			.position = { columns[12], columns[13], columns[14] },
			.scale = { std::sqrt(lma::vec3::Dot(x, x)), std::sqrt(lma::vec3::Dot(y, y)), std::sqrt(lma::vec3::Dot(z, z)) },
		};

		const bool is_mirroring = lma::vec3::Dot(x, lma::vec3::Cross(y, z)) < 0.0f;
		if (is_mirroring)
		{
			transform.scale[0] = -transform.scale[0];
		}

		/* What is scaled to nothing looks the same with any rotation */
		const bool has_rotation = transform.scale.x() != 0.0f && transform.scale.y() != 0.0f && transform.scale.z() != 0.0f;
		if (has_rotation)
		{
			transform.rotation = create_quaternion(x / transform.scale.x(), y / transform.scale.y(), z / transform.scale.z());
		}
		return transform;
	}

	static Transform get_local_transform(const cgltf_node& node)
	{
		if (node.has_matrix)
		{
			return split_matrix(node.matrix);
		}
		return {
			.position = { node.translation[0], node.translation[1], node.translation[2] },
			.rotation = create_quaternion(lma::vec4(node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3])),
			.scale = { node.scale[0], node.scale[1], node.scale[2] },
		};
	}

	static std::string get_name(const char* name)
	{
		return name != nullptr ? name : "";
	}

	std::vector<ModelNode> NodeReader::ReadNodes() const
	{
		std::vector<ModelNode> model_nodes{};
		for (const cgltf_node* const node : nodes)
		{
			ModelNode& model_node = model_nodes.emplace_back();
			model_node.name = get_name(node->name);
			model_node.transform = get_local_transform(*node);
			if (node->parent != nullptr)
			{
				model_node.parent = GetIndex(*node->parent);
			}
		}
		return model_nodes;
	}

	std::optional<ModelSkin> NodeReader::ReadSkin(const cgltf_skin& skin) const
	{
		ModelSkin model_skin{};
		model_skin.inverse_bind_matrices.resize(skin.joints_count, Transform{}.ToMatrix());
		if (skin.inverse_bind_matrices != nullptr)
		{
			const std::vector<std::array<float, 16>> matrices = ReadElements<std::array<float, 16>>(*skin.inverse_bind_matrices, cgltf_type_mat4);
			if (matrices.size() < skin.joints_count)
			{
				return {};
			}
			std::transform(matrices.begin(), matrices.begin() + skin.joints_count, model_skin.inverse_bind_matrices.begin(), create_matrix);
		}

		for (size_t i = 0; i < skin.joints_count; i++)
		{
			model_skin.joints.push_back(GetIndex(*skin.joints[i]));
			model_skin.joint_matrices.push_back(GetTransform(*skin.joints[i]) * model_skin.inverse_bind_matrices[i]);
		}
		return model_skin;
	}

	static Interpolation get_interpolation(cgltf_interpolation_type interpolation)
	{
		switch (interpolation)
		{
		case cgltf_interpolation_type_step: return Interpolation::Step;
		case cgltf_interpolation_type_cubic_spline: return Interpolation::CubicSpline;
		default: return Interpolation::Linear;
		}
	}

	/* Returns false if they can not be read, or are not in order */
	template <typename Value>
	static bool read_keyframes(const cgltf_animation_sampler& sampler, const std::vector<Value>& elements, Keyframes<Value>& keyframes)
	{
		keyframes = { .interpolation = get_interpolation(sampler.interpolation), .times = ReadElements<float>(*sampler.input, cgltf_type_scalar) };
		const bool has_tangents = keyframes.interpolation == Interpolation::CubicSpline;
		const size_t elements_per_time = has_tangents ? 3 : 1;
		if (keyframes.times.empty() || !std::ranges::is_sorted(keyframes.times) || elements.size() != elements_per_time * keyframes.times.size())
		{
			return false;
		}

		if (!has_tangents)
		{
			keyframes.values = elements;
			return true;
		}
		for (size_t i = 0; i < elements.size(); i += elements_per_time)
		{
			keyframes.in_tangents.push_back(elements[i]);
			keyframes.values.push_back(elements[i + 1]);
			keyframes.out_tangents.push_back(elements[i + 2]);
		}
		return true;
	}

	static bool read_rotations(const cgltf_animation_sampler& sampler, Keyframes<lma::quat>& rotations)
	{
		std::vector<lma::quat> quaternions{};
		for (const lma::vec4& element : ReadElements<lma::vec4>(*sampler.output, cgltf_type_vec4))
		{
			quaternions.push_back(create_quaternion(element));
		}
		return read_keyframes(sampler, quaternions, rotations);
	}

	std::optional<ModelAnimation> NodeReader::ReadAnimation(const cgltf_animation& animation) const
	{
		ModelAnimation model_animation{ .name = get_name(animation.name) };
		std::map<u32, NodeAnimation> animations_by_node{};
		for (size_t i = 0; i < animation.channels_count; i++)
		{
			const cgltf_animation_channel& channel = animation.channels[i];
			const bool moves_a_node = channel.target_node != nullptr && channel.target_path != cgltf_animation_path_type_weights && channel.target_path != cgltf_animation_path_type_invalid;
			if (!moves_a_node)
			{
				continue;
			}

			const u32 node = GetIndex(*channel.target_node);
			NodeAnimation& node_animation = animations_by_node[node];
			node_animation.node = node;

			const cgltf_animation_sampler& sampler = *channel.sampler;
			bool was_read = false;
			if (channel.target_path == cgltf_animation_path_type_rotation)
			{
				was_read = read_rotations(sampler, node_animation.rotations);
			}
			else
			{
				Keyframes<lma::vec3>& keyframes = channel.target_path == cgltf_animation_path_type_translation ? node_animation.positions : node_animation.scales;
				was_read = read_keyframes(sampler, ReadElements<lma::vec3>(*sampler.output, cgltf_type_vec3), keyframes);
			}
			if (!was_read)
			{
				return {};
			}
		}

		for (auto& [node, node_animation] : animations_by_node)
		{
			for (const std::vector<float>* const times : { &node_animation.positions.times, &node_animation.rotations.times, &node_animation.scales.times })
			{
				model_animation.duration = times->empty() ? model_animation.duration : std::max(model_animation.duration, times->back());
			}
			model_animation.nodes.push_back(std::move(node_animation));
		}
		return model_animation;
	}
}
