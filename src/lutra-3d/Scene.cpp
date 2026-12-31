#include <lutra-3d/Scene.h>
#include <lutra-3d/internal/FatalError.h>
#include <lutra-3d/internal/GpuConversions.h>
#include <lutra-gfx/GpuTimer.h>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <string>
#include <utility>

#include "ChangedElements.h"

namespace l3d
{
	static constexpr u64 initial_material_count = 1 << 8;
	static constexpr u64 initial_light_count = 1 << 8;
	static constexpr u64 initial_line_count = 1 << 8;

	Scene::Scene(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: mesh_buffers(ctx)
		, material_buffer(ctx, initial_material_count * sizeof(gpu::Material), lgx::ResourceUsage::ShaderRead)
		, environment_filter(ctx, pipeline_creation)
		, instance_transforms(ctx, pipeline_creation)
		, skinning(ctx, pipeline_creation)
		, draws(ctx)
		, transparent_draws(ctx)
		, light_buffer(ctx, initial_light_count * sizeof(gpu::LocalLight), lgx::ResourceUsage::ShaderRead)
		, local_shadows(ctx)
		, particle_buffers(ctx)
		, polygon_particle_draws(ctx)
		, line_buffer(ctx, initial_line_count * sizeof(gpu::Line), lgx::ResourceUsage::ShaderRead)
	{
	}

	TextureHandle Scene::AddTexture(lgx::Image image, TextureContent content, TextureWrap wrap)
	{
		Require(image.Width() > 0 && image.Height() > 0, "The image of a texture is empty");

		const TextureHandle handle = textures.Add({ .wrap = wrap });
		pending_textures.push_back({ .texture = handle, .image = std::move(image), .content = content });
		return handle;
	}

	MeshHandle Scene::AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices)
	{
		return meshes.Add({ .geometry = mesh_buffers.Add(vertices, indices) });
	}

