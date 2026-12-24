#include <lutra-3d/internal/Skinning.h>
#include <lutra-3d/internal/BoxAround.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

#include "shaders/PushConstants.h"
#include "shaders/Skinning.cs.h"

namespace l3d
{
	static constexpr u64 initial_joint_weights_count = 1 << 12;
	static constexpr u64 initial_joint_count = 1 << 10;

	Skinning::Skinning(lgx::GraphicsContext& ctx)
		: joint_weight_buffer(ctx, initial_joint_weights_count * sizeof(gpu::JointWeights), lgx::ResourceUsage::ShaderRead)
		, joint_buffer(ctx, initial_joint_count * sizeof(gpu::Transform), lgx::ResourceUsage::ShaderRead)
		, pipeline(ctx, {
			.cs_code = Skinning_cs,
			.push_constant_size = sizeof(gpu::SkinningConstants),
		})
	{
	}

	static bool are_valid(const JointWeights& joint_weights)
	{
		constexpr float largest_error = 1e-3f;
		float sum = 0.0f;
		for (const float weight : joint_weights.weights)
		{
			sum += weight;
		}
		return std::ranges::min(joint_weights.weights) >= 0.0f && std::abs(sum - 1.0f) <= largest_error;
	}

	void Skinning::AddMesh(u32 mesh_index, u32 first_vertex, std::span<const Vertex> vertices, std::span<const JointWeights> joint_weights)
	{
		assert(joint_weights.size() == vertices.size());
		assert(std::ranges::all_of(joint_weights, are_valid));

		Mesh mesh{
			.first_vertex = first_vertex,
			.vertex_count = static_cast<u32>(vertices.size()),
			.first_joint_weights = static_cast<u32>(joint_weight_ranges.Allocate(vertices.size())),
		};
		mesh.pending_joint_weights.resize(vertices.size());

		std::map<u32, BoxAround> boxes_by_joint{};
		for (size_t vertex = 0; vertex < vertices.size(); vertex++)
		{
			for (int i = 0; i < 4; i++)
			{
				const u32 joint = joint_weights[vertex].joints[i];
				const float weight = joint_weights[vertex].weights[i];
				if (weight > 0.0f)
				{
					mesh.pending_joint_weights[vertex].joints[i] = joint;
					mesh.pending_joint_weights[vertex].weights[i] = weight;
					boxes_by_joint[joint].Add(vertices[vertex].position);
				}
			}
		}

		for (const auto& [joint, box] : boxes_by_joint)
		{
			mesh.joint_boxes.push_back({ .joint = joint, .box = box.ToBox() });
			mesh.joint_count = joint + 1;
		}

		meshes[mesh_index] = std::move(mesh);
		are_joint_weights_pending = true;
	}

	void Skinning::RemoveMesh(u32 mesh_index)
	{
		const Mesh& mesh = meshes.at(mesh_index);
		joint_weight_ranges.Free(mesh.first_joint_weights, mesh.vertex_count);
		meshes.erase(mesh_index);
	}

