/* What the renderer writes to buffers for the shaders to read. Both C++ and HLSL include this file, so that there is only
   one definition of each layout. The shaders have to be compiled again when it changes.

   HLSL aligns vectors and structs to more bytes than C++ does, which can leave gaps between and after them. Unused members
   have to fill those, and the tests fail where one is missing. */
#pragma once

#ifdef __cplusplus
#include <lutra-math/Matrix.h>
#include <lutra-math/Types.h>
#include <lutra-math/Vector.h>

namespace l3d::gpu
{
	using uint = u32;
	using uint2 = lma::uint2;
	using uint3 = lma::uint3;
	using uint4 = lma::uint4;
	using float2 = lma::vec2;
	using float3 = lma::vec3;
	using float4 = lma::vec4;
	using Matrix = lma::mat4;
	static_assert(alignof(uint2) == 4 && alignof(uint3) == 4 && alignof(uint4) == 4 && alignof(float2) == 4 && alignof(float3) == 4 && alignof(float4) == 4 && alignof(Matrix) == 4);
#else
	typedef row_major float4x4 Matrix;
#endif

	/* In a buffer of its own, since shadows and motion need nothing else of a vertex */
	struct VertexPosition
	{
		/* An array, since a float3 would leave a gap after it */
		float coordinates[3];
	};

	/* The rest of a vertex, at the same index as its position */
	struct VertexAttributes
	{
		uint octahedral_normal;

		/* An array, since a float2 would leave a gap before it */
		float texture_coordinates[2];
	};

	/* How much a vertex follows each joint. The joints with a weight of 0 are 0 too. */
	struct JointWeights
	{
		uint4 joints;
		float4 weights;
	};

	/* Instead of the index of a texture in a material */
	static const uint no_texture = 0xFFFFFFFF;

	struct Material
	{
		float3 base_color;
		float metallic;
		float3 emissive;
		float roughness;

		/* For SampleTexture of SurfaceTextures.hlsli */
		uint base_color_texture;
		uint metallic_roughness_texture;
		uint normal_texture;
		uint occlusion_texture;
		uint emissive_texture;

		float normal_scale;
		float occlusion_strength;
		float alpha_cutoff;

		/* Only used with transparency */
		float opacity;
		uint is_glass;

		uint is_flat;
		float sway;
	};

	/* From the axes of a mesh to those of the scene */
	struct Transform
	{
		/* The last row of the matrix is always (0, 0, 0, 1) */
		float4 rows[3];
	};

	struct Instance
	{
		Transform transform;
		uint material_index;

		/* From a vertex to where it was in the last image, before the transform. Zero for a mesh without joints. */
		uint previous_vertex_offset;
		uint2 unused;
	};

	/* An instance that changed, or that stopped after it moved. InstanceUpdates.hlsl makes a gpu::Instance of it. */
	struct InstanceUpdate
	{
		Transform transform;
		uint material_index;
		uint previous_vertex_offset;
		uint instance_index;

		/* Whether it was not in the last image, so that it has no motion */
		uint was_added;
	};

	/* Along the axes of a mesh */
	struct Box
	{
		float3 center;
		float unused0;
		float3 half_size;
		float unused1;
	};

	/* An instance that is drawn if the view can see it */
	struct Candidate
	{
		uint instance_index;
		uint draw_index;
	};

	/* A particle together with its look */
	struct Particle
	{
		float3 position;
		float size;
		float3 stretch;
		float turn;
		float3 color;
		float opacity;
		float3 emissive;
		float frame;

		/* It is no_texture for a round spot */
		uint texture_index;
		uint columns;
		uint rows;
		float softness;
	};

	struct PolygonParticle
	{
		float3 position;
		float size;

		/* A quaternion of any length, with the real part first */
		float4 rotation;
		float3 color;
		float unused0;
		float3 emissive;
		float unused1;

		/* Since the last image */
		float3 motion;
		float unused2;
	};

	struct Line
	{
		float3 start;
		float unused0;
		float3 end;
		float unused1;
		float3 color;
		float unused2;
	};

	struct LocalLight
	{
		float3 position;

		/* Zero for a light that was removed, which makes its shape empty */
		float range;
		float3 intensity;

		/* The light is saturate(cosine * cone_scale + cone_offset) squared, for the cosine of the angle from the
		   direction. The scale is zero for a point light. */
		float cone_scale;
		float3 direction;
		float cone_offset;

		/* One for a narrow cone, one for each side of a cube for everything else, and none without shadows. See
		   LocalShadows.h. */
		uint shadow_view_count;

		/* What is nearer than this casts no shadows */
		float shadow_start;
		uint2 unused;
	};
	static const uint cube_side_count = 6;

	/* Of the camera or of a shadow map */
	struct View
	{
		/* From positions relative to the camera, along the axes of the scene */
		Matrix clip_from_relative;

		float3 camera_position;

		/* What it is drawn to, for the views of LocalShadows.h */
		uint shadow_map;
	};

	struct Wind
	{
		/* Along x and z, with a length of 1 */
		float2 direction;

		/* Relative to the speed that Material::sway is for */
		float strength;

		/* How often the waves of the gusts have repeated themselves, from 0 to 1 since only the rest matters */
		float long_wave_turns;
		float short_wave_turns;
		float unused;
	};

