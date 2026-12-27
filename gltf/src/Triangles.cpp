#include <lutra-3d-gltf/internal/Triangles.h>
#include <algorithm>
#include <array>
#include <bit>
#include <map>

namespace l3d
{
	/* The position, texture coordinates, joints and weights. They are compared as bits, since floats that are not numbers have
	   no order. */
	using VertexKey = std::array<u32, 13>;

	static VertexKey create_key(const Triangles& triangles, u32 vertex_index)
	{
		const Vertex& vertex = triangles.vertices[vertex_index];
		const JointWeights joint_weights = triangles.joint_weights.empty() ? JointWeights{} : triangles.joint_weights[vertex_index];
		const auto to_bits = [](float value) { return std::bit_cast<u32>(value); };

		VertexKey key{ to_bits(vertex.position.x()), to_bits(vertex.position.y()), to_bits(vertex.position.z()), to_bits(vertex.texture_coordinates.x()), to_bits(vertex.texture_coordinates.y()) };
		const auto weights_begin = std::ranges::copy(joint_weights.joints, key.begin() + 5).out;
		std::ranges::transform(joint_weights.weights, weights_begin, to_bits);
		return key;
	}

	Triangles MergeVertices(const Triangles& triangles)
	{
		Triangles merged{};
		std::map<VertexKey, u32> merged_indices{};
		for (const u32 index : triangles.indices)
		{
			const auto [merged_index, is_first] = merged_indices.try_emplace(create_key(triangles, index), static_cast<u32>(merged.vertices.size()));
			if (is_first)
			{
				merged.vertices.push_back(triangles.vertices[index]);
				if (!triangles.joint_weights.empty())
				{
					merged.joint_weights.push_back(triangles.joint_weights[index]);
				}
			}
			merged.indices.push_back(merged_index->second);
		}
		return merged;
	}
}
