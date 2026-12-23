#include <lutra-3d/Scene.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <string>
#include <utility>

namespace l3d
{
	static constexpr u64 initial_vertex_count = 1 << 16;
	static constexpr u64 initial_index_count = 1 << 18;
	static constexpr u64 initial_material_count = 1 << 8;
	static constexpr u64 initial_instance_count = 1 << 10;

	Scene::Scene(lgx::GraphicsContext& ctx)
		: vertex_buffer(ctx, initial_vertex_count * sizeof(GpuVertex), lgx::ResourceUsage::ShaderRead)
		, index_buffer(ctx, initial_index_count * sizeof(u32), lgx::ResourceUsage::IndexRead)
		, material_buffer(ctx, initial_material_count * sizeof(GpuMaterial), lgx::ResourceUsage::ShaderRead)
		, instance_buffer(ctx, initial_instance_count * sizeof(GpuInstance), lgx::ResourceUsage::ShaderRead)
		, draw_order_buffer(ctx, initial_instance_count * sizeof(u32), lgx::ResourceUsage::ShaderRead)
	{
		static_assert(sizeof(GpuVertex) == 16);
		static_assert(sizeof(GpuMaterial) == 32);
		static_assert(sizeof(GpuInstance) == 64);
	}

	static u32 pack_snorm16(float value)
	{
		constexpr float largest_snorm16 = 32767.0f;
		return static_cast<u16>(static_cast<s16>(std::lround(std::clamp(value, -1.0f, 1.0f) * largest_snorm16)));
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

	MeshHandle Scene::AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices)
	{
		assert(!indices.empty() && indices.size() % 3 == 0);
		assert(std::ranges::all_of(indices, [&](u32 index) { return index < vertices.size(); }));

		MeshUpload upload{};
		upload.vertices.reserve(vertices.size());
		for (const Vertex& vertex : vertices)
		{
			upload.vertices.push_back({ vertex.position, pack_octahedral(vertex.normal) });
		}

		/* LutraGFX sees the triangles that go clockwise as the front */
		upload.indices.assign(indices.begin(), indices.end());
		for (size_t i = 0; i < upload.indices.size(); i += 3)
		{
			std::swap(upload.indices[i + 1], upload.indices[i + 2]);
		}

		upload.mesh = meshes.Add({
			.first_vertex = vertex_ranges.Allocate(vertices.size()),
			.vertex_count = static_cast<u32>(vertices.size()),
			.first_index = index_ranges.Allocate(indices.size()),
			.index_count = static_cast<u32>(indices.size()),
		});
		pending_meshes.push_back(std::move(upload));
		return pending_meshes.back().mesh;
	}

	MaterialHandle Scene::AddMaterial(const Material& material)
	{
		const MaterialHandle handle = materials.Add({ .material = material });
		changed_materials.push_back(handle.index);
		return handle;
	}

	InstanceHandle Scene::AddInstance(const Instance& instance)
	{
		meshes.Get(instance.mesh).instance_count++;
		materials.Get(instance.material).instance_count++;

		const InstanceHandle handle = instances.Add(instance);
		changed_instances.push_back(handle.index);
		instances_were_added_or_removed = true;
		return handle;
	}

	static void require_unused(const char* kind, u32 instance_count)
	{
		if (instance_count > 0)
		{
			FatalError(std::string("The ") + kind + " can not be removed, it is still used by " + std::to_string(instance_count) + " instances");
		}
	}

	void Scene::RemoveMesh(MeshHandle mesh)
	{
		const StoredMesh& stored_mesh = meshes.Get(mesh);
		require_unused("mesh", stored_mesh.instance_count);

		vertex_ranges.Free(stored_mesh.first_vertex, stored_mesh.vertex_count);
		index_ranges.Free(stored_mesh.first_index, stored_mesh.index_count);
		std::erase_if(pending_meshes, [mesh](const MeshUpload& upload) { return upload.mesh == mesh; });
		meshes.Remove(mesh);
	}

	void Scene::RemoveMaterial(MaterialHandle material)
	{
		require_unused("material", materials.Get(material).instance_count);
		materials.Remove(material);
	}

	void Scene::RemoveInstance(InstanceHandle instance)
	{
		const Instance& stored_instance = instances.Get(instance);
		meshes.Get(stored_instance.mesh).instance_count--;
		materials.Get(stored_instance.material).instance_count--;

		instances.Remove(instance);
		instances_were_added_or_removed = true;
	}

	void Scene::SetMaterial(MaterialHandle material, const Material& value)
	{
		materials.Get(material).material = value;
		changed_materials.push_back(material.index);
	}

	void Scene::SetTransform(InstanceHandle instance, const lma::mat4& transform)
	{
		instances.Get(instance).transform = transform;
		changed_instances.push_back(instance.index);
	}

	void Scene::UploadChanges(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		const std::array<GrowingBuffer*, 5> buffers = { &vertex_buffer, &index_buffer, &material_buffer, &instance_buffer, &draw_order_buffer };
		if (std::ranges::any_of(buffers, [](const GrowingBuffer* buffer) { return buffer->HasOutgrownBuffer(); }))
		{
			ctx.WaitIdle();
			std::ranges::for_each(buffers, [](GrowingBuffer* buffer) { buffer->DestroyOutgrownBuffer(); });
		}

		UploadMeshes(ctx, cmd_buf);
		UploadMaterials(ctx, cmd_buf);
		UploadInstances(ctx, cmd_buf);
		GroupInstancesByMesh(ctx, cmd_buf);
	}

