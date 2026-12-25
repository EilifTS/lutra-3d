#include <lutra-3d/internal/InstanceTransforms.h>
#include <bit>

#include "shaders/InstanceUpdates.cs.h"
#include "shaders/PushConstants.h"

namespace l3d
{
	static constexpr u64 initial_instance_count = 1 << 10;
	static constexpr u32 bits_per_word = 64;

	static u64 get_bit(u32 instance_index)
	{
		return u64(1) << (instance_index % bits_per_word);
	}

	InstanceTransforms::InstanceTransforms(lgx::GraphicsContext& ctx, PipelineCreation pipeline_creation)
		: instance_buffer(ctx, initial_instance_count * sizeof(gpu::Instance), lgx::ResourceUsage::ShaderRead)
		, previous_transform_buffer(ctx, initial_instance_count * sizeof(gpu::Transform), lgx::ResourceUsage::ShaderRead)
		, update_buffer(ctx, initial_instance_count * sizeof(gpu::InstanceUpdate), lgx::ResourceUsage::ShaderRead)
		, pipeline(ctx, {
			.cs_code = InstanceUpdates_cs,
			.push_constant_size = sizeof(gpu::InstanceUpdatesConstants),
		}, pipeline_creation)
	{
	}

	void InstanceTransforms::Add(u32 instance_index, const gpu::Transform& transform, u32 material_index, u32 previous_vertex_offset)
	{
		if (instance_index >= instances.size())
		{
			instances.resize(size_t(instance_index) + 1);
			has_changed.resize(instance_index / bits_per_word + 1);
			has_changed_last_time.resize(has_changed.size());
		}

		instances[instance_index] = {
			.transform = transform,
			.material_index = material_index,
			.previous_vertex_offset = previous_vertex_offset,
			.instance_index = instance_index,
			.was_added = 1,
		};
		has_changed[instance_index / bits_per_word] |= get_bit(instance_index);
	}

	void InstanceTransforms::Set(u32 instance_index, const gpu::Transform& transform)
	{
		instances[instance_index].transform = transform;
		has_changed[instance_index / bits_per_word] |= get_bit(instance_index);
	}

	void InstanceTransforms::CollectUpdates()
	{
		updates.clear();
		for (size_t word = 0; word < has_changed.size(); word++)
		{
			for (u64 remaining = has_changed[word] | has_changed_last_time[word]; remaining != 0; remaining &= remaining - 1)
			{
				const u32 bit = static_cast<u32>(std::countr_zero(remaining));
				gpu::InstanceUpdate& instance = instances[word * bits_per_word + bit];
				updates.push_back(instance);
				instance.was_added = 0;
			}
			has_changed_last_time[word] = has_changed[word];
			has_changed[word] = 0;
		}
	}

	void InstanceTransforms::Upload(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf)
	{
		CollectUpdates();
		if (updates.empty())
		{
			return;
		}

		const u64 updates_size = updates.size() * sizeof(gpu::InstanceUpdate);
		update_buffer.BeginWrites(ctx, cmd_buf, updates_size);
		update_buffer.Write(cmd_buf, updates.data(), updates_size, 0);
		update_buffer.EndWrites(cmd_buf);

		instance_buffer.Grow(ctx, cmd_buf, instances.size() * sizeof(gpu::Instance));
		previous_transform_buffer.Grow(ctx, cmd_buf, instances.size() * sizeof(gpu::Transform));

		const gpu::InstanceUpdatesConstants constants{
			.update_buffer = update_buffer.Current().Index(),
			.instance_buffer = Instances().Index(),
			.previous_transform_buffer = PreviousTransforms().Index(),
			.update_count = static_cast<u32>(updates.size()),
		};
		cmd_buf.Barrier(Instances(), lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeReadWrite);
		cmd_buf.Barrier(PreviousTransforms(), lgx::ResourceUsage::ShaderRead, lgx::ResourceUsage::ComputeWrite);
		cmd_buf.BindPipeline(pipeline.Get());
		cmd_buf.PushConstants(&constants, sizeof(constants));
		cmd_buf.Dispatch((constants.update_count + gpu::instance_updates_group_size - 1) / gpu::instance_updates_group_size, 1, 1);
		cmd_buf.Barrier(Instances(), lgx::ResourceUsage::ComputeReadWrite, lgx::ResourceUsage::ShaderRead);
		cmd_buf.Barrier(PreviousTransforms(), lgx::ResourceUsage::ComputeWrite, lgx::ResourceUsage::ShaderRead);
	}

	bool InstanceTransforms::HasOutgrownBuffer() const
	{
		return instance_buffer.HasOutgrownBuffer() || previous_transform_buffer.HasOutgrownBuffer() || update_buffer.HasOutgrownBuffer();
	}

	void InstanceTransforms::DestroyOutgrownBuffers()
	{
		instance_buffer.DestroyOutgrownBuffer();
		previous_transform_buffer.DestroyOutgrownBuffer();
		update_buffer.DestroyOutgrownBuffer();
	}
}
