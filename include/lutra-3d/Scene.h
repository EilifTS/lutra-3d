#pragma once
#include <lutra-3d/Fog.h>
#include <lutra-3d/Handle.h>
#include <lutra-3d/JointWeights.h>
#include <lutra-3d/Lighting.h>
#include <lutra-3d/Material.h>
#include <lutra-3d/Particle.h>
#include <lutra-3d/PipelineCreation.h>
#include <lutra-3d/Texture.h>
#include <lutra-3d/Transform.h>
#include <lutra-3d/Vertex.h>
#include <lutra-3d/Water.h>
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-3d/internal/EnvironmentFilter.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/InstanceDraws.h>
#include <lutra-3d/internal/InstanceTransforms.h>
#include <lutra-3d/internal/LocalShadows.h>
#include <lutra-3d/internal/ParticleBuffers.h>
#include <lutra-3d/internal/RangeAllocator.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-3d/internal/Skinning.h>
#include <lutra-3d/internal/SlotMap.h>
#include <lutra-3d/internal/SurfaceType.h>
#include <lutra-3d/internal/TransparentDraws.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-gfx/HdrImage.h>
#include <lutra-gfx/Image.h>
#include <lutra-gfx/Texture.h>
#include <lutra-math/Matrix.h>
#include <array>
#include <optional>
#include <span>
#include <vector>

namespace l3d
{
	struct Instance
	{
		MeshHandle mesh{};
		MaterialHandle material{};

		/* From the space of the mesh to that of the scene. A transform that mirrors, such as one with a negative scale,
		   shows the inside of the mesh instead of the outside. */
		lma::mat4 transform{ Transform{}.ToMatrix() };
	};

	/* Everything that a Renderer can draw. An instance is a mesh with a material somewhere in the scene, and any number of
	   them can use the same mesh and material.

	   Handles that are not in the scene stop the program with a message, in release builds too. So do values that can not be
	   drawn, such as a mesh with an index without a vertex. Changes are only seen after UploadChanges. */
	class Scene
	{
	public:
		explicit Scene(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation = PipelineCreation::AtOnce);

		/* The texture gets mips too, so that it looks right from far away */
		TextureHandle AddTexture(lgx::Image image, TextureContent content, TextureWrap wrap = TextureWrap::Repeat);

		/* The indices make triangles, whose vertices go counterclockwise when seen from the front. The back is not drawn,
		   unless the material is double sided. */
		MeshHandle AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices);

