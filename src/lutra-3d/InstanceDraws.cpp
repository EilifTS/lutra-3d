#include <lutra-3d/internal/InstanceDraws.h>

namespace l3d
{
	static constexpr u64 initial_instance_count = 1 << 10;
	static constexpr u64 initial_draw_count = 1 << 8;

	InstanceDraws::InstanceDraws(lgx::GraphicsContext& ctx)
		: candidate_buffer(ctx, initial_instance_count * sizeof(gpu::Candidate), lgx::ResourceUsage::ShaderRead)
		, box_buffer(ctx, initial_draw_count * sizeof(gpu::Box), lgx::ResourceUsage::ShaderRead)
		, empty_argument_buffer(ctx, initial_draw_count * sizeof(lgx::DrawIndexedArguments), lgx::ResourceUsage::TransferSrc)
		, argument_buffer(ctx, initial_draw_count * sizeof(lgx::DrawIndexedArguments), lgx::ResourceUsage::IndirectRead)
		, visible_instance_buffer(ctx, initial_instance_count * sizeof(u32), lgx::ResourceUsage::ShaderRead)
	{
	}

	template <typename Element>
	static void replace_content(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, GrowingBuffer& buffer, const std::vector<Element>& elements)
	{
		const u64 size = elements.size() * sizeof(Element);
		buffer.BeginWrites(ctx, cmd_buf, size);
		buffer.Write(cmd_buf, elements.data(), size, 0);
		buffer.EndWrites(cmd_buf);
	}

	void InstanceDraws::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes, std::span<const Instance> instances)
	{
		/* Those with the same type of surface come after each other, to change the pipeline as little as possible */
		std::vector<std::vector<u32>> instances_by_group(SurfaceType::count * meshes.size());
		for (const Instance& instance : instances)
		{
			instances_by_group[instance.surface_type.Index() * meshes.size() + instance.mesh_index].push_back(instance.instance_index);
		}

		ranges.clear();
		mesh_index_by_draw.clear();
		std::vector<gpu::Candidate> candidates{};
		std::vector<lgx::DrawIndexedArguments> arguments{};
		for (size_t group = 0; group < instances_by_group.size(); group++)
		{
			const std::vector<u32>& instance_indices = instances_by_group[group];
			if (instance_indices.empty())
			{
				continue;
			}

			const u32 draw_index = static_cast<u32>(arguments.size());
			const u32 surface_type_index = static_cast<u32>(group / meshes.size());
			if (ranges.empty() || ranges.back().surface_type.Index() != surface_type_index)
			{
				ranges.push_back({ .surface_type = SurfaceType::FromIndex(surface_type_index), .first_draw = draw_index });
			}
			ranges.back().draw_count++;

			mesh_index_by_draw.push_back(static_cast<u32>(group % meshes.size()));
			const Mesh& mesh = meshes[mesh_index_by_draw.back()];
			arguments.push_back({
				.index_count = mesh.index_count,
				.first_index = mesh.first_index,
				.vertex_offset = static_cast<s32>(mesh.first_vertex),
				.first_instance = static_cast<u32>(candidates.size()),
			});
			for (const u32 instance_index : instance_indices)
			{
				candidates.push_back({ .instance_index = instance_index, .draw_index = draw_index });
			}
		}

		candidate_count = static_cast<u32>(candidates.size());
		if (candidates.empty())
		{
			return;
		}

		replace_content(ctx, cmd_buf, candidate_buffer, candidates);
		UploadBoxes(ctx, cmd_buf, meshes);
		replace_content(ctx, cmd_buf, empty_argument_buffer, arguments);
		argument_buffer.Reserve(ctx, arguments.size() * sizeof(lgx::DrawIndexedArguments));
		visible_instance_buffer.Reserve(ctx, candidates.size() * sizeof(u32));
	}

	void InstanceDraws::UploadBoxes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes)
	{
		std::vector<gpu::Box> boxes{};
		boxes.reserve(mesh_index_by_draw.size());
		for (const u32 mesh_index : mesh_index_by_draw)
		{
			boxes.push_back(meshes[mesh_index].box);
		}
		replace_content(ctx, cmd_buf, box_buffer, boxes);
	}

	bool InstanceDraws::HasOutgrownBuffer() const
	{
		return candidate_buffer.HasOutgrownBuffer()
			|| box_buffer.HasOutgrownBuffer()
			|| empty_argument_buffer.HasOutgrownBuffer()
			|| argument_buffer.HasOutgrownBuffer()
			|| visible_instance_buffer.HasOutgrownBuffer();
	}

	void InstanceDraws::DestroyOutgrownBuffers()
	{
		candidate_buffer.DestroyOutgrownBuffer();
		box_buffer.DestroyOutgrownBuffer();
		empty_argument_buffer.DestroyOutgrownBuffer();
		argument_buffer.DestroyOutgrownBuffer();
		visible_instance_buffer.DestroyOutgrownBuffer();
	}

	u32 InstanceDraws::CountVisibleInstances(lgx::GraphicsContext& ctx)
	{
		if (DrawCount() == 0)
		{
			return 0;
		}

		std::vector<lgx::DrawIndexedArguments> arguments(DrawCount());
		lgx::Download(ctx, argument_buffer.Current(), arguments.data(), arguments.size() * sizeof(lgx::DrawIndexedArguments));

		u32 instance_count = 0;
		for (const lgx::DrawIndexedArguments& draw : arguments)
		{
			instance_count += draw.instance_count;
		}
		return instance_count;
	}
}
