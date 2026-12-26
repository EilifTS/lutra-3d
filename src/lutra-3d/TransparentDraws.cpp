#include <lutra-3d/internal/TransparentDraws.h>
#include <lutra-3d/internal/View.h>
#include <algorithm>
#include <tuple>

namespace l3d
{
	TransparentDraws::TransparentDraws(lgx::GraphicsContext& ctx)
		: buffers(ctx)
	{
	}

	void TransparentDraws::Set(lgx::GraphicsContext& ctx, RetiredResources& retired, std::span<const InstanceDraws::Instance> transparent_instances)
	{
		instances.assign(transparent_instances.begin(), transparent_instances.end());

		const size_t double_sided_count = std::ranges::count_if(instances, [](const InstanceDraws::Instance& instance) { return instance.surface_type.is_double_sided; });
		const size_t draw_count = instances.size() + double_sided_count;
		buffers.Reserve(ctx, retired, draw_count, draw_count);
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

	void TransparentDraws::Sort(lgx::CommandBuffer& cmd_buf, std::span<const InstanceDraws::Mesh> meshes, const InstanceTransforms& transforms, ParticleBuffers& particles, const gpu::View& camera_view)
	{
		const auto get_squared_distance = [&camera_view](const lma::vec3& position)
		{
			const lma::vec3 from_camera = position - camera_view.camera_position;
			return lma::vec3::Dot(from_camera, from_camera);
		};

		distances.clear();
		const u32 instance_count = static_cast<u32>(instances.size());
		for (u32 i = 0; i < instance_count; i++)
		{
			const lma::vec3 middle = transform_position(transforms.Get(instances[i].instance_index), meshes[instances[i].mesh_index].box.center);
			distances.push_back({ .squared = get_squared_distance(middle), .position = i });
		}
		for (u32 i = 0; i < particles.Spheres().size(); i++)
		{
			const ParticleBuffers::Sphere& sphere = particles.Spheres()[i];
			if (MayBeInView(camera_view, sphere.center, sphere.radius))
			{
				distances.push_back({ .squared = get_squared_distance(sphere.center), .position = instance_count + i });
			}
		}

		/* Those that are equally far away need a fixed order too, or they would flicker */
		std::ranges::sort(distances, [](const Distance& a, const Distance& b)
			{
				return std::tie(b.squared, a.position) < std::tie(a.squared, b.position);
			});

		ranges.clear();
		particle_order.clear();
		candidates.clear();
		arguments.clear();
		boxes.clear();
		for (const Distance& distance : distances)
		{
			const bool is_particle = distance.position >= instance_count;
			if (is_particle)
			{
				AddToRange(Kind::Particle, static_cast<u32>(particle_order.size()));
				particle_order.push_back(distance.position - instance_count);
				continue;
			}

			const InstanceDraws::Instance& instance = instances[distance.position];
			const InstanceDraws::Mesh& mesh = meshes[instance.mesh_index];
			if (instance.surface_type.is_double_sided)
			{
				AddDraw(instance.instance_index, mesh, Kind::Back);
			}
			AddDraw(instance.instance_index, mesh, Kind::Front);
		}
		buffers.Upload(cmd_buf, candidates, arguments, boxes);
		particles.UploadOrder(cmd_buf, particle_order);
	}

	void TransparentDraws::AddDraw(u32 instance_index, const InstanceDraws::Mesh& mesh, Kind side)
	{
		const u32 draw_index = static_cast<u32>(arguments.size());
		AddToRange(side, draw_index);

		candidates.push_back({ .instance_index = instance_index, .draw_index = draw_index });
		arguments.push_back(mesh.CreateArguments(draw_index));
		boxes.push_back(mesh.box);
	}

	void TransparentDraws::AddToRange(Kind kind, u32 index)
	{
		if (ranges.empty() || ranges.back().kind != kind)
		{
			ranges.push_back({ .kind = kind, .first = index });
		}
		ranges.back().count++;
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
			if (range.kind != Kind::Front)
			{
				continue;
			}
			for (u32 i = 0; i < range.count; i++)
			{
				instance_count += drawn[range.first + i].instance_count;
			}
		}
		return instance_count;
	}
}
