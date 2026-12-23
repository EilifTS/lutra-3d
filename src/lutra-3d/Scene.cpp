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
	static constexpr u64 initial_draw_count = 1 << 8;
	static constexpr u64 initial_light_count = 1 << 8;

	Scene::Scene(lgx::GraphicsContext& ctx)
		: vertex_buffer(ctx, initial_vertex_count * sizeof(GpuVertex), lgx::ResourceUsage::ShaderRead)
		, index_buffer(ctx, initial_index_count * sizeof(u32), lgx::ResourceUsage::IndexRead)
		, material_buffer(ctx, initial_material_count * sizeof(GpuMaterial), lgx::ResourceUsage::ShaderRead)
		, instance_buffer(ctx, initial_instance_count * sizeof(GpuInstance), lgx::ResourceUsage::ShaderRead)
		, previous_transform_buffer(ctx, initial_instance_count * sizeof(GpuTransform), lgx::ResourceUsage::ShaderRead)
		, candidate_buffer(ctx, initial_instance_count * sizeof(GpuCandidate), lgx::ResourceUsage::ShaderRead)
		, draw_box_buffer(ctx, initial_draw_count * sizeof(GpuBox), lgx::ResourceUsage::ShaderRead)
		, empty_draw_arguments_buffer(ctx, initial_draw_count * sizeof(lgx::DrawIndexedArguments), lgx::ResourceUsage::TransferSrc)
		, draw_arguments_buffer(ctx, initial_draw_count * sizeof(lgx::DrawIndexedArguments), lgx::ResourceUsage::IndirectRead)
		, visible_instance_buffer(ctx, initial_instance_count * sizeof(u32), lgx::ResourceUsage::ShaderRead)
		, light_buffer(ctx, initial_light_count * sizeof(GpuLight), lgx::ResourceUsage::ShaderRead)
	{
		static_assert(sizeof(GpuVertex) == 24);
		static_assert(sizeof(GpuMaterial) == 64);
		static_assert(sizeof(GpuTransform) == 48);
		static_assert(sizeof(GpuInstance) == 64);
		static_assert(sizeof(GpuBox) == 32);
		static_assert(sizeof(GpuLight) == 48);
	}

	TextureHandle Scene::AddTexture(lgx::Image image, TextureContent content, TextureWrap wrap)
	{
		assert(image.Width() > 0 && image.Height() > 0);

		const TextureHandle handle = textures.Add({ .wrap = wrap });
		pending_textures.push_back({ .texture = handle, .image = std::move(image), .content = content });
		return handle;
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

	Scene::GpuBox Scene::GetBoxAround(std::span<const Vertex> vertices)
	{
		lma::vec3 lower_corner = vertices.front().position;
		lma::vec3 upper_corner = lower_corner;
		for (const Vertex& vertex : vertices)
		{
			for (int axis = 0; axis < 3; axis++)
			{
				lower_corner[axis] = std::min(lower_corner[axis], vertex.position[axis]);
				upper_corner[axis] = std::max(upper_corner[axis], vertex.position[axis]);
			}
		}
		return { .center = (lower_corner + upper_corner) * 0.5f, .half_size = (upper_corner - lower_corner) * 0.5f };
	}

	MeshHandle Scene::AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices)
	{
		assert(!indices.empty() && indices.size() % 3 == 0);
		assert(std::ranges::all_of(indices, [&](u32 index) { return index < vertices.size(); }));

		MeshUpload upload{};
		upload.vertices.reserve(vertices.size());
		for (const Vertex& vertex : vertices)
		{
			upload.vertices.push_back({ vertex.position, pack_octahedral(vertex.normal), vertex.texture_coordinates });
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
			.box = GetBoxAround(vertices),
		});
		pending_meshes.push_back(std::move(upload));
		return pending_meshes.back().mesh;
	}

	/* Each texture that the material uses, once */
	static std::vector<TextureHandle> get_textures(const Material& material)
	{
		const std::array<TextureHandle, 5> handles = {
			material.base_color_texture,
			material.metallic_roughness_texture,
			material.normal_texture,
			material.occlusion_texture,
			material.emissive_texture,
		};

		std::vector<TextureHandle> textures{};
		for (const TextureHandle handle : handles)
		{
			const bool is_empty = handle == TextureHandle{};
			if (!is_empty && std::ranges::find(textures, handle) == textures.end())
			{
				textures.push_back(handle);
			}
		}
		return textures;
	}

	MaterialHandle Scene::AddMaterial(const Material& material)
	{
		for (const TextureHandle texture : get_textures(material))
		{
			textures.Get(texture).material_count++;
		}

		const MaterialHandle handle = materials.Add({ .material = material });
		changed_materials.push_back(handle.index);
		return handle;
	}

	InstanceHandle Scene::AddInstance(const Instance& instance)
	{
		meshes.Get(instance.mesh).instance_count++;
		materials.Get(instance.material).instance_count++;

		const InstanceHandle handle = instances.Add({ .instance = instance });
		changed_instances.push_back(handle.index);
		added_or_moved_instances.push_back(handle);
		outdated_previous_transforms.push_back(handle.index);
		are_draws_outdated = true;
		return handle;
	}

	Scene::GpuLight Scene::CreateGpuLight(const PointLight& light)
	{
		assert(light.range > 0.0f);

		return {
			.position = light.position,
			.range = light.range,
			.intensity = light.intensity,
			.cone_offset = 1.0f,
		};
	}

	Scene::GpuLight Scene::CreateGpuLight(const SpotLight& light)
	{
		constexpr float smallest_cosine_difference = 1e-4f;
		const float inner_cosine = std::cos(light.inner_angle.ToRadians());
		const float outer_cosine = std::cos(light.outer_angle.ToRadians());
		assert(light.range > 0.0f);
		assert(light.inner_angle.angle <= light.outer_angle.angle && light.outer_angle.ToDegrees() <= 90.01f);

		const float cone_scale = 1.0f / std::max(inner_cosine - outer_cosine, smallest_cosine_difference);
		return {
			.position = light.position,
			.range = light.range,
			.intensity = light.intensity,
			.cone_scale = cone_scale,
			.direction = light.direction.GetNormalized(),
			.cone_offset = -outer_cosine * cone_scale,
		};
	}

	LightHandle Scene::AddLight(const PointLight& light)
	{
		return AddGpuLight(CreateGpuLight(light));
	}

	LightHandle Scene::AddLight(const SpotLight& light)
	{
		return AddGpuLight(CreateGpuLight(light));
	}

	LightHandle Scene::AddGpuLight(const GpuLight& light)
	{
		const LightHandle handle = lights.Add(light);
		changed_lights.push_back(handle.index);
		return handle;
	}

	static void require_unused(const char* kind, u32 user_count, const char* users)
	{
		if (user_count > 0)
		{
			FatalError(std::string("The ") + kind + " can not be removed, it is still used by " + std::to_string(user_count) + " " + users);
		}
	}

	void Scene::RemoveTexture(TextureHandle texture)
	{
		StoredTexture& stored_texture = textures.Get(texture);
		require_unused("texture", stored_texture.material_count, "materials");

		const bool was_uploaded = stored_texture.texture.internal != nullptr;
		if (was_uploaded)
		{
			removed_textures.push_back(std::move(stored_texture.texture));
		}
		std::erase_if(pending_textures, [texture](const TextureUpload& upload) { return upload.texture == texture; });
		textures.Remove(texture);
	}

	void Scene::RemoveMesh(MeshHandle mesh)
	{
		const StoredMesh& stored_mesh = meshes.Get(mesh);
		require_unused("mesh", stored_mesh.instance_count, "instances");

		vertex_ranges.Free(stored_mesh.first_vertex, stored_mesh.vertex_count);
		index_ranges.Free(stored_mesh.first_index, stored_mesh.index_count);
		std::erase_if(pending_meshes, [mesh](const MeshUpload& upload) { return upload.mesh == mesh; });
		meshes.Remove(mesh);
	}

	void Scene::RemoveMaterial(MaterialHandle material)
	{
		const StoredMaterial& stored_material = materials.Get(material);
		require_unused("material", stored_material.instance_count, "instances");

		for (const TextureHandle texture : get_textures(stored_material.material))
		{
			textures.Get(texture).material_count--;
		}
		materials.Remove(material);
	}

	void Scene::RemoveInstance(InstanceHandle instance)
	{
		const Instance& stored_instance = instances.Get(instance).instance;
		meshes.Get(stored_instance.mesh).instance_count--;
		materials.Get(stored_instance.material).instance_count--;

		instances.Remove(instance);
		are_draws_outdated = true;
	}

	void Scene::RemoveLight(LightHandle light)
	{
		lights.Remove(light);
		changed_lights.push_back(light.index);
	}

	void Scene::SetMaterial(MaterialHandle material, const Material& value)
	{
		StoredMaterial& stored_material = materials.Get(material);
		for (const TextureHandle texture : get_textures(value))
		{
			textures.Get(texture).material_count++;
		}
		for (const TextureHandle texture : get_textures(stored_material.material))
		{
			textures.Get(texture).material_count--;
		}

		if (GetSurfaceType(value).Index() != GetSurfaceType(stored_material.material).Index())
		{
			are_draws_outdated = true;
		}
		stored_material.material = value;
		changed_materials.push_back(material.index);
	}

	void Scene::SetTransform(InstanceHandle instance, const lma::mat4& transform)
	{
		instances.Get(instance).instance.transform = transform;
		changed_instances.push_back(instance.index);
		added_or_moved_instances.push_back(instance);
	}

	void Scene::SetLight(LightHandle light, const PointLight& value)
	{
		SetGpuLight(light, CreateGpuLight(value));
	}

	void Scene::SetLight(LightHandle light, const SpotLight& value)
	{
		SetGpuLight(light, CreateGpuLight(value));
	}

	void Scene::SetGpuLight(LightHandle light, const GpuLight& value)
	{
		lights.Get(light) = value;
		changed_lights.push_back(light.index);
	}

	void Scene::UploadChanges(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		const std::array<GrowingBuffer*, 11> buffers = {
			&vertex_buffer,
			&index_buffer,
			&material_buffer,
			&instance_buffer,
			&previous_transform_buffer,
			&candidate_buffer,
			&draw_box_buffer,
			&empty_draw_arguments_buffer,
			&draw_arguments_buffer,
			&visible_instance_buffer,
			&light_buffer,
		};
		const bool has_outgrown_buffer = std::ranges::any_of(buffers, [](const GrowingBuffer* buffer) { return buffer->HasOutgrownBuffer(); });
		if (has_outgrown_buffer || !removed_textures.empty())
		{
			ctx.WaitIdle();
			removed_textures.clear();
			std::ranges::for_each(buffers, [](GrowingBuffer* buffer) { buffer->DestroyOutgrownBuffer(); });
		}

		UploadTextures(ctx, cmd_buf);
		UploadMeshes(ctx, cmd_buf);
		UploadMaterials(ctx, cmd_buf);
		UploadInstances(ctx, cmd_buf);
		GroupInstances(ctx, cmd_buf);
		UploadLights(ctx, cmd_buf);
	}

	void Scene::UploadTextures(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		for (const TextureUpload& upload : pending_textures)
		{
			const u32 width = upload.image.Width();
			const u32 height = upload.image.Height();
			lgx::Texture& texture = textures.Get(upload.texture).texture;
			texture = lgx::Texture(ctx, {
				.width = width,
				.height = height,
				.format = upload.content == TextureContent::Color ? lgx::TextureFormat::RGBA8Srgb : lgx::TextureFormat::RGBA8,
				.mip_count = lgx::CalculateMipCount(width, height),
			});

			cmd_buf.ScheduleUpload(upload.image.GetDataPtr(), texture);
			cmd_buf.GenerateMips(texture);
			cmd_buf.Barrier(texture, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
		}
		pending_textures.clear();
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

	u32 Scene::PackTexture(TextureHandle texture)
	{
		if (texture == TextureHandle{})
		{
			return UINT32_MAX;
		}

		/* As in Bindless.hlsli */
		constexpr u32 linear_clamp = 0;
		constexpr u32 linear_wrap = 1;

		const StoredTexture& stored_texture = textures.Get(texture);
		const u32 sampler_index = stored_texture.wrap == TextureWrap::Clamp ? linear_clamp : linear_wrap;
		const u32 texture_index = stored_texture.texture.Index();
		assert(texture_index <= UINT16_MAX);
		return texture_index | (sampler_index << 16);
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
				return GpuMaterial{
					.base_color = material.base_color,
					.metallic = material.metallic,
					.emissive = material.emissive,
					.roughness = material.roughness,
					.base_color_texture = PackTexture(material.base_color_texture),
					.metallic_roughness_texture = PackTexture(material.metallic_roughness_texture),
					.normal_texture = PackTexture(material.normal_texture),
					.occlusion_texture = PackTexture(material.occlusion_texture),
					.emissive_texture = PackTexture(material.emissive_texture),
					.normal_scale = material.normal_scale,
					.occlusion_strength = material.occlusion_strength,
					.alpha_cutoff = material.alpha_cutoff,
				};
			});
	}

	Scene::GpuTransform Scene::CreateGpuTransform(const lma::mat4& transform)
	{
		GpuTransform gpu_transform{};
		for (int row = 0; row < 3; row++)
		{
			gpu_transform.rows[row] = { transform[4 * row], transform[4 * row + 1], transform[4 * row + 2], transform[4 * row + 3] };
		}
		return gpu_transform;
	}

	void Scene::UploadInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		upload_changed(ctx, cmd_buf, instance_buffer, instances.SlotCount(), changed_instances, [this](u32 index)
			{
				const StoredInstance* const stored_instance = instances.Find(index);
				if (stored_instance == nullptr)
				{
					return GpuInstance{};
				}

				const Instance& instance = stored_instance->instance;
				return GpuInstance{ .transform = CreateGpuTransform(instance.transform), .material_index = instance.material.index };
			});
		upload_changed(ctx, cmd_buf, previous_transform_buffer, instances.SlotCount(), outdated_previous_transforms, [this](u32 index)
			{
				const StoredInstance* const stored_instance = instances.Find(index);
				if (stored_instance == nullptr)
				{
					return GpuTransform{};
				}
				return CreateGpuTransform(stored_instance->uploaded_transform.value_or(stored_instance->instance.transform));
			});

		/* What moved this time has to be uploaded as the previous transform the next time, even if it stops */
		for (const InstanceHandle instance : added_or_moved_instances)
		{
			if (!instances.Contains(instance))
			{
				continue;
			}

			StoredInstance& stored_instance = instances.Get(instance);
			if (stored_instance.uploaded_transform.has_value())
			{
				outdated_previous_transforms.push_back(instance.index);
			}
			stored_instance.uploaded_transform = stored_instance.instance.transform;
		}
		added_or_moved_instances.clear();
	}

	Scene::SurfaceType Scene::GetSurfaceType(const Material& material)
	{
		return { .is_cutout = material.alpha_cutoff > 0.0f, .is_double_sided = material.double_sided };
	}

	template <typename Element>
	static void replace_content(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, GrowingBuffer& buffer, const std::vector<Element>& elements)
	{
		const u64 size = elements.size() * sizeof(Element);
		buffer.BeginWrites(ctx, cmd_buf, size);
		buffer.Write(cmd_buf, elements.data(), size, 0);
		buffer.EndWrites(cmd_buf);
	}

	void Scene::GroupInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (!are_draws_outdated)
		{
			return;
		}
		are_draws_outdated = false;

		/* Those with the same type of surface come after each other, to change the pipeline as little as possible */
		const auto get_group = [this](const Instance& instance)
		{
			const Material& material = materials.Get(instance.material).material;
			return GetSurfaceType(material).Index() * meshes.SlotCount() + instance.mesh.index;
		};
		std::vector<std::vector<u32>> instances_by_group(size_t(SurfaceType::count) * meshes.SlotCount());
		for (u32 instance_index = 0; instance_index < instances.SlotCount(); instance_index++)
		{
			const StoredInstance* const stored_instance = instances.Find(instance_index);
			if (stored_instance != nullptr)
			{
				instances_by_group[get_group(stored_instance->instance)].push_back(instance_index);
			}
		}

		draw_ranges.clear();
		std::vector<GpuCandidate> candidates{};
		std::vector<GpuBox> boxes{};
		std::vector<lgx::DrawIndexedArguments> arguments{};
		for (u32 group = 0; group < instances_by_group.size(); group++)
		{
			const std::vector<u32>& instance_indices = instances_by_group[group];
			if (instance_indices.empty())
			{
				continue;
			}

			const u32 draw_index = static_cast<u32>(arguments.size());
			const u32 surface_type_index = group / meshes.SlotCount();
			if (draw_ranges.empty() || draw_ranges.back().surface_type.Index() != surface_type_index)
			{
				draw_ranges.push_back({ .surface_type = SurfaceType::FromIndex(surface_type_index), .first_draw = draw_index });
			}
			draw_ranges.back().draw_count++;

			const StoredMesh& mesh = *meshes.Find(group % meshes.SlotCount());
			boxes.push_back(mesh.box);
			arguments.push_back({
				.index_count = mesh.index_count,
				.first_index = static_cast<u32>(mesh.first_index),
				.vertex_offset = static_cast<s32>(mesh.first_vertex),
				.first_instance = static_cast<u32>(candidates.size()),
			});
			for (const u32 instance_index : instance_indices)
			{
				candidates.push_back({ .instance_index = instance_index, .draw_index = draw_index });
			}
		}

		candidate_count = static_cast<u32>(candidates.size());
		draw_count = static_cast<u32>(arguments.size());
		if (candidates.empty())
		{
			return;
		}

		replace_content(ctx, cmd_buf, candidate_buffer, candidates);
		replace_content(ctx, cmd_buf, draw_box_buffer, boxes);
		replace_content(ctx, cmd_buf, empty_draw_arguments_buffer, arguments);
		draw_arguments_buffer.Reserve(ctx, arguments.size() * sizeof(lgx::DrawIndexedArguments));
		visible_instance_buffer.Reserve(ctx, candidates.size() * sizeof(u32));
	}

	void Scene::UploadLights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		light_count = lights.SlotCount();
		upload_changed(ctx, cmd_buf, light_buffer, light_count, changed_lights, [this](u32 index)
			{
				const GpuLight* const light = lights.Find(index);
				return light != nullptr ? *light : GpuLight{};
			});
	}

	u32 Scene::CountDrawnInstances(lgx::GraphicsContext& ctx)
	{
		if (draw_count == 0)
		{
			return 0;
		}

		std::vector<lgx::DrawIndexedArguments> arguments(draw_count);
		lgx::Download(ctx, draw_arguments_buffer.Current(), arguments.data(), arguments.size() * sizeof(lgx::DrawIndexedArguments));

		u32 instance_count = 0;
		for (const lgx::DrawIndexedArguments& draw : arguments)
		{
			instance_count += draw.instance_count;
		}
		return instance_count;
	}
}
