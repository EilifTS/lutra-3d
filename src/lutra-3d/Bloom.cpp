#include <lutra-3d/internal/Bloom.h>
#include <lutra-gfx/GpuTimer.h>
#include <algorithm>
#include <bit>

#include "shaders/BloomDownsample.cs.h"
#include "shaders/BloomUpsample.cs.h"
#include "shaders/PushConstants.h"

namespace l3d
{
	Bloom::Bloom(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: downsample_pipeline(ctx, {
			.cs_code = BloomDownsample_cs,
			.push_constant_size = sizeof(gpu::BloomDownsampleConstants),
		}, pipeline_creation)
		, upsample_pipeline(ctx, {
			.cs_code = BloomUpsample_cs,
			.push_constant_size = sizeof(gpu::BloomUpsampleConstants),
		}, pipeline_creation)
	{
	}

	/* The shorter side of the last mip has at least this many texels, unless the image is very small */
	static constexpr u32 smallest_side = 8;

	static u32 get_mip_count(u32 width, u32 height)
	{
		const u32 mip_count = static_cast<u32>(std::bit_width(std::min(width, height) / smallest_side));
		return std::max(mip_count, 1u);
	}

	/* How much of the light in a mip is replaced with that of the blurrier ones. It depends on the size of the mip and not on
	   how many came before it, so the light goes equally far for images of every size. It starts at 0 for the size where
	   get_mip_count adds another mip, so nothing jumps when a window gets larger. */
	static float get_blurrier_share(u32 width, u32 height)
	{
		const float side = static_cast<float>(std::min(width, height));
		return std::max(1.0f - 2.0f * static_cast<float>(smallest_side) / side, 0.0f);
	}

	void Bloom::CreateTexture(lgx::GraphicsContext& ctx, u32 width, u32 height)
	{
		const u32 half_width = std::max(width / 2, 1u);
		const u32 half_height = std::max(height / 2, 1u);
		blurred_light = lgx::Texture(ctx, {
			.width = half_width,
			.height = half_height,
			.format = lgx::TextureFormat::RGBA16Float,
			.mip_count = get_mip_count(half_width, half_height),
			.storage = true,
		});
	}

	u32 Bloom::Render(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure)
	{
		const lgx::GpuTimer timer(cmd_buf, "Bloom");
		cmd_buf.Barrier(blurred_light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);
		MakeSmaller(cmd_buf, light_texture, exposure);
		AddBlurrierMips(cmd_buf);
		return blurred_light.Index();
	}

	void Bloom::MakeSmaller(lgx::CommandBuffer& cmd_buf, u32 light_texture, float exposure)
	{
		cmd_buf.BindPipeline(downsample_pipeline.Get());
		for (u32 mip = 0; mip < blurred_light.MipCount(); mip++)
		{
			const bool is_first = mip == 0;
			const gpu::BloomDownsampleConstants constants{
				.source_texture = is_first ? light_texture : blurred_light.Index(),
				.source_mip = is_first ? 0 : mip - 1,
				.target_image = blurred_light.StorageIndex(mip),
				.is_first = is_first ? 1u : 0u,
				.exposure = exposure,
			};
			cmd_buf.PushConstants(&constants, sizeof(constants));
			DispatchForMip(cmd_buf, mip);
			cmd_buf.Barrier(blurred_light, lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
		}
	}

	void Bloom::AddBlurrierMips(lgx::CommandBuffer& cmd_buf)
	{
		cmd_buf.BindPipeline(upsample_pipeline.Get());
		for (u32 mip = blurred_light.MipCount() - 1; mip > 0; mip--)
		{
			const u32 width = lgx::CalculateMipSize(blurred_light.Width(), mip - 1);
			const u32 height = lgx::CalculateMipSize(blurred_light.Height(), mip - 1);
			const gpu::BloomUpsampleConstants constants{
				.source_texture = blurred_light.Index(),
				.source_mip = mip,
				.target_image = blurred_light.StorageIndex(mip - 1),
				.blurrier_share = get_blurrier_share(width, height),
			};
			cmd_buf.Barrier(blurred_light, lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeReadWrite);
			cmd_buf.PushConstants(&constants, sizeof(constants));
			DispatchForMip(cmd_buf, mip - 1);
			cmd_buf.Barrier(blurred_light, lgx::ResourceUsage::ComputeReadWrite, lgx::ResourceUsage::ShaderRead);
		}
	}

	void Bloom::DispatchForMip(lgx::CommandBuffer& cmd_buf, u32 mip)
	{
		const auto get_group_count = [](u32 size) { return (size + gpu::bloom_group_size - 1) / gpu::bloom_group_size; };
		const u32 width = lgx::CalculateMipSize(blurred_light.Width(), mip);
		const u32 height = lgx::CalculateMipSize(blurred_light.Height(), mip);
		cmd_buf.Dispatch(get_group_count(width), get_group_count(height), 1);
	}
}
