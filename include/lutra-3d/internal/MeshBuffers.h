#pragma once
#include <lutra-3d/Vertex.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/RangeAllocator.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-gfx/Buffer.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <span>
#include <vector>

namespace l3d
{
	/* The vertices and indices of all the meshes in a scene, which share the same buffers. Skinned instances have vertices of
	   their own in them too. */
	class MeshBuffers
	{
	public:
		explicit MeshBuffers(lgx::GraphicsContext& ctx);

		/* Where a mesh is in the buffers, and the box around it */
		struct Mesh
		{
			u64 first_vertex{};
			u32 vertex_count{};
			u64 first_index{};
			u32 index_count{};
			gpu::Box box{};
		};
		Mesh Add(std::span<const Vertex> vertices, std::span<const u32> indices);
		void Remove(const Mesh& mesh);

		/* Room for vertices that something else writes. Returns the first one. */
		u64 AllocateVertices(u64 count) { return vertex_ranges.Allocate(count); }
		void FreeVertices(u64 first_vertex, u64 count) { vertex_ranges.Free(first_vertex, count); }

		void Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired);

		/* A gpu::VertexPosition and a gpu::VertexAttributes for each vertex, both used for ShaderRead */
		lgx::Buffer& Positions() { return position_buffer.Current(); }
		lgx::Buffer& Attributes() { return attribute_buffer.Current(); }

		/* 32 bits each, used for IndexRead */
		lgx::Buffer& Indices() { return index_buffer.Current(); }

	private:
		struct MeshUpload
		{
			u64 first_vertex{};
			u64 first_index{};
			std::vector<gpu::VertexPosition> positions{};
			std::vector<gpu::VertexAttributes> attributes{};
			std::vector<u32> indices{};
		};

		RangeAllocator vertex_ranges{};
		RangeAllocator index_ranges{};
		std::vector<MeshUpload> pending_meshes{};

		GrowingBuffer position_buffer;
		GrowingBuffer attribute_buffer;
		GrowingBuffer index_buffer;
	};
}
