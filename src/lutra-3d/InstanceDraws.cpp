#include <lutra-3d/internal/InstanceDraws.h>

namespace l3d
{
	InstanceDraws::InstanceDraws(lgx::GraphicsContext& ctx)
		: buffers(ctx)
	{
	}

	lgx::DrawIndexedArguments InstanceDraws::Mesh::CreateArguments(u32 first_instance) const
	{
		return {
			.index_count = index_count,
			.first_index = first_index,
			.vertex_offset = static_cast<s32>(first_vertex),
			.first_instance = first_instance,
		};
	}

	static size_t get_group_index(const InstanceDraws::Instance& instance, size_t mesh_count)
	{
		/* Those with the same type of surface come after each other, to change the pipeline as little as possible */
		return instance.surface_type.Index() * mesh_count + instance.mesh_index;
	}

	void InstanceDraws::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, std::span<const Mesh> meshes, std::span<const Instance> instances)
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

		CollectBoxes(meshes);
		buffers.Reserve(ctx, retired, candidates.size(), arguments.size());
		buffers.Upload(cmd_buf, candidates, arguments, boxes);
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
			arguments.push_back(meshes[mesh_index_by_draw.back()].CreateArguments(first_candidate));
			first_candidate += group.instance_count;
		}
	}

	void InstanceDraws::UploadBoxes(lgx::CommandBuffer& cmd_buf, std::span<const Mesh> meshes)
	{
		CollectBoxes(meshes);
		buffers.UploadBoxes(cmd_buf, boxes);
	}

	void InstanceDraws::CollectBoxes(std::span<const Mesh> meshes)
	{
		boxes.clear();
		for (const u32 mesh_index : mesh_index_by_draw)
		{
			boxes.push_back(meshes[mesh_index].box);
		}
	}

	u32 InstanceDraws::CountVisibleInstances(lgx::GraphicsContext& ctx)
	{
		if (buffers.DrawCount() == 0)
		{
			return 0;
		}

		std::vector<lgx::DrawIndexedArguments> drawn(buffers.DrawCount());
		lgx::Download(ctx, buffers.Arguments(), drawn.data(), drawn.size() * sizeof(lgx::DrawIndexedArguments));

		u32 instance_count = 0;
		for (const lgx::DrawIndexedArguments& draw : drawn)
		{
			instance_count += draw.instance_count;
		}
		return instance_count;
	}
}
