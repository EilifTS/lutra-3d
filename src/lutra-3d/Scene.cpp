#include <lutra-3d/Scene.h>
#include <lutra-3d/internal/BoxAround.h>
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
	static constexpr u64 initial_light_count = 1 << 8;

	Scene::Scene(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: position_buffer(ctx, initial_vertex_count * sizeof(gpu::VertexPosition), lgx::ResourceUsage::ShaderRead)
		, attribute_buffer(ctx, initial_vertex_count * sizeof(gpu::VertexAttributes), lgx::ResourceUsage::ShaderRead)
		, index_buffer(ctx, initial_index_count * sizeof(u32), lgx::ResourceUsage::IndexRead)
		, material_buffer(ctx, initial_material_count * sizeof(gpu::Material), lgx::ResourceUsage::ShaderRead)
		, environment_filter(ctx, pipeline_creation)
		, instance_transforms(ctx, pipeline_creation)
		, skinning(ctx, pipeline_creation)
		, draws(ctx)
		, transparent_draws(ctx)
		, light_buffer(ctx, initial_light_count * sizeof(gpu::LocalLight), lgx::ResourceUsage::ShaderRead)
		, local_shadows(ctx)
		, particle_buffers(ctx)
	{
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

	MeshHandle Scene::AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices)
	{
		assert(!indices.empty() && indices.size() % 3 == 0);
		assert(std::ranges::all_of(indices, [&](u32 index) { return index < vertices.size(); }));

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

		upload.mesh = meshes.Add({
			.first_vertex = vertex_ranges.Allocate(vertices.size()),
			.vertex_count = static_cast<u32>(vertices.size()),
			.first_index = index_ranges.Allocate(indices.size()),
			.index_count = static_cast<u32>(indices.size()),
			.box = box_around.ToBox(),
		});
		pending_meshes.push_back(std::move(upload));
		return pending_meshes.back().mesh;
	}

	MeshHandle Scene::AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices, std::span<const JointWeights> joint_weights)
	{
		const MeshHandle mesh = AddMesh(vertices, indices);
		StoredMesh& stored_mesh = meshes.Get(mesh);
		stored_mesh.is_skinned = true;
		skinning.AddMesh(mesh.index, static_cast<u32>(stored_mesh.first_vertex), vertices, joint_weights);
		return mesh;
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
		StoredMesh& mesh = meshes.Get(instance.mesh);
		mesh.instance_count++;
		materials.Get(instance.material).instance_count++;

		const InstanceHandle handle = instances.Add({ .mesh = instance.mesh, .material = instance.material });
		if (mesh.is_skinned)
		{
			const u64 first_vertex = vertex_ranges.Allocate(u64(Skinning::vertices_per_mesh_vertex) * mesh.vertex_count);
			skinning.AddInstance(handle.index, instance.mesh.index, static_cast<u32>(first_vertex));
		}
		instance_transforms.Add(handle.index, CreateGpuTransform(instance.transform), instance.material.index, mesh.is_skinned ? mesh.vertex_count : 0);
		are_draws_outdated = true;
		return handle;
	}

	std::vector<InstanceHandle> Scene::AddInstances(std::span<const Instance> added_instances)
	{
		std::vector<InstanceHandle> handles{};
		handles.reserve(added_instances.size());
		for (const Instance& instance : added_instances)
		{
			handles.push_back(AddInstance(instance));
		}
		return handles;
	}

	gpu::LocalLight Scene::CreateGpuLight(const PointLight& light)
	{
		assert(light.range > 0.0f);
		assert(!light.casts_shadows || (light.shadow_start > 0.0f && light.shadow_start < light.range));

		return {
			.position = light.position,
			.range = light.range,
			.intensity = light.intensity,
			.cone_offset = 1.0f,
			.shadow_view_count = light.casts_shadows ? gpu::cube_side_count : 0,
			.shadow_start = light.shadow_start,
		};
	}

	gpu::LocalLight Scene::CreateGpuLight(const SpotLight& light)
	{
		constexpr float smallest_cosine_difference = 1e-4f;
		const float inner_cosine = std::cos(light.inner_angle.ToRadians());
		const float outer_cosine = std::cos(light.outer_angle.ToRadians());
		assert(light.range > 0.0f);
		assert(!light.casts_shadows || (light.shadow_start > 0.0f && light.shadow_start < light.range));
		assert(light.inner_angle.angle <= light.outer_angle.angle && light.outer_angle.ToDegrees() <= 90.01f);

		/* The texels of a single shadow map would get too large in the middle of a wider cone */
		constexpr float widest_single_view = 60.01f;
		const u32 view_count = light.outer_angle.ToDegrees() <= widest_single_view ? 1 : gpu::cube_side_count;

		const float cone_scale = 1.0f / std::max(inner_cosine - outer_cosine, smallest_cosine_difference);
		return {
			.position = light.position,
			.range = light.range,
			.intensity = light.intensity,
			.cone_scale = cone_scale,
			.direction = light.direction.GetNormalized(),
			.cone_offset = -outer_cosine * cone_scale,
			.shadow_view_count = light.casts_shadows ? view_count : 0,
			.shadow_start = light.shadow_start,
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

	LightHandle Scene::AddGpuLight(const gpu::LocalLight& light)
	{
		const LightHandle handle = lights.Add(light);
		changed_lights.push_back(handle.index);
		return handle;
	}

	EnvironmentHandle Scene::AddEnvironment(lgx::HdrImage panorama)
	{
		assert(panorama.Width() > 0 && panorama.Height() > 0);

		const EnvironmentHandle handle = environments.Add({});
		pending_environments.push_back({ .environment = handle, .panorama = std::move(panorama) });
		return handle;
	}

	ParticleLookHandle Scene::AddParticleLook(const ParticleLook& look)
	{
		assert(look.columns > 0 && look.rows > 0 && look.softness >= 0.0f);

		if (look.texture != TextureHandle{})
		{
			textures.Get(look.texture).particle_look_count++;
		}
		return particle_looks.Add(look);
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
		require_unused("texture", stored_texture.particle_look_count, "particle looks");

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
		if (stored_mesh.is_skinned)
		{
			skinning.RemoveMesh(mesh.index);
		}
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
		const StoredInstance& stored_instance = instances.Get(instance);
		StoredMesh& mesh = meshes.Get(stored_instance.mesh);
		mesh.instance_count--;
		materials.Get(stored_instance.material).instance_count--;

		if (mesh.is_skinned)
		{
			vertex_ranges.Free(skinning.GetInstance(instance.index).first_vertex, u64(Skinning::vertices_per_mesh_vertex) * mesh.vertex_count);
			skinning.RemoveInstance(instance.index);
		}
		instances.Remove(instance);
		are_draws_outdated = true;
	}

	void Scene::RemoveLight(LightHandle light)
	{
		lights.Remove(light);
		changed_lights.push_back(light.index);
	}

	void Scene::RemoveEnvironment(EnvironmentHandle environment)
	{
		EnvironmentTextures& stored_textures = environments.Get(environment);
		const bool was_uploaded = stored_textures.panorama.internal != nullptr;
		if (was_uploaded)
		{
			removed_textures.push_back(std::move(stored_textures.panorama));
			removed_textures.push_back(std::move(stored_textures.reflections));
			removed_textures.push_back(std::move(stored_textures.diffuse));
		}
		std::erase_if(pending_environments, [environment](const EnvironmentUpload& upload) { return upload.environment == environment; });
		environments.Remove(environment);
	}

	void Scene::RemoveParticleLook(ParticleLookHandle look)
	{
		const TextureHandle texture = particle_looks.Get(look).texture;
		const auto user_count = std::ranges::count(particles, look, &Particle::look);
		require_unused("particle look", static_cast<u32>(user_count), "particles");

		if (texture != TextureHandle{})
		{
			textures.Get(texture).particle_look_count--;
		}
		particle_looks.Remove(look);
	}

	static SurfaceType get_surface_type(const Material& material)
	{
		return {
			.is_cutout = material.alpha_cutoff > 0.0f,
			.is_double_sided = material.double_sided,
			.is_transparent = material.transparency != Transparency::None,
		};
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

		if (get_surface_type(value) != get_surface_type(stored_material.material))
		{
			are_draws_outdated = true;
		}
		stored_material.material = value;
		changed_materials.push_back(material.index);
	}

	void Scene::SetTransform(InstanceHandle instance, const lma::mat4& transform)
	{
		SetTransforms({ &instance, 1 }, { &transform, 1 });
	}

	static void require_one_for_each(const char* values, size_t value_count, const char* things, size_t thing_count)
	{
		if (value_count != thing_count)
		{
			FatalError("There are " + std::to_string(value_count) + " " + values + " for " + std::to_string(thing_count) + " " + things);
		}
	}

	void Scene::SetTransforms(std::span<const InstanceHandle> moved_instances, std::span<const lma::mat4> transforms)
	{
		require_one_for_each("transforms", transforms.size(), "instances", moved_instances.size());

		for (size_t i = 0; i < moved_instances.size(); i++)
		{
			instances.Get(moved_instances[i]);
			instance_transforms.Set(moved_instances[i].index, CreateGpuTransform(transforms[i]));
		}
	}

	void Scene::SetPose(InstanceHandle instance, std::span<const lma::mat4> joint_matrices)
	{
		const MeshHandle mesh = instances.Get(instance).mesh;
		if (!meshes.Get(mesh).is_skinned)
		{
			FatalError("The instance can not have a pose, its mesh has no joint weights");
		}
		const u32 joint_count = skinning.GetJointCount(mesh.index);
		if (joint_matrices.size() < joint_count)
		{
			FatalError("The pose has " + std::to_string(joint_matrices.size()) + " joints, but the mesh needs " + std::to_string(joint_count));
		}

		std::ranges::transform(joint_matrices.first(joint_count), skinning.WritePose(instance.index).begin(), CreateGpuTransform);
		are_boxes_outdated = true;
	}

	void Scene::SetPoses(std::span<const InstanceHandle> posed_instances, std::span<const u32> first_joints, std::span<const lma::mat4> joint_matrices)
	{
		require_one_for_each("first joints", first_joints.size(), "instances", posed_instances.size());

		for (size_t i = 0; i < posed_instances.size(); i++)
		{
			const size_t first_joint = std::min<size_t>(first_joints[i], joint_matrices.size());
			SetPose(posed_instances[i], joint_matrices.subspan(first_joint));
		}
	}

	void Scene::SetLight(LightHandle light, const PointLight& value)
	{
		SetGpuLight(light, CreateGpuLight(value));
	}

	void Scene::SetLight(LightHandle light, const SpotLight& value)
	{
		SetGpuLight(light, CreateGpuLight(value));
	}

	void Scene::SetLights(std::span<const LightHandle> changed, std::span<const PointLight> values)
	{
		require_one_for_each("values", values.size(), "lights", changed.size());

		for (size_t i = 0; i < changed.size(); i++)
		{
			SetLight(changed[i], values[i]);
		}
	}

	void Scene::SetLights(std::span<const LightHandle> changed, std::span<const SpotLight> values)
	{
		require_one_for_each("values", values.size(), "lights", changed.size());

		for (size_t i = 0; i < changed.size(); i++)
		{
			SetLight(changed[i], values[i]);
		}
	}

	void Scene::SetGpuLight(LightHandle light, const gpu::LocalLight& value)
	{
		lights.Get(light) = value;
		changed_lights.push_back(light.index);
	}

	void Scene::SetParticles(std::span<const Particle> values)
	{
		for (const Particle& particle : values)
		{
			assert(particle.size >= 0.0f && particle.opacity >= 0.0f && particle.opacity <= 1.0f);
			if (particle.look != ParticleLookHandle{})
			{
				particle_looks.Get(particle.look);
			}
		}

		are_particles_outdated = are_particles_outdated || !particles.empty() || !values.empty();
		particles.assign(values.begin(), values.end());
	}

	void Scene::UploadChanges(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		const std::array<GrowingBuffer*, 5> buffers = {
			&position_buffer,
			&attribute_buffer,
			&index_buffer,
			&material_buffer,
			&light_buffer,
		};
		const bool has_outgrown_buffer = std::ranges::any_of(buffers, [](const GrowingBuffer* buffer) { return buffer->HasOutgrownBuffer(); }) || local_shadows.HasOutgrownBuffer() || instance_transforms.HasOutgrownBuffer() || skinning.HasOutgrownBuffer() || draws.Buffers().HasOutgrownBuffer() || transparent_draws.Buffers().HasOutgrownBuffer() || particle_buffers.HasOutgrownBuffer();
		if (has_outgrown_buffer || !removed_textures.empty())
		{
			ctx.WaitIdle();
			removed_textures.clear();
			std::ranges::for_each(buffers, [](GrowingBuffer* buffer) { buffer->DestroyOutgrownBuffer(); });
			local_shadows.DestroyOutgrownBuffer();
			instance_transforms.DestroyOutgrownBuffers();
			skinning.DestroyOutgrownBuffers();
			draws.Buffers().DestroyOutgrownBuffers();
			transparent_draws.Buffers().DestroyOutgrownBuffers();
			particle_buffers.DestroyOutgrownBuffers();
		}

		UploadTextures(ctx, cmd_buf);
		UploadEnvironments(ctx, cmd_buf);
		UploadMeshes(ctx, cmd_buf);
		UploadMaterials(ctx, cmd_buf);
		instance_transforms.Upload(ctx, cmd_buf);
		skinning.Upload(ctx, cmd_buf, position_buffer.Current(), attribute_buffer.Current());
		UploadDraws(ctx, cmd_buf);
		UploadLights(ctx, cmd_buf);
		UploadParticles(ctx, cmd_buf);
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

	void Scene::UploadEnvironments(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		for (const EnvironmentUpload& upload : pending_environments)
		{
			environments.Get(upload.environment) = environment_filter.CreateTextures(ctx, cmd_buf, upload.panorama);
		}
		pending_environments.clear();
	}

	gpu::Environment Scene::CreateGpuEnvironment()
	{
		const Sky& sky = lighting.sky;
		if (sky.environment == EnvironmentHandle{})
		{
			return { .panorama_texture = gpu::no_texture };
		}

		const EnvironmentTextures& textures = environments.Get(sky.environment);
		if (textures.panorama.internal == nullptr)
		{
			FatalError("The environment of the sky needs UploadChanges before it can be rendered");
		}
		return {
			.panorama_texture = textures.panorama.Index(),
			.reflections_texture = textures.reflections.Index(),
			.diffuse_texture = textures.diffuse.Index(),
			.brightness = sky.environment_brightness,
			.cosine_of_turn = std::cos(sky.environment_turn.ToRadians()),
			.sine_of_turn = std::sin(sky.environment_turn.ToRadians()),
			.roughest_mip = textures.reflections.MipCount() - 1,
		};
	}

	void Scene::UploadMeshes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		/* Skinned instances need room for their vertices too, without an upload */
		const u64 positions_size = vertex_ranges.Capacity() * sizeof(gpu::VertexPosition);
		const u64 attributes_size = vertex_ranges.Capacity() * sizeof(gpu::VertexAttributes);
		const bool has_room = positions_size <= position_buffer.Current().Size() && attributes_size <= attribute_buffer.Current().Size();
		if (pending_meshes.empty() && has_room)
		{
			return;
		}

		position_buffer.BeginWrites(ctx, cmd_buf, positions_size);
		attribute_buffer.BeginWrites(ctx, cmd_buf, attributes_size);
		index_buffer.BeginWrites(ctx, cmd_buf, index_ranges.Capacity() * sizeof(u32));
		for (const MeshUpload& upload : pending_meshes)
		{
			const StoredMesh& mesh = meshes.Get(upload.mesh);
			position_buffer.Write(cmd_buf, upload.positions.data(), upload.positions.size() * sizeof(gpu::VertexPosition), mesh.first_vertex * sizeof(gpu::VertexPosition));
			attribute_buffer.Write(cmd_buf, upload.attributes.data(), upload.attributes.size() * sizeof(gpu::VertexAttributes), mesh.first_vertex * sizeof(gpu::VertexAttributes));
			index_buffer.Write(cmd_buf, upload.indices.data(), upload.indices.size() * sizeof(u32), mesh.first_index * sizeof(u32));
		}
		position_buffer.EndWrites(cmd_buf);
		attribute_buffer.EndWrites(cmd_buf);
		index_buffer.EndWrites(cmd_buf);

		pending_meshes.clear();
	}

	static void sort_without_duplicates(std::vector<u32>& indices)
	{
		std::ranges::sort(indices);
		indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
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
		sort_without_duplicates(changed_indices);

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
			return gpu::no_texture;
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
					return gpu::Material{};
				}
				const Material& material = stored_material->material;
				return gpu::Material{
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
					.opacity = material.opacity,
					.is_glass = material.transparency == Transparency::Glass ? 1u : 0u,
				};
			});
	}

	gpu::Transform Scene::CreateGpuTransform(const lma::mat4& transform)
	{
		gpu::Transform gpu_transform{};
		for (int row = 0; row < 3; row++)
		{
			gpu_transform.rows[row] = { transform[4 * row], transform[4 * row + 1], transform[4 * row + 2], transform[4 * row + 3] };
		}
		return gpu_transform;
	}

	void Scene::UploadDraws(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (are_draws_outdated)
		{
			GroupInstances(ctx, cmd_buf);
		}
		else if (are_boxes_outdated)
		{
			size_t drawn_mesh = 0;
			for (const Skinning::Instance& skinned_instance : skinning.Instances())
			{
				drawn_meshes[drawn_mesh].box = skinned_instance.box;
				drawn_mesh++;
			}
			draws.UploadBoxes(cmd_buf, drawn_meshes);
		}
		are_draws_outdated = false;
		are_boxes_outdated = false;
	}

	void Scene::GroupInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		drawn_meshes.clear();
		drawn_instances.clear();
		transparent_instances.clear();

		surface_type_by_material.assign(materials.SlotCount(), {});
		for (u32 material_index = 0; material_index < materials.SlotCount(); material_index++)
		{
			const StoredMaterial* const material = materials.Find(material_index);
			if (material != nullptr)
			{
				surface_type_by_material[material_index] = get_surface_type(material->material);
			}
		}

		/* A skinned instance has vertices of its own, so it is drawn like a mesh that nothing else uses */
		for (const Skinning::Instance& skinned_instance : skinning.Instances())
		{
			const StoredInstance& instance = *instances.Find(skinned_instance.instance_index);
			const StoredMesh& mesh = meshes.Get(instance.mesh);
			const SurfaceType surface_type = surface_type_by_material[instance.material.index];
			(surface_type.is_transparent ? transparent_instances : drawn_instances).push_back({
				.instance_index = skinned_instance.instance_index,
				.mesh_index = static_cast<u32>(drawn_meshes.size()),
				.surface_type = surface_type,
			});
			drawn_meshes.push_back({
				.first_vertex = skinned_instance.first_vertex,
				.first_index = static_cast<u32>(mesh.first_index),
				.index_count = mesh.index_count,
				.box = skinned_instance.box,
			});
		}

		const u32 skinned_instance_count = static_cast<u32>(drawn_meshes.size());
		drawn_meshes.resize(size_t(skinned_instance_count) + meshes.SlotCount());
		is_skinned_by_mesh.assign(meshes.SlotCount(), false);
		for (u32 mesh_index = 0; mesh_index < meshes.SlotCount(); mesh_index++)
		{
			const StoredMesh* const mesh = meshes.Find(mesh_index);
			if (mesh != nullptr)
			{
				drawn_meshes[skinned_instance_count + mesh_index] = {
					.first_vertex = static_cast<u32>(mesh->first_vertex),
					.first_index = static_cast<u32>(mesh->first_index),
					.index_count = mesh->index_count,
					.box = mesh->box,
				};
				is_skinned_by_mesh[mesh_index] = mesh->is_skinned;
			}
		}

		for (u32 instance_index = 0; instance_index < instances.SlotCount(); instance_index++)
		{
			const StoredInstance* const instance = instances.Find(instance_index);
			if (instance == nullptr || is_skinned_by_mesh[instance->mesh.index])
			{
				continue;
			}

			const SurfaceType surface_type = surface_type_by_material[instance->material.index];
			(surface_type.is_transparent ? transparent_instances : drawn_instances).push_back({
				.instance_index = instance_index,
				.mesh_index = skinned_instance_count + instance->mesh.index,
				.surface_type = surface_type,
			});
		}

		draws.Upload(ctx, cmd_buf, drawn_meshes, drawn_instances);
		transparent_draws.Set(ctx, transparent_instances);
	}

	void Scene::UploadLights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		light_count = lights.SlotCount();
		sort_without_duplicates(changed_lights);
		local_shadows.Upload(ctx, cmd_buf, lights, changed_lights);
		upload_changed(ctx, cmd_buf, light_buffer, light_count, changed_lights, [this](u32 index)
			{
				const gpu::LocalLight* const light = lights.Find(index);
				return light != nullptr ? *light : gpu::LocalLight{};
			});
	}

	void Scene::UploadParticles(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (!are_particles_outdated)
		{
			return;
		}

		uploaded_particles.clear();
		for (const Particle& particle : particles)
		{
			const ParticleLook look = particle.look != ParticleLookHandle{} ? particle_looks.Get(particle.look) : ParticleLook{};
			uploaded_particles.push_back({
				.position = particle.position,
				.size = particle.size,
				.stretch = particle.stretch,
				.turn = particle.turn,
				.color = particle.color,
				.opacity = particle.opacity,
				.emissive = particle.emissive,
				.frame = particle.frame,
				.texture_index = look.texture != TextureHandle{} ? textures.Get(look.texture).texture.Index() : gpu::no_texture,
				.columns = look.columns,
				.rows = look.rows,
				.softness = look.softness,
			});
		}
		particle_buffers.Upload(ctx, cmd_buf, uploaded_particles);
		are_particles_outdated = false;
	}

	u32 Scene::CountDrawnInstances(lgx::GraphicsContext& ctx)
	{
		return draws.CountVisibleInstances(ctx) + transparent_draws.CountVisibleInstances(ctx);
	}
}