	MeshHandle Scene::AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices, std::span<const JointWeights> joint_weights)
	{
		const MeshHandle mesh = AddMesh(vertices, indices);
		StoredMesh& stored_mesh = meshes.Get(mesh);
		stored_mesh.is_skinned = true;
		skinning.AddMesh(mesh.index, static_cast<u32>(stored_mesh.geometry.first_vertex), vertices, joint_weights);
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
			const u64 first_vertex = mesh_buffers.AllocateVertices(u64(Skinning::vertices_per_mesh_vertex) * mesh.geometry.vertex_count);
			skinning.AddInstance(handle.index, instance.mesh.index, static_cast<u32>(first_vertex));
		}
		instance_transforms.Add(handle.index, CreateGpuTransform(instance.transform), instance.material.index, mesh.is_skinned ? mesh.geometry.vertex_count : 0);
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
		Require(panorama.Width() > 0 && panorama.Height() > 0, "The panorama of an environment is empty");

		const EnvironmentHandle handle = environments.Add({});
		pending_environments.push_back({ .environment = handle, .panorama = std::move(panorama) });
		return handle;
	}

	ParticleLookHandle Scene::AddParticleLook(const ParticleLook& look)
	{
		Require(look.columns > 0 && look.rows > 0, "A particle look needs at least one row and column");
		Require(look.softness >= 0.0f, "The softness of a particle look is negative");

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
			retired.Add(std::move(stored_texture.texture));
		}
		std::erase_if(pending_textures, [texture](const TextureUpload& upload) { return upload.texture == texture; });
		textures.Remove(texture);
	}

	void Scene::RemoveMesh(MeshHandle mesh)
	{
		const StoredMesh& stored_mesh = meshes.Get(mesh);
		require_unused("mesh", stored_mesh.instance_count, "instances");
		const auto particle_count = std::ranges::count(polygon_particles, mesh, &PolygonParticle::mesh);
		require_unused("mesh", static_cast<u32>(particle_count), "polygon particles");

		mesh_buffers.Remove(stored_mesh.geometry);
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
			mesh_buffers.FreeVertices(skinning.GetInstance(instance.index).first_vertex, u64(Skinning::vertices_per_mesh_vertex) * mesh.geometry.vertex_count);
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
			retired.Add(std::move(stored_textures.panorama));
			retired.Add(std::move(stored_textures.reflections));
			retired.Add(std::move(stored_textures.diffuse));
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

		if (GetSurfaceType(value) != GetSurfaceType(stored_material.material))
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
			Require(particle.size >= 0.0f, "The size of a particle is negative");
			Require(particle.opacity >= 0.0f && particle.opacity <= 1.0f, "The opacity of a particle has to be from 0 to 1");
			if (particle.look != ParticleLookHandle{})
			{
				particle_looks.Get(particle.look);
			}
		}

		are_particles_outdated = are_particles_outdated || !particles.empty() || !values.empty();
		particles.assign(values.begin(), values.end());
	}

	void Scene::SetPolygonParticles(std::span<const PolygonParticle> values)
	{
		for (const PolygonParticle& particle : values)
		{
			Require(particle.size >= 0.0f, "The size of a polygon particle is negative");
			meshes.Get(particle.mesh);
		}

		are_polygon_particles_outdated = are_polygon_particles_outdated || !polygon_particles.empty() || !values.empty();
		polygon_particles.assign(values.begin(), values.end());
	}

	void Scene::SetLines(std::span<const Line> values)
	{
		are_lines_outdated = are_lines_outdated || !lines.empty() || !values.empty();
		lines.clear();
		for (const Line& line : values)
		{
			lines.push_back(CreateGpuLine(line));
		}
	}

	void Scene::UploadChanges(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		retired.DestroyAll(ctx);

		const lgx::GpuTimer timer(cmd_buf, "Scene changes");
		UploadTextures(ctx, cmd_buf);
		UploadEnvironments(ctx, cmd_buf);
		mesh_buffers.Upload(ctx, cmd_buf, retired);
		UploadMaterials(ctx, cmd_buf);
		instance_transforms.Upload(ctx, cmd_buf, retired);
		skinning.Upload(ctx, cmd_buf, retired, mesh_buffers.Positions(), mesh_buffers.Attributes());
		UploadDraws(ctx, cmd_buf);
		UploadLights(ctx, cmd_buf);
		UploadParticles(ctx, cmd_buf);
		UploadPolygonParticles(ctx, cmd_buf);
		UploadLines(ctx, cmd_buf);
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
		UploadChanged(ctx, cmd_buf, retired, material_buffer, materials.SlotCount(), changed_materials, [this](u32 index)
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
					.is_flat = material.flat_shading ? 1u : 0u,
					.sway = material.sway,
				};
			});
	}

	void Scene::UploadDraws(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (are_draws_outdated)
		{
			drawn_instances.Collect(meshes, materials, instances, skinning);
			draws.Upload(ctx, cmd_buf, retired, drawn_instances.Meshes(), drawn_instances.Opaque());
			transparent_draws.Set(ctx, retired, drawn_instances.Transparent());
		}
		else if (are_boxes_outdated)
		{
			drawn_instances.UpdateBoxes(skinning);
			draws.UploadBoxes(cmd_buf, drawn_instances.Meshes());
		}
		are_draws_outdated = false;
		are_boxes_outdated = false;
	}

	void Scene::UploadLights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		light_count = lights.SlotCount();
		SortWithoutDuplicates(changed_lights);
		local_shadows.Upload(ctx, cmd_buf, retired, lights, changed_lights);
		UploadChanged(ctx, cmd_buf, retired, light_buffer, light_count, changed_lights, [this](u32 index)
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
			const u32 texture_index = look.texture != TextureHandle{} ? textures.Get(look.texture).texture.Index() : gpu::no_texture;
			uploaded_particles.push_back(CreateGpuParticle(particle, look, texture_index));
		}
		particle_buffers.Upload(ctx, cmd_buf, retired, uploaded_particles);
		are_particles_outdated = false;
	}

	void Scene::UploadPolygonParticles(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (are_polygon_particles_outdated)
		{
			polygon_particle_draws.Upload(ctx, cmd_buf, retired, polygon_particles, meshes);
		}
		are_polygon_particles_outdated = false;
	}

	void Scene::UploadLines(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		if (!are_lines_outdated)
		{
			return;
		}

		const u64 size = lines.size() * sizeof(gpu::Line);
		line_buffer.Reserve(ctx, retired, size);
		line_buffer.Replace(cmd_buf, lines.data(), size);
		line_count = static_cast<u32>(lines.size());
		are_lines_outdated = false;
	}

	u32 Scene::CountDrawnInstances(lgx::GraphicsContext& ctx)
	{
		return draws.CountVisibleInstances(ctx) + transparent_draws.CountVisibleInstances(ctx);
	}
}
