#include <lutra-3d/internal/GrowingBuffer.h>
#include <algorithm>
#include <cassert>
#include <utility>

namespace l3d
{
	GrowingBuffer::GrowingBuffer(lgx::GraphicsContext& ctx, u64 initial_size, lgx::ResourceUsage read_usage)
		: buffer(ctx, initial_size, lgx::BufferType::StorageBuffer), read_usage(read_usage)
	{
	}

	void GrowingBuffer::BeginWrites(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, u64 size)
	{
		if (size <= buffer.Size())
		{
			cmd_buf.Barrier(buffer, read_usage, lgx::ResourceUsage::TransferDst);
			return;
		}

		lgx::Buffer outgrown_buffer = ReplaceBuffer(ctx, size);
		cmd_buf.Barrier(outgrown_buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::TransferSrc);
		cmd_buf.CopyBuffer(outgrown_buffer, buffer, outgrown_buffer.Size());
		cmd_buf.Barrier(buffer, lgx::ResourceUsage::TransferDst, lgx::ResourceUsage::TransferDst);
		retired.Add(std::move(outgrown_buffer));
	}

	void GrowingBuffer::Write(lgx::CommandBuffer& cmd_buf, const void* data, u64 size, u64 offset)
	{
		cmd_buf.ScheduleUpload(data, size, buffer, offset);
	}

	void GrowingBuffer::EndWrites(lgx::CommandBuffer& cmd_buf)
	{
		cmd_buf.Barrier(buffer, lgx::ResourceUsage::TransferDst, read_usage);
	}

	void GrowingBuffer::Replace(lgx::CommandBuffer& cmd_buf, const void* data, u64 size)
	{
		if (size == 0)
		{
			return;
		}

		assert(size <= buffer.Size());
		cmd_buf.Barrier(buffer, read_usage, lgx::ResourceUsage::TransferDst);
		Write(cmd_buf, data, size, 0);
		EndWrites(cmd_buf);
	}

	void GrowingBuffer::Grow(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, u64 size)
	{
		if (size > buffer.Size())
		{
			BeginWrites(ctx, cmd_buf, retired, size);
			EndWrites(cmd_buf);
		}
	}

	void GrowingBuffer::Reserve(lgx::GraphicsContext& ctx, RetiredResources& retired, u64 size)
	{
		if (size > buffer.Size())
		{
			retired.Add(ReplaceBuffer(ctx, size));
		}
	}

	lgx::Buffer GrowingBuffer::ReplaceBuffer(lgx::GraphicsContext& ctx, u64 size)
	{
		const u64 grown_size = std::max(size, 2 * buffer.Size());
		return std::exchange(buffer, lgx::Buffer(ctx, grown_size, lgx::BufferType::StorageBuffer));
	}
}
