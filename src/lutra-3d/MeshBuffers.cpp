#include <lutra-3d/internal/MeshBuffers.h>
#include <lutra-3d/internal/BoxAround.h>
#include <lutra-3d/internal/FatalError.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace l3d
{
	static constexpr u64 initial_vertex_count = 1 << 16;
	static constexpr u64 initial_index_count = 1 << 18;

	MeshBuffers::MeshBuffers(lgx::GraphicsContext& ctx)
		: position_buffer(ctx, initial_vertex_count * sizeof(gpu::VertexPosition), lgx::ResourceUsage::ShaderRead)
		, attribute_buffer(ctx, initial_vertex_count * sizeof(gpu::VertexAttributes), lgx::ResourceUsage::ShaderRead)
		, index_buffer(ctx, initial_index_count * sizeof(u32), lgx::ResourceUsage::IndexRead)
	{
	}

	/* Rounds without std::lround, which is a slow function call for every vertex */
	static u32 pack_snorm16(float value)
	{
		constexpr float largest_snorm16 = 32767.0f;
		const float scaled = std::clamp(value, -1.0f, 1.0f) * largest_snorm16;
		return static_cast<u16>(static_cast<s16>(scaled + std::copysign(0.5f, scaled)));
	}

	/* Two 16 bit coordinates on an octahedron that is folded out into a square. DecodeOctahedral of Octahedral.hlsli is
	   the opposite. */
	static u32 pack_octahedral(const lma::vec3& normal)
	{
		const lma::vec3 on_octahedron = normal / (std::abs(normal.x()) + std::abs(normal.y()) + std::abs(normal.z()));
		float x = on_octahedron.x();
		float y = on_octahedron.y();
		if (on_octahedron.z() < 0.0f)
		{
			x = std::copysign(1.0f - std::abs(on_octahedron.y()), on_octahedron.x());
			y = std::copysign(1.0f - std::abs(on_octahedron.x()), on_octahedron.y());
		}
		return pack_snorm16(x) | (pack_snorm16(y) << 16);
	}

	MeshBuffers::Mesh MeshBuffers::Add(std::span<const Vertex> vertices, std::span<const u32> indices)
	{
		Require(!indices.empty() && indices.size() % 3 == 0, "The indices of a mesh do not make up triangles");
		Require(std::ranges::max(indices) < vertices.size(), "A mesh has an index without a vertex");

		MeshUpload upload{};
		BoxAround box_around{};
		upload.positions.reserve(vertices.size());
		upload.attributes.reserve(vertices.size());
		for (const Vertex& vertex : vertices)
		{
			const lma::vec3& position = vertex.position;
			upload.positions.push_back({ .coordinates = { position.x(), position.y(), position.z() } });
			upload.attributes.push_back({
				.octahedral_normal = pack_octahedral(vertex.normal),
				.texture_coordinates = { vertex.texture_coordinates.x(), vertex.texture_coordinates.y() },
			});
			box_around.Add(position);
		}

		/* LutraGFX sees the triangles that go clockwise as the front */
		upload.indices.assign(indices.begin(), indices.end());
		for (size_t i = 0; i < upload.indices.size(); i += 3)
		{
			std::swap(upload.indices[i + 1], upload.indices[i + 2]);
		}

		const Mesh mesh{
			.first_vertex = vertex_ranges.Allocate(vertices.size()),
			.vertex_count = static_cast<u32>(vertices.size()),
			.first_index = index_ranges.Allocate(indices.size()),
			.index_count = static_cast<u32>(indices.size()),
			.box = box_around.ToBox(),
		};
		upload.first_vertex = mesh.first_vertex;
		upload.first_index = mesh.first_index;
		pending_meshes.push_back(std::move(upload));
		return mesh;
	}

	void MeshBuffers::Remove(const Mesh& mesh)
	{
		vertex_ranges.Free(mesh.first_vertex, mesh.vertex_count);
		index_ranges.Free(mesh.first_index, mesh.index_count);
		std::erase_if(pending_meshes, [&mesh](const MeshUpload& upload) { return upload.first_vertex == mesh.first_vertex; });
	}

	void MeshBuffers::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired)
	{
		/* Skinned instances need room for their vertices too, without an upload */
		const u64 positions_size = vertex_ranges.Capacity() * sizeof(gpu::VertexPosition);
		const u64 attributes_size = vertex_ranges.Capacity() * sizeof(gpu::VertexAttributes);
		const bool has_room = positions_size <= Positions().Size() && attributes_size <= Attributes().Size();
		if (pending_meshes.empty() && has_room)
		{
			return;
		}

		position_buffer.BeginWrites(ctx, cmd_buf, retired, positions_size);
		attribute_buffer.BeginWrites(ctx, cmd_buf, retired, attributes_size);
		index_buffer.BeginWrites(ctx, cmd_buf, retired, index_ranges.Capacity() * sizeof(u32));
		for (const MeshUpload& upload : pending_meshes)
		{
			position_buffer.Write(cmd_buf, upload.positions.data(), upload.positions.size() * sizeof(gpu::VertexPosition), upload.first_vertex * sizeof(gpu::VertexPosition));
			attribute_buffer.Write(cmd_buf, upload.attributes.data(), upload.attributes.size() * sizeof(gpu::VertexAttributes), upload.first_vertex * sizeof(gpu::VertexAttributes));
			index_buffer.Write(cmd_buf, upload.indices.data(), upload.indices.size() * sizeof(u32), upload.first_index * sizeof(u32));
		}
		position_buffer.EndWrites(cmd_buf);
		attribute_buffer.EndWrites(cmd_buf);
		index_buffer.EndWrites(cmd_buf);

		pending_meshes.clear();
	}
}
