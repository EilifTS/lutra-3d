#include <lutra-3d/internal/TransparentDraws.h>
#include <algorithm>
#include <tuple>

namespace l3d
{
	TransparentDraws::TransparentDraws(lgx::GraphicsContext& ctx)
		: buffers(ctx)
	{
	}

	void TransparentDraws::Set(lgx::GraphicsContext& ctx, std::span<const InstanceDraws::Instance> transparent_instances)
	{
		instances.assign(transparent_instances.begin(), transparent_instances.end());

		const size_t double_sided_count = std::ranges::count_if(instances, [](const InstanceDraws::Instance& instance) { return instance.surface_type.is_double_sided; });
		const size_t draw_count = instances.size() + double_sided_count;
		buffers.Reserve(ctx, draw_count, draw_count);
	}

	static lma::vec3 transform_position(const gpu::Transform& transform, const lma::vec3& position)
	{
		lma::vec3 transformed{};
		for (int axis = 0; axis < 3; axis++)
		{
			const lma::vec4& row = transform.rows[axis];
			transformed[axis] = row.x() * position.x() + row.y() * position.y() + row.z() * position.z() + row.w();
		}
		return transformed;
	}

	void TransparentDraws::Sort(lgx::CommandBuffer& cmd_buf, std::span<const InstanceDraws::Mesh> meshes, const InstanceTransforms& transforms, const lma::vec3& camera_position)
	{
		distances.clear();
		for (u32 i = 0; i < instances.size(); i++)
		{
			const lma::vec3 middle = transform_position(transforms.Get(instances[i].instance_index), meshes[instances[i].mesh_index].box.center);
			const lma::vec3 from_camera = middle - camera_position;
			distances.push_back({ .squared = lma::vec3::Dot(from_camera, from_camera), .position_in_instances = i });
		}

		/* Those that are equally far away need a fixed order too, or they would flicker */
		std::ranges::sort(distances, [](const Distance& a, const Distance& b)
			{
				return std::tie(b.squared, a.position_in_instances) < std::tie(a.squared, b.position_in_instances);
			});

		ranges.clear();
		candidates.clear();
		arguments.clear();
		boxes.clear();
		for (const Distance& distance : distances)
		{
			const InstanceDraws::Instance& instance = instances[distance.position_in_instances];
			const InstanceDraws::Mesh& mesh = meshes[instance.mesh_index];
			if (instance.surface_type.is_double_sided)
			{
				AddDraw(instance.instance_index, mesh, true);
			}
			AddDraw(instance.instance_index, mesh, false);
		}
		buffers.Upload(cmd_buf, candidates, arguments, boxes);
	}

	void TransparentDraws::AddDraw(u32 instance_index, const InstanceDraws::Mesh& mesh, bool is_back)
	{
		const u32 draw_index = static_cast<u32>(arguments.size());
		if (ranges.empty() || ranges.back().is_back != is_back)
		{
			ranges.push_back({ .is_back = is_back, .first_draw = draw_index });
		}
		ranges.back().draw_count++;

		candidates.push_back({ .instance_index = instance_index, .draw_index = draw_index });
		arguments.push_back(mesh.CreateArguments(draw_index));
		boxes.push_back(mesh.box);
	}

	u32 TransparentDraws::CountVisibleInstances(lgx::GraphicsContext& ctx)
	{
		if (buffers.DrawCount() == 0)
		{
			return 0;
		}

		std::vector<lgx::DrawIndexedArguments> drawn(buffers.DrawCount());
		lgx::Download(ctx, buffers.Arguments(), drawn.data(), drawn.size() * sizeof(lgx::DrawIndexedArguments));

		u32 instance_count = 0;
		for (const Range& range : ranges)
		{
			/* Every instance has a front */
			if (range.is_back)
			{
				continue;
			}
			for (u32 i = 0; i < range.draw_count; i++)
			{
				instance_count += drawn[range.first_draw + i].instance_count;
			}
		}
		return instance_count;
	}
}
