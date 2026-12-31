/* The push constants of each shader, and the numbers that its draw or dispatch depends on. Like BufferLayouts.h, this is
   for both C++ and HLSL. */
#pragma once
#include <lutra-3d/internal/BufferLayouts.h>

#ifdef __cplusplus
namespace l3d::gpu
{
#endif

	struct CullingConstants
	{
		uint view_buffer;
		uint view_index;
		uint plane_count;
		uint instance_buffer;
		uint candidate_buffer;
		uint draw_box_buffer;
		uint draw_arguments_buffer;
		uint visible_instance_buffer;
		uint material_buffer;
		uint wind_buffer;
		uint candidate_count;
	};
	static const uint culling_group_size = 64;

	struct InstanceUpdatesConstants
	{
		uint update_buffer;
		uint instance_buffer;
		uint previous_transform_buffer;
		uint update_count;
	};
	static const uint instance_updates_group_size = 64;

	struct SkinningConstants
	{
		uint position_buffer;
		uint attribute_buffer;
		uint joint_weight_buffer;
		uint joint_buffer;
		uint first_joint;
		uint first_joint_weights;
		uint first_mesh_vertex;

		/* Of the instance, whose positions in this image are followed by those in the last one */
		uint first_vertex;
		uint vertex_count;

		/* Whether it has a pose to move to. Without one, the last positions become those of this image. */
		uint has_moved;
		uint has_last_image;
	};
	static const uint skinning_group_size = 64;

	/* Of the shaders that draw instances */
	struct GeometryConstants
	{
		uint view_buffer;
		uint view_index;
		uint position_buffer;
		uint attribute_buffer;
		uint material_buffer;
		uint instance_buffer;
		uint previous_transform_buffer;
		uint visible_instance_buffer;
		uint wind_buffer;
	};

	struct TransparentConstants
	{
		GeometryConstants geometry;
		uint lighting_buffer;
		uint light_buffer;
		uint light_count;
	};

	struct ParticleConstants
	{
		uint particle_buffer;
		uint view_buffer;
		uint lighting_buffer;
		uint light_buffer;
		uint light_count;
		uint depth_texture;
		float exposure;
	};

	/* Of the square that a particle is, which is two triangles */
	static const uint particle_corner_count = 4;
	static const uint particle_index_count = 6;

	/* Of all the polygon particles with one mesh */
	struct PolygonParticleConstants
	{
		uint view_buffer;
		uint view_index;
		uint position_buffer;
		uint particle_buffer;
		uint first_vertex;
		uint first_particle;
	};

	/* What the instances were drawn to */
	struct GeometryTextures
	{
		uint base_color_metallic;
		uint normal_roughness_occlusion;
		uint depth;
	};

	struct AmbientOcclusionConstants
	{
		GeometryTextures textures;
		uint lighting_buffer;

		/* How far apart things can be to hide the sky from each other */
		float distance;

		/* From -0.5 to 0.5, to look in other directions and at other distances than in the last image */
		float direction_shift;
		float step_shift;
	};

	struct AmbientOcclusionBlurConstants
	{
		GeometryTextures textures;
		uint lighting_buffer;
		uint occlusion_texture;
		float distance;
	};

	struct LightingConstants
	{
		GeometryTextures textures;
		uint view_buffer;
		uint lighting_buffer;

		/* How much of the skylight reaches each pixel, and then how much of what it reflects is the sky. It is no_texture if
		   nothing hides the sky. */
		uint occlusion_texture;
	};

	struct BlurredLightConstants
	{
		uint source_texture;
		uint source_mip;
		uint target_image;

		/* Whether the source is the image itself, which is only copied */
		uint is_first;
	};
	static const uint blurred_light_group_size = 8;

	struct ScreenReflectionsConstants
	{
		GeometryTextures textures;
		uint view_buffer;
		uint lighting_buffer;

		/* The one that was used for the light that is already there */
		uint occlusion_texture;

		/* The image so far, with blurrier mips */
		uint blurred_light_texture;

		/* How far away something can be to be reflected */
		float distance;

