#pragma once
#include <lutra-3d/JointWeights.h>
#include <lutra-3d/Vertex.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/RangeAllocator.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/ComputePipeline.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <map>
#include <span>
#include <vector>

namespace l3d
{
	/* Moves the vertices of instances with their joints, on the GPU. Each instance has vertices of its own for that in the
	   vertex buffer of the scene, so that everything that draws them can treat them like those of a mesh.

	   The meshes and instances have the indices that they have in the scene. */
	class Skinning
	{
	public:
		explicit Skinning(lgx::GraphicsContext& ctx);

		/* The vertices of an instance in this image are followed by those in the last one */
		static constexpr u32 vertices_per_mesh_vertex = 2;

		/* The first vertex is where the scene has put the vertices in its vertex buffer */
		void AddMesh(u32 mesh_index, u32 first_vertex, std::span<const Vertex> vertices, std::span<const JointWeights> joint_weights);
		void RemoveMesh(u32 mesh_index);

		/* The vertices from the first one on are for the instance, vertices_per_mesh_vertex for each that the mesh has.
		   It looks like the mesh until it gets a pose. */
		void AddInstance(u32 instance_index, u32 mesh_index, u32 first_vertex);
		void RemoveInstance(u32 instance_index);

		/* The number of joints that a pose of the mesh has */
		u32 GetJointCount(u32 mesh_index) const { return meshes.at(mesh_index).joint_count; }

		void SetPose(u32 instance_index, std::vector<gpu::Transform> joints);

		struct Instance
		{
			u32 mesh_index{};
			u32 first_vertex{};
			std::vector<gpu::Transform> joints{};

			/* Around the vertices in the pose of the last Upload */
			gpu::Box box{};

			/* Whether its vertices do not have the pose yet */
			bool is_pose_outdated{ true };

			/* Whether it moved the last time, so that the vertices of the last image are not those of this one */
			bool is_previous_outdated{ false };
			bool was_uploaded{ false };
		};
		const std::map<u32, Instance>& Instances() const { return instances; }

		/* Moves the vertices of the instances whose pose changed. The vertex buffer is used for ShaderRead before and after. */
		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, lgx::Buffer& vertex_buffer);

		/* See GrowingBuffer */
		bool HasOutgrownBuffer() const;
		void DestroyOutgrownBuffers();

	private:
		/* Around the vertices that follow a joint, before it moves */
		struct JointBox
		{
			u32 joint{};
			gpu::Box box{};
		};

		struct Mesh
		{
			u32 first_vertex{};
			u32 vertex_count{};
			u32 first_joint_weights{};
			u32 joint_count{};
			std::vector<JointBox> joint_boxes{};

			/* Empty after the upload */
			std::vector<gpu::JointWeights> pending_joint_weights{};
		};

		static gpu::Box GetBoxAroundPose(const Mesh& mesh, std::span<const gpu::Transform> joints);

		void UploadJointWeights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);

		std::map<u32, Mesh> meshes{};
		std::map<u32, Instance> instances{};
		RangeAllocator joint_weight_ranges{};
		bool are_joint_weights_pending{ false };

		GrowingBuffer joint_weight_buffer;

		/* Those of the instances that move in this image, after each other */
		GrowingBuffer joint_buffer;

		lgx::ComputePipeline pipeline{};
	};
}