	void Scene::UploadMeshes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (pending_meshes.empty())
		{
			return;
		}

		vertex_buffer.BeginWrites(ctx, cmd_buf, vertex_ranges.Capacity() * sizeof(GpuVertex));
		index_buffer.BeginWrites(ctx, cmd_buf, index_ranges.Capacity() * sizeof(u32));
		for (const MeshUpload& upload : pending_meshes)
		{
			const StoredMesh& mesh = meshes.Get(upload.mesh);
			vertex_buffer.Write(cmd_buf, upload.vertices.data(), upload.vertices.size() * sizeof(GpuVertex), mesh.first_vertex * sizeof(GpuVertex));
			index_buffer.Write(cmd_buf, upload.indices.data(), upload.indices.size() * sizeof(u32), mesh.first_index * sizeof(u32));
		}
		vertex_buffer.EndWrites(cmd_buf);
		index_buffer.EndWrites(cmd_buf);

		pending_meshes.clear();
	}

	/* Uploads the elements at the changed indices, with one copy for each run of indices that follow each other. Clears
	   the changed indices. */
	template <typename CreateElement>
	static void upload_changed(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, GrowingBuffer& buffer, u32 element_count, std::vector<u32>& changed_indices, const CreateElement& create_element)
	{
		if (changed_indices.empty())
		{
			return;
		}
		std::ranges::sort(changed_indices);
		changed_indices.erase(std::unique(changed_indices.begin(), changed_indices.end()), changed_indices.end());

		using Element = decltype(create_element(u32{}));
		std::vector<Element> elements{};
		elements.reserve(changed_indices.size());

		buffer.BeginWrites(ctx, cmd_buf, element_count * sizeof(Element));
		for (size_t i = 0; i < changed_indices.size(); i++)
		{
			elements.push_back(create_element(changed_indices[i]));

			const bool is_end_of_run = i + 1 == changed_indices.size() || changed_indices[i + 1] != changed_indices[i] + 1;
			if (is_end_of_run)
			{
				const u64 first_index = changed_indices[i] + 1 - elements.size();
				buffer.Write(cmd_buf, elements.data(), elements.size() * sizeof(Element), first_index * sizeof(Element));
				elements.clear();
			}
		}
		buffer.EndWrites(cmd_buf);

		changed_indices.clear();
	}

	void Scene::UploadMaterials(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		upload_changed(ctx, cmd_buf, material_buffer, materials.SlotCount(), changed_materials, [this](u32 index)
			{
				const StoredMaterial* const stored_material = materials.Find(index);
				if (stored_material == nullptr)
				{
					return GpuMaterial{};
				}
				const Material& material = stored_material->material;
				return GpuMaterial{ .base_color = material.base_color, .metallic = material.metallic, .roughness = material.roughness };
			});
	}

	void Scene::UploadInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		upload_changed(ctx, cmd_buf, instance_buffer, instances.SlotCount(), changed_instances, [this](u32 index)
			{
				const Instance* const instance = instances.Find(index);
				if (instance == nullptr)
				{
					return GpuInstance{};
				}

				GpuInstance gpu_instance{ .material_index = instance->material.index };
				const lma::mat4& transform = instance->transform;
				for (int row = 0; row < 3; row++)
				{
					gpu_instance.transform_rows[row] = { transform[4 * row], transform[4 * row + 1], transform[4 * row + 2], transform[4 * row + 3] };
				}
				return gpu_instance;
			});
	}

	void Scene::GroupInstancesByMesh(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (!instances_were_added_or_removed)
		{
			return;
		}
		instances_were_added_or_removed = false;

		draws.clear();
		std::vector<u32> next_place_by_mesh(meshes.SlotCount());
		u32 instance_count = 0;
		for (u32 mesh_index = 0; mesh_index < meshes.SlotCount(); mesh_index++)
		{
			const StoredMesh* const mesh = meshes.Find(mesh_index);
			if (mesh == nullptr || mesh->instance_count == 0)
			{
				continue;
			}
			draws.push_back({
				.first_vertex = static_cast<u32>(mesh->first_vertex),
				.first_index = static_cast<u32>(mesh->first_index),
				.index_count = mesh->index_count,
				.first_instance = instance_count,
				.instance_count = mesh->instance_count,
			});
			next_place_by_mesh[mesh_index] = instance_count;
			instance_count += mesh->instance_count;
		}
		if (instance_count == 0)
		{
			return;
		}

		std::vector<u32> draw_order(instance_count);
		for (u32 instance_index = 0; instance_index < instances.SlotCount(); instance_index++)
		{
			const Instance* const instance = instances.Find(instance_index);
			if (instance != nullptr)
			{
				draw_order[next_place_by_mesh[instance->mesh.index]++] = instance_index;
			}
		}

		const u64 draw_order_size = draw_order.size() * sizeof(u32);
		draw_order_buffer.BeginWrites(ctx, cmd_buf, draw_order_size);
		draw_order_buffer.Write(cmd_buf, draw_order.data(), draw_order_size, 0);
		draw_order_buffer.EndWrites(cmd_buf);
	}
}
