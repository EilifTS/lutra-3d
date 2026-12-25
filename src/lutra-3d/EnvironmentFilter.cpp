#include <lutra-3d/internal/EnvironmentFilter.h>
#include <lutra-math/Types.h>
#include <algorithm>
#include <bit>
#include <cstddef>
#include <vector>

#include "shaders/EnvironmentDiffuse.cs.h"
#include "shaders/EnvironmentReflections.cs.h"
#include "shaders/PushConstants.h"

namespace l3d
{
	static constexpr lgx::TextureFormat light_format = lgx::TextureFormat::RGBA16Float;

	EnvironmentFilter::EnvironmentFilter(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: reflections_pipeline(ctx, {
			.cs_code = EnvironmentReflections_cs,
			.push_constant_size = sizeof(gpu::EnvironmentReflectionsConstants),
		}, pipeline_creation)
		, diffuse_pipeline(ctx, {
			.cs_code = EnvironmentDiffuse_cs,
			.push_constant_size = sizeof(gpu::EnvironmentDiffuseConstants),
		}, pipeline_creation)
	{
	}

	/* The closest 16 bit float. There is no negative light, and what is too bright becomes the largest one. */
	static u16 pack_light(float light)
	{
		constexpr float largest_half = 65504.0f;
		const float storable = light > 0.0f ? std::min(light, largest_half) : 0.0f;

		/* The exponent of a float starts 112 lower, and it has 13 more bits after the point */
		constexpr float exponent_difference = 0x1p-112f;
		constexpr u32 half_of_last_bit = 1 << 12;
		return static_cast<u16>((std::bit_cast<u32>(storable * exponent_difference) + half_of_last_bit) >> 13);
	}

	/* Not all GPUs can filter textures with 32 bit floats, and they would take twice the memory */
	static std::vector<u16> pack_light(const lgx::HdrImage& image)
	{
		const size_t value_count = size_t(4) * image.Width() * image.Height();
		std::vector<u16> values(value_count);
		std::transform(image.GetDataPtr(), image.GetDataPtr() + value_count, values.begin(), [](float light) { return pack_light(light); });
		return values;
	}

	static lgx::Texture create_panorama_texture(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, const lgx::HdrImage& panorama)
	{
		lgx::Texture texture(ctx, {
			.width = panorama.Width(),
			.height = panorama.Height(),
			.format = light_format,
			.mip_count = lgx::CalculateMipCount(panorama.Width(), panorama.Height()),
		});
		cmd_buf.ScheduleUpload(pack_light(panorama).data(), texture);
		cmd_buf.GenerateMips(texture);
		cmd_buf.Barrier(texture, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::ShaderRead);
		return texture;
	}

	/* A power of two that keeps the details of the panorama. Smaller sizes also have fewer steps of roughness. */
	static u32 get_mirror_size(u32 panorama_height)
	{
		constexpr u32 smallest_size = 64;
		constexpr u32 largest_size = 1024;
		return std::bit_floor(std::clamp(panorama_height, smallest_size, largest_size));
	}

	template <typename Constants>
	static void dispatch(lgx::CommandBuffer& cmd_buf, const Constants& constants, u32 size)
	{
		const u32 group_count = (size + gpu::environment_group_size - 1) / gpu::environment_group_size;
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Dispatch(group_count, group_count, 1);
	}

	EnvironmentTextures EnvironmentFilter::CreateTextures(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, const lgx::HdrImage& panorama)
	{
		const u32 mirror_size = get_mirror_size(panorama.Height());
		const u32 roughest_mip = static_cast<u32>(std::countr_zero(mirror_size / gpu::roughest_reflections_size));
		EnvironmentTextures textures{
			.panorama = create_panorama_texture(ctx, cmd_buf, panorama),
			.reflections = lgx::Texture(ctx, {
				.width = mirror_size,
				.height = mirror_size,
				.format = light_format,
				.mip_count = roughest_mip + 1,
				.storage = true,
			}),
			.diffuse = lgx::Texture(ctx, {
				.width = gpu::diffuse_environment_size,
				.height = gpu::diffuse_environment_size,
				.format = light_format,
				.storage = true,
			}),
		};

		cmd_buf.BindPipeline(reflections_pipeline.Get());
		for (u32 mip = 0; mip <= roughest_mip; mip++)
		{
			const gpu::EnvironmentReflectionsConstants constants{
				.panorama_texture = textures.panorama.Index(),
				.reflections_image = textures.reflections.StorageIndex(mip),
				.mip = mip,
				.roughest_mip = roughest_mip,
			};
			dispatch(cmd_buf, constants, mirror_size >> mip);
		}

		cmd_buf.BindPipeline(diffuse_pipeline.Get());
		const gpu::EnvironmentDiffuseConstants constants{
			.panorama_texture = textures.panorama.Index(),
			.diffuse_image = textures.diffuse.StorageIndex(),
		};
		dispatch(cmd_buf, constants, gpu::diffuse_environment_size);

		cmd_buf.Barrier(textures.reflections, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(textures.diffuse, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
		return textures;
	}
}