		/* A mesh that bends with its joints, with joint weights for each vertex. SetPose moves the joints of an instance. */
		MeshHandle AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices, std::span<const JointWeights> joint_weights);

		MaterialHandle AddMaterial(const Material& material);
		InstanceHandle AddInstance(const Instance& instance);

		/* The handles are in the order of the instances */
		std::vector<InstanceHandle> AddInstances(std::span<const Instance> added_instances);

		/* The time that a light without shadows takes depends on how much of the view its range covers */
		LightHandle AddLight(const PointLight& light);
		LightHandle AddLight(const SpotLight& light);

		/* For Sky::environment. The image has every direction in it, with up at the top, and is usually twice as wide as it is
		   high. A camera that is not rotated looks at its middle. Light brighter than 65504 becomes that. */
		EnvironmentHandle AddEnvironment(lgx::HdrImage panorama);

		ParticleLookHandle AddParticleLook(const ParticleLook& look);

		/* Meshes and materials can not be removed while an instance uses them, looks not while a particle does, textures not
		   while a material or look does, and the environment of the sky has to be another one before the next Render. The next
		   UploadChanges waits for the GPU to finish if a texture or environment was removed. */
		void RemoveTexture(TextureHandle texture);
		void RemoveMesh(MeshHandle mesh);
		void RemoveMaterial(MaterialHandle material);
		void RemoveInstance(InstanceHandle instance);
		void RemoveLight(LightHandle light);
		void RemoveEnvironment(EnvironmentHandle environment);
		void RemoveParticleLook(ParticleLookHandle look);

		bool Contains(TextureHandle texture) const { return textures.Contains(texture); }
		bool Contains(MeshHandle mesh) const { return meshes.Contains(mesh); }
		bool Contains(MaterialHandle material) const { return materials.Contains(material); }
		bool Contains(InstanceHandle instance) const { return instances.Contains(instance); }
		bool Contains(LightHandle light) const { return lights.Contains(light); }
		bool Contains(EnvironmentHandle environment) const { return environments.Contains(environment); }
		bool Contains(ParticleLookHandle look) const { return particle_looks.Contains(look); }

		void SetMaterial(MaterialHandle material, const Material& value);
		void SetTransform(InstanceHandle instance, const lma::mat4& transform);

		/* There has to be a transform for every handle */
		void SetTransforms(std::span<const InstanceHandle> moved_instances, std::span<const lma::mat4> transforms);

		/* Takes each vertex to where the joints that it follows do, blended by their weights. The matrices are in the space of
		   the mesh, before the transform of the instance, and start from the vertices as they were added. For a skeleton that
		   is where the joint is now, times the inverse of where it was in the mesh.

		   The mesh has to have joint weights. There have to be matrices for all of its joints, and can be more. */
		void SetPose(InstanceHandle instance, std::span<const lma::mat4> joint_matrices);

		/* The poses are all in the same joint matrices. That of each instance starts at its first joint, so instances that
		   move together can share one. */
		void SetPoses(std::span<const InstanceHandle> posed_instances, std::span<const u32> first_joints, std::span<const lma::mat4> joint_matrices);

		/* A light can change from one kind to the other */
		void SetLight(LightHandle light, const PointLight& value);
		void SetLight(LightHandle light, const SpotLight& value);

		/* There has to be a value for every handle */
		void SetLights(std::span<const LightHandle> changed, std::span<const PointLight> values);
		void SetLights(std::span<const LightHandle> changed, std::span<const SpotLight> values);

		/* Replaces all the particles in the scene, which is meant to be done in every frame. They can be in any order. */
		void SetParticles(std::span<const Particle> values);

		/* Records the upload of what changed since the last call. Call it once per frame, before rendering the scene, and
		   not again before that command buffer has been submitted. */
		void UploadChanges(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);

		/* The number of instances in the last Render of the scene, without those that are only in its shadows. The others
		   were outside of its view. This waits for the GPU, so it is only for tests and tools, and the command buffer has to
		   be submitted first. */
		u32 CountDrawnInstances(lgx::GraphicsContext& ctx);

		/* Used by the next Render, without an upload */
		Lighting lighting{};
		std::optional<Water> water{};
		std::optional<Fog> fog{};

	private:
		friend class Renderer;

		struct StoredTexture
		{
			lgx::Texture texture{};
			TextureWrap wrap{};
			u32 material_count{};
			u32 particle_look_count{};
		};

		struct StoredMesh
		{
			u64 first_vertex{};
			u32 vertex_count{};
			u64 first_index{};
			u32 index_count{};
			gpu::Box box{};
			bool is_skinned{};
			u32 instance_count{};
		};

		struct StoredMaterial
		{
			Material material{};
			u32 instance_count{};
		};

		struct StoredInstance
		{
			MeshHandle mesh{};
			MaterialHandle material{};
		};

		static gpu::Transform CreateGpuTransform(const lma::mat4& transform);

		static gpu::LocalLight CreateGpuLight(const PointLight& light);
		static gpu::LocalLight CreateGpuLight(const SpotLight& light);
		LightHandle AddGpuLight(const gpu::LocalLight& light);
		void SetGpuLight(LightHandle light, const gpu::LocalLight& value);

		struct TextureUpload
		{
			TextureHandle texture{};
			lgx::Image image{};
			TextureContent content{};
		};

		struct EnvironmentUpload
		{
			EnvironmentHandle environment{};
			lgx::HdrImage panorama{};
		};

		struct MeshUpload
		{
			MeshHandle mesh{};
			std::vector<gpu::VertexPosition> positions{};
			std::vector<gpu::VertexAttributes> attributes{};
			std::vector<u32> indices{};
		};

		/* The index and sampler of a texture, as SampleTexture of Scene.hlsli takes it */
		u32 PackTexture(TextureHandle texture);

		/* The environment of the sky */
		gpu::Environment CreateGpuEnvironment();

		void UploadTextures(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadEnvironments(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadMeshes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadMaterials(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void GroupInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadDraws(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadLights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadParticles(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);

		SlotMap<TextureTag, StoredTexture> textures{ "texture" };
		SlotMap<MeshTag, StoredMesh> meshes{ "mesh" };
		SlotMap<MaterialTag, StoredMaterial> materials{ "material" };
		SlotMap<InstanceTag, StoredInstance> instances{ "instance" };
		SlotMap<LightTag, gpu::LocalLight> lights{ "light" };
		SlotMap<EnvironmentTag, EnvironmentTextures> environments{ "environment" };
		SlotMap<ParticleLookTag, ParticleLook> particle_looks{ "particle look" };

		RangeAllocator vertex_ranges{};
		RangeAllocator index_ranges{};

		std::vector<TextureUpload> pending_textures{};
		std::vector<EnvironmentUpload> pending_environments{};
		std::vector<MeshUpload> pending_meshes{};
		std::vector<u32> changed_materials{};
		std::vector<u32> changed_lights{};
		bool are_draws_outdated{ false };
		bool are_boxes_outdated{ false };

		RetiredResources retired{};

		GrowingBuffer position_buffer;
		GrowingBuffer attribute_buffer;
		GrowingBuffer index_buffer;
		GrowingBuffer material_buffer;

		EnvironmentFilter environment_filter;
		InstanceTransforms instance_transforms;
		Skinning skinning;

		/* The skinned instances come first, in the order of the skinning, and then the meshes by their index */
		std::vector<InstanceDraws::Mesh> drawn_meshes{};

		/* Only used to group the instances, and kept to not allocate memory each time. The meshes and materials are looked
		   up for every instance, which is much faster when only what is needed of them follows each other. */
		std::vector<InstanceDraws::Instance> drawn_instances{};
		std::vector<u8> is_skinned_by_mesh{};
		std::vector<SurfaceType> surface_type_by_material{};
		std::vector<InstanceDraws::Instance> transparent_instances{};
		InstanceDraws draws;
		TransparentDraws transparent_draws;

		GrowingBuffer light_buffer;
		u32 light_count{};
		LocalShadows local_shadows;

		std::vector<Particle> particles{};
		bool are_particles_outdated{ false };
		ParticleBuffers particle_buffers;

		/* Only used to upload the particles, and kept to not allocate memory each time */
		std::vector<gpu::Particle> uploaded_particles{};
	};
}
