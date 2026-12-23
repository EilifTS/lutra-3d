#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-3d/Lighting.h>
#include <lutra-3d/Material.h>
#include <lutra-3d/Texture.h>
#include <lutra-3d/Transform.h>
#include <lutra-3d/Vertex.h>
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/RangeAllocator.h>
#include <lutra-3d/internal/SlotMap.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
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

	   Handles that are not in the scene stop the program. Changes are only seen after UploadChanges. */
	class Scene
	{
	public:
		explicit Scene(lgx::GraphicsContext& ctx);

		/* The texture gets mips too, so that it looks right from far away */
		TextureHandle AddTexture(lgx::Image image, TextureContent content, TextureWrap wrap = TextureWrap::Repeat);

		/* The indices make triangles, whose vertices go counterclockwise when seen from the front. The back is not drawn,
		   unless the material is double sided. */
		MeshHandle AddMesh(std::span<const Vertex> vertices, std::span<const u32> indices);
		MaterialHandle AddMaterial(const Material& material);
		InstanceHandle AddInstance(const Instance& instance);

		/* The time that a light takes depends on how much of the view its range covers */
		LightHandle AddLight(const PointLight& light);
		LightHandle AddLight(const SpotLight& light);

		/* Meshes and materials can not be removed while an instance uses them, and textures not while a material does.
		   The next UploadChanges waits for the GPU to finish if a texture was removed. */
		void RemoveTexture(TextureHandle texture);
		void RemoveMesh(MeshHandle mesh);
		void RemoveMaterial(MaterialHandle material);
		void RemoveInstance(InstanceHandle instance);
		void RemoveLight(LightHandle light);

		bool Contains(TextureHandle texture) const { return textures.Contains(texture); }
		bool Contains(MeshHandle mesh) const { return meshes.Contains(mesh); }
		bool Contains(MaterialHandle material) const { return materials.Contains(material); }
		bool Contains(InstanceHandle instance) const { return instances.Contains(instance); }
		bool Contains(LightHandle light) const { return lights.Contains(light); }

		void SetMaterial(MaterialHandle material, const Material& value);
		void SetTransform(InstanceHandle instance, const lma::mat4& transform);

		/* A light can change from one kind to the other */
		void SetLight(LightHandle light, const PointLight& value);
		void SetLight(LightHandle light, const SpotLight& value);

		/* Records the upload of what changed since the last call. Call it once per frame, before rendering the scene, and
		   not again before that command buffer has been submitted. */
		void UploadChanges(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);

		/* The number of instances in the last Render of the scene, without those that are only in its shadows. The others
		   were outside of its view. This waits for the GPU, so it is only for tests and tools, and the command buffer has to
		   be submitted first. */
		u32 CountDrawnInstances(lgx::GraphicsContext& ctx);

		/* Used by the next Render, without an upload */
		Lighting lighting{};

	private:
		friend class Renderer;

		struct StoredTexture
		{
			lgx::Texture texture{};
			TextureWrap wrap{};
			u32 material_count{};
		};

		/* Along the axes of a mesh, as laid out in Scene.hlsli */
		struct GpuBox
		{
			lma::vec3 center{};
			float unused0{};
			lma::vec3 half_size{};
			float unused1{};
		};
		static GpuBox GetBoxAround(std::span<const Vertex> vertices);

		struct StoredMesh
		{
			u64 first_vertex{};
			u32 vertex_count{};
			u64 first_index{};
			u32 index_count{};
			GpuBox box{};
			u32 instance_count{};
		};

		struct StoredMaterial
		{
			Material material{};
			u32 instance_count{};
		};

		struct StoredInstance
		{
			Instance instance{};

			/* What it was at the last UploadChanges, if it was there already */
			std::optional<lma::mat4> uploaded_transform{};
		};

		/* As laid out in Scene.hlsli */
		struct GpuVertex
		{
			lma::vec3 position{};
			u32 octahedral_normal{};
			lma::vec2 texture_coordinates{};
		};

		struct GpuMaterial
		{
			lma::vec3 base_color{};
			float metallic{};
			lma::vec3 emissive{};
			float roughness{};
			u32 base_color_texture{};
			u32 metallic_roughness_texture{};
			u32 normal_texture{};
			u32 occlusion_texture{};
			u32 emissive_texture{};
			float normal_scale{};
			float occlusion_strength{};
			float alpha_cutoff{};
		};

		struct GpuTransform
		{
			lma::vec4 rows[3]{};
		};
		static GpuTransform CreateGpuTransform(const lma::mat4& transform);

		struct GpuInstance
		{
			GpuTransform transform{};
			u32 material_index{};
			u32 unused[3]{};
		};

		struct GpuCandidate
		{
			u32 instance_index{};
			u32 draw_index{};
		};

		/* A light without a range is not there. As laid out in LocalLights.hlsl. */
		struct GpuLight
		{
			lma::vec3 position{};
			float range{};
			lma::vec3 intensity{};
			float cone_scale{};
			lma::vec3 direction{};
			float cone_offset{};
		};
		static GpuLight CreateGpuLight(const PointLight& light);
		static GpuLight CreateGpuLight(const SpotLight& light);
		LightHandle AddGpuLight(const GpuLight& light);
		void SetGpuLight(LightHandle light, const GpuLight& value);

		struct TextureUpload
		{
			TextureHandle texture{};
			lgx::Image image{};
			TextureContent content{};
		};

		struct MeshUpload
		{
			MeshHandle mesh{};
			std::vector<GpuVertex> vertices{};
			std::vector<u32> indices{};
		};

		/* What a material needs its own pipeline for */
		struct SurfaceType
		{
			bool is_cutout{};
			bool is_double_sided{};

			static constexpr u32 count = 4;
			u32 Index() const { return (is_cutout ? 1 : 0) + (is_double_sided ? 2 : 0); }
			static SurfaceType FromIndex(u32 index) { return { .is_cutout = index % 2 == 1, .is_double_sided = index / 2 == 1 }; }
		};
		static SurfaceType GetSurfaceType(const Material& material);

		/* The draws with the same type of surface, which follow each other. Each draws every visible instance of one mesh. */
		struct DrawRange
		{
			SurfaceType surface_type{};
			u32 first_draw{};
			u32 draw_count{};
		};

		/* The index and sampler of a texture, as SampleTexture of Scene.hlsli takes it */
		u32 PackTexture(TextureHandle texture);

		void UploadTextures(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadMeshes(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadMaterials(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void GroupInstances(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);
		void UploadLights(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf);

		SlotMap<TextureTag, StoredTexture> textures{ "texture" };
		SlotMap<MeshTag, StoredMesh> meshes{ "mesh" };
		SlotMap<MaterialTag, StoredMaterial> materials{ "material" };
		SlotMap<InstanceTag, StoredInstance> instances{ "instance" };
		SlotMap<LightTag, GpuLight> lights{ "light" };

		RangeAllocator vertex_ranges{};
		RangeAllocator index_ranges{};

		std::vector<TextureUpload> pending_textures{};
		std::vector<MeshUpload> pending_meshes{};
		std::vector<u32> changed_materials{};
		std::vector<u32> changed_instances{};
		std::vector<InstanceHandle> added_or_moved_instances{};
		std::vector<u32> outdated_previous_transforms{};
		std::vector<u32> changed_lights{};
		bool are_draws_outdated{ false };

		/* Kept until the GPU is done with them */
		std::vector<lgx::Texture> removed_textures{};

		GrowingBuffer vertex_buffer;
		GrowingBuffer index_buffer;
		GrowingBuffer material_buffer;
		GrowingBuffer instance_buffer;

		/* Where the instances were at the UploadChanges before the last one */
		GrowingBuffer previous_transform_buffer;

		/* What the renderer picks the visible instances from */
		GrowingBuffer candidate_buffer;
		u32 candidate_count{};

		/* The box and arguments of each draw. The arguments have no instances yet. */
		GrowingBuffer draw_box_buffer;
		GrowingBuffer empty_draw_arguments_buffer;
		std::vector<DrawRange> draw_ranges{};
		u32 draw_count{};

		/* Written by the renderer, for one view after the other. The indices of the visible instances of a draw start at its first instance. */
		GrowingBuffer draw_arguments_buffer;
		GrowingBuffer visible_instance_buffer;

		GrowingBuffer light_buffer;
		u32 light_count{};
	};
}
