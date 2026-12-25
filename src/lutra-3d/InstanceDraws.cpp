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

	static size_t get_group_index(const InstanceDraws::Instance& instance, size_t mesh_count)
	{
		/* Those with the same type of surface come after each other, to change the pipeline as little as possible */
		return instance.surface_type.Index() * mesh_count + instance.mesh_index;
	}

	void InstanceDraws::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes, std::span<const Instance> instances)
	{
		groups.assign(SurfaceType::count * meshes.size(), {});
		for (const Instance& instance : instances)
		{
			groups[get_group_index(instance, meshes.size())].instance_count++;
		}

		CreateDraws(meshes);

		candidates.resize(instances.size());
		for (const Instance& instance : instances)
		{
			Group& group = groups[get_group_index(instance, meshes.size())];
			candidates[group.next_candidate] = { .instance_index = instance.instance_index, .draw_index = group.draw_index };
			group.next_candidate++;
		}

		candidate_count = static_cast<u32>(instances.size());
		if (instances.empty())
		{
			return;
		}

		replace_content(ctx, cmd_buf, candidate_buffer, candidates);
		UploadBoxes(ctx, cmd_buf, meshes);
		replace_content(ctx, cmd_buf, empty_argument_buffer, arguments);
		argument_buffer.Reserve(ctx, arguments.size() * sizeof(lgx::DrawIndexedArguments));
		visible_instance_buffer.Reserve(ctx, candidates.size() * sizeof(u32));
	}

	/* Gives each group with instances a draw, and room for them after those of the groups before it */
	void InstanceDraws::CreateDraws(std::span<const Mesh> meshes)
	{
		ranges.clear();
		mesh_index_by_draw.clear();
		arguments.clear();
		u32 first_candidate = 0;
		for (size_t group_index = 0; group_index < groups.size(); group_index++)
		{
			Group& group = groups[group_index];
			if (group.instance_count == 0)
			{
				continue;
			}

			group.draw_index = static_cast<u32>(arguments.size());
			group.next_candidate = first_candidate;

			const u32 surface_type_index = static_cast<u32>(group_index / meshes.size());
			if (ranges.empty() || ranges.back().surface_type.Index() != surface_type_index)
			{
				ranges.push_back({ .surface_type = SurfaceType::FromIndex(surface_type_index), .first_draw = group.draw_index });
			}
			ranges.back().draw_count++;

			mesh_index_by_draw.push_back(static_cast<u32>(group_index % meshes.size()));
			const Mesh& mesh = meshes[mesh_index_by_draw.back()];
			arguments.push_back({
				.index_count = mesh.index_count,
				.first_index = mesh.first_index,
				.vertex_offset = static_cast<s32>(mesh.first_vertex),
				.first_instance = first_candidate,
			});
			first_candidate += group.instance_count;
		}
	}

	void InstanceDraws::UploadBoxes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes)
	{
		boxes.clear();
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