	/* In the buffer with the wind. That of the last image is for the motion since then. */
	static const uint current_wind = 0;
	static const uint previous_wind = 1;
	static const uint wind_count = 2;

	/* The shadow maps, from the one that covers the least around the camera to the one that covers the most */
	static const uint cascade_count = 4;
	static const uint shadow_map_size = 2048;

	/* Of the point lights and spot lights */
	static const uint cone_shadow_map_size = 1024;
	static const uint cube_shadow_map_size = 512;

	/* The texels at each edge of a shadow map that are left out of what it covers. They leave room for the blur and the
	   offset from the surface. */
	static const uint shadow_map_border = 8;

	/* The indices of the views */
	static const uint camera_view = 0;
	static const uint first_cascade_view = 1;

	/* The camera of the last image, for the motion since then. It has the same jitter as the one of this image, so that
	   what does not move has none. */
	static const uint previous_camera_view = first_cascade_view + cascade_count;
	static const uint view_count = previous_camera_view + 1;

	/* The light from the sky is always a mix of these colors, however it is blurred. So the mixes for every direction and
	   roughness are in a texture that does not depend on the colors, which SkyWeights.hlsl fills. */
	struct Sky
	{
		float3 zenith;
		float unused0;
		float3 horizon;
		float unused1;
		float3 ground;
		float unused2;
	};
	static const uint sky_weights_width = 64;
	static const uint sky_weights_height = 16;

	/* An image of everything around the scene, which is there instead of the sky. The reflections and the diffuse light
	   have a texel for every direction, see Environment.hlsli. */
	struct Environment
	{
		/* It is no_texture without an environment */
		uint panorama_texture;
		uint reflections_texture;
		uint diffuse_texture;
		float brightness;

		/* Of the angle that it is turned by around the y axis */
		float cosine_of_turn;
		float sine_of_turn;

		/* The mip of the reflections in the roughest surfaces, which is the last one */
		uint roughest_mip;
		uint unused;
	};

	/* The width and height of the last mip of the reflections, and of the diffuse light */
	static const uint roughest_reflections_size = 8;
	static const uint diffuse_environment_size = 32;

	struct Fog
	{
		float3 color;

		/* The share of the light that is lost per unit of length where the fog is thickest. Zero without fog. */
		float density;

		/* Above where the fog starts to get thinner, and in units of its thickness */
		float camera_height;
		float inverse_thickness;
		uint2 unused;
	};

	struct LightingParameters
	{
		/* The direction of a pixel is ray_forward + x * ray_right + y * ray_down, where x and y go from -1 to 1. It has the
		   length that takes it one unit away from the camera along ray_forward. */
		float3 ray_forward;
		float near_plane;
		float3 ray_right;
		float unused;
		float3 ray_down;

		/* Has cube_side_count views for each local light. See LocalShadows.h. */
		uint light_view_buffer;

		float3 direction_to_sun;
		float shadow_distance;
		float3 sun_illuminance;
		uint sky_weights_texture;
		Sky sky;
		Environment environment;
		Fog fog;

		/* The index and the width of a texel in the scene, for each shadow map */
		uint4 shadow_maps;
		float4 shadow_texel_sizes;
	};

	struct WaterParameters
	{
		/* Per unit of length */
		float3 absorption;

		/* Of the surface without waves */
		float height_from_camera;
		float3 scattering;

		/* How far the waves move the water to the sides, compared to up and down. It is 0 if the water is flat. */
		float sideways_share;

		/* How much the slope varies because of waves that are too short to be drawn. It is the sum of that along x and z. */
		float unseen_slope_variance;

		/* Of the longest waves, or 0 if they are where they were in the last image */
		float longest_moving_wave_number;

		/* How far the image is moved for the antialiasing, in pixels */
		float2 jitter;
	};

	/* Waves of similar lengths, on a square that repeats itself forever */
	struct WaveTile
	{
		/* Along x and z, as a share of the size */
		float2 camera_position;

		/* The side of the square, which every wave in it goes through a whole number of times */
		float size;

		/* The waves in it are at least as short as the first and longer than the second. A wave number is 2 pi divided by the
		   length of the wave. */
		float smallest_wave_number;
		float largest_wave_number;

		/* How far the water is moved along x, y and z */
		uint offset_texture;

		/* The slope along x and z, how much the water is spread out to the sides, and the square of the length of the slope */
		uint slope_texture;
		uint unused;
	};
	static const uint wave_tile_count = 4;

	/* How steep the waves of each length are. The large ones and those that the wind makes from them each have a variance of
	   their slope that would be the same for every length, except that it fades out at both ends. It is for lengths that differ
	   by a factor of e. */
	struct WaveSpectrum
	{
		/* Of any length */
		float2 wind_direction;

		float large_wave_number;
		float large_slope_variance;

		/* Where the waves of the wind take over from the large ones */
		float wind_wave_number;
		float wind_slope_variance;

		/* As a share of wave_repeat_time */
		float time;
		uint unused;
	};

	/* In seconds. After that all waves are where they were, so that shaders do not need the time itself, which gets too large
	   for a float. */
	static const float wave_repeat_time = 2048.0f;

	/* A place in a tile between the two steps of its Fourier transform. Each complex number has two real ones in it. */
	struct WaveTransformValues
	{
		float2 sideways_offset;
		float2 height_and_spread;
		float2 slope;
	};

#ifdef __cplusplus
}
#endif