		/* Relative to the camera. Reflections end there, since the water is not in the image yet. */
		float lowest_height;

		/* Whether this image is blended with those before it. They have different shifts, from -0.5 to 0.5, to look in other
		   directions and at other distances. */
		uint has_history;
		float pattern_shift[2];
	};

	struct LocalLightConstants
	{
		GeometryTextures textures;
		uint view_buffer;
		uint lighting_buffer;
		uint light_buffer;
	};

	/* The shape around a light consists of rings with squares between them, which are two triangles each */
	static const uint light_shape_ring_count = 5;
	static const uint light_shape_side_count = 12;
	static const uint light_shape_vertex_count = 6 * light_shape_ring_count * light_shape_side_count;

	struct WaterBackgroundConstants
	{
		uint light_texture;
		uint depth_texture;
	};

	struct WaterConstants
	{
		uint view_buffer;
		uint lighting_buffer;
		uint light_buffer;
		uint light_count;
		uint water_buffer;
		uint wave_tile_buffer;

		/* Copies of the image without the water */
		uint light_behind_texture;
		uint depth_behind_texture;

		/* What ScreenReflection.hlsli needs. The first is no_texture if only the sky and the lights are reflected. */
		uint blurred_light_texture;
		uint normal_texture;
		float reflection_distance;
	};

	/* The surface consists of rings around the camera with squares between them, and is drawn in equal sectors. The rings go
	   to a few thousand times the height of the camera, and the last one is at the horizon. */
	static const uint water_sector_count = 16;
	static const uint water_segments_per_sector = 16;
	static const uint water_ring_count = 340;
	static const uint water_index_count = 6 * water_ring_count * water_segments_per_sector;

	struct WaveSpectrumConstants
	{
		uint wave_spectrum_buffer;
		uint wave_tile_buffer;
		uint transform_buffer;
	};

	struct WaveTransformConstants
	{
		uint transform_buffer;
		uint tile;
		uint offset_image;
		uint slope_image;
	};

	/* The number of texels along each side of a tile, a power of two */
	static const uint wave_tile_resolution = 128;

	struct SkyWeightsConstants
	{
		uint sky_weights_image;
	};
	static const uint sky_weights_group_size = 8;

	struct EnvironmentReflectionsConstants
	{
		uint panorama_texture;

		/* The mip that is written to, which decides how rough the surface is */
		uint reflections_image;
		uint mip;
		uint roughest_mip;
	};

	struct EnvironmentDiffuseConstants
	{
		uint panorama_texture;
		uint diffuse_image;
	};
	static const uint environment_group_size = 8;

	struct TemporalAntialiasingConstants
	{
		uint light_texture;
		uint motion_texture;
		uint depth_texture;
		uint history_texture;
		uint view_buffer;
		uint lighting_buffer;
		float exposure;
		uint has_history;

		/* How much of each pixel are particles. It is no_texture without any. */
		uint particle_share_texture;
	};

	struct BloomDownsampleConstants
	{
		uint source_texture;
		uint source_mip;
		uint target_image;

		/* Whether the source is the image itself */
		uint is_first;
		float exposure;
	};

	struct BloomUpsampleConstants
	{
		uint source_texture;
		uint source_mip;
		uint target_image;

		/* How much of the light in the target is replaced */
		float blurrier_share;
	};
	static const uint bloom_group_size = 8;

	struct FogConstants
	{
		GeometryTextures textures;
		uint lighting_buffer;
	};

	struct TonemappingConstants
	{
		uint light_texture;

		/* It is no_texture without bloom */
		uint bloom_texture;
		float bloom;
		float exposure;

		/* Of the color grading */
		float3 tint;
		float contrast;
		float saturation;

		uint is_target_srgb;
	};

	struct LineConstants
	{
		/* Like those of a View, but without the offset of the antialiasing, which is done before the lines */
		Matrix clip_from_relative;
		float3 camera_position;

		uint line_buffer;
		uint depth_texture;
		uint is_target_srgb;
	};
	static const uint line_vertex_count = 2;

#ifdef __cplusplus
}
#endif