	void Skinning::AddInstance(u32 instance_index, u32 mesh_index, u32 first_vertex)
	{
		const gpu::Transform identity{ .rows = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } } };
		instances[instance_index] = {
			.mesh_index = mesh_index,
			.first_vertex = first_vertex,
			.joints = std::vector<gpu::Transform>(GetJointCount(mesh_index), identity),
		};
	}

	void Skinning::RemoveInstance(u32 instance_index)
	{
		instances.erase(instance_index);
	}

	void Skinning::SetPose(u32 instance_index, std::vector<gpu::Transform> joints)
	{
		Instance& instance = instances.at(instance_index);
		assert(joints.size() == GetJointCount(instance.mesh_index));

		instance.joints = std::move(joints);
		instance.is_pose_outdated = true;
	}

	static gpu::Box transform_box(const gpu::Transform& transform, const gpu::Box& box)
	{
		gpu::Box transformed{};
		for (int axis = 0; axis < 3; axis++)
		{
			const lma::vec4& row = transform.rows[axis];
			transformed.center[axis] = row.x() * box.center.x() + row.y() * box.center.y() + row.z() * box.center.z() + row.w();
			transformed.half_size[axis] = std::abs(row.x()) * box.half_size.x() + std::abs(row.y()) * box.half_size.y() + std::abs(row.z()) * box.half_size.z();
		}
		return transformed;
	}

	/* Each vertex ends up between where the joints that it follows take it, so it is always inside of a box around all of
	   the moved boxes */
	gpu::Box Skinning::GetBoxAroundPose(const Mesh& mesh, std::span<const gpu::Transform> joints)
	{
		BoxAround box_around{};
		for (const JointBox& joint_box : mesh.joint_boxes)
		{
			box_around.Add(transform_box(joints[joint_box.joint], joint_box.box));
		}
		return box_around.ToBox();
	}

	void Skinning::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, lgx::Buffer& vertex_buffer)
	{
		UploadJointWeights(ctx, cmd_buf);

		std::vector<gpu::Transform> joints{};
		std::vector<gpu::SkinningConstants> dispatches{};
		for (auto& [instance_index, instance] : instances)
		{
			if (!instance.is_pose_outdated && !instance.is_previous_outdated)
			{
				continue;
			}

			const Mesh& mesh = meshes.at(instance.mesh_index);
			dispatches.push_back({
				.first_joint = static_cast<u32>(joints.size()),
				.first_joint_weights = mesh.first_joint_weights,
				.first_mesh_vertex = mesh.first_vertex,
				.first_vertex = instance.first_vertex,
				.vertex_count = mesh.vertex_count,
				.has_last_image = instance.was_uploaded ? 1u : 0u,
			});
			joints.insert(joints.end(), instance.joints.begin(), instance.joints.end());

			instance.box = GetBoxAroundPose(mesh, instance.joints);
			instance.is_previous_outdated = instance.is_pose_outdated && instance.was_uploaded;
			instance.is_pose_outdated = false;
			instance.was_uploaded = true;
		}
		if (dispatches.empty())
		{
			return;
		}

		const u64 joints_size = joints.size() * sizeof(gpu::Transform);
		joint_buffer.BeginWrites(ctx, cmd_buf, joints_size);
		joint_buffer.Write(cmd_buf, joints.data(), joints_size, 0);
		joint_buffer.EndWrites(cmd_buf);

		/* No barriers between the dispatches, since each writes to the vertices of another instance */
		cmd_buf.Barrier(vertex_buffer, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeReadWrite);
		cmd_buf.BindPipeline(pipeline);
		for (gpu::SkinningConstants& constants : dispatches)
		{
			constants.vertex_buffer = vertex_buffer.Index();
			constants.joint_weight_buffer = joint_weight_buffer.Current().Index();
			constants.joint_buffer = joint_buffer.Current().Index();
			cmd_buf.PushConstants(&constants, sizeof(constants));
			cmd_buf.Dispatch((constants.vertex_count + gpu::skinning_group_size - 1) / gpu::skinning_group_size, 1, 1);
		}
		cmd_buf.Barrier(vertex_buffer, lgx::ResourceUsage::ComputeReadWrite, lgx::ResourceUsage::ShaderRead);
	}

	void Skinning::UploadJointWeights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (!are_joint_weights_pending)
		{
			return;
		}
		are_joint_weights_pending = false;

		joint_weight_buffer.BeginWrites(ctx, cmd_buf, joint_weight_ranges.Capacity() * sizeof(gpu::JointWeights));
		for (auto& [mesh_index, mesh] : meshes)
		{
			if (!mesh.pending_joint_weights.empty())
			{
				joint_weight_buffer.Write(cmd_buf, mesh.pending_joint_weights.data(), mesh.vertex_count * sizeof(gpu::JointWeights), mesh.first_joint_weights * sizeof(gpu::JointWeights));
				mesh.pending_joint_weights = {};
			}
		}
		joint_weight_buffer.EndWrites(cmd_buf);
	}

	bool Skinning::HasOutgrownBuffer() const
	{
		return joint_weight_buffer.HasOutgrownBuffer() || joint_buffer.HasOutgrownBuffer();
	}

	void Skinning::DestroyOutgrownBuffers()
	{
		joint_weight_buffer.DestroyOutgrownBuffer();
		joint_buffer.DestroyOutgrownBuffer();
	}
}
