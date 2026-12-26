#pragma once
#include <lutra-3d/internal/GrowingBuffer.h>
#include <lutra-3d/internal/RetiredResources.h>
#include <lutra-gfx/CommandBuffer.h>
#include <lutra-gfx/GraphicsContext.h>
#include <lutra-math/Types.h>
#include <algorithm>
#include <vector>

namespace l3d
{
	inline void SortWithoutDuplicates(std::vector<u32>& indices)
	{
		std::ranges::sort(indices);
		indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
	}

	/* Uploads the elements at the changed indices, with one copy for each run of indices that follow each other. Clears
	   the changed indices. */
	template <typename CreateElement>
	void UploadChanged(lgx::GraphicsContext& ctx, lgx::CommandBuffer& cmd_buf, RetiredResources& retired, GrowingBuffer& buffer, u32 element_count, std::vector<u32>& changed_indices, const CreateElement& create_element)
	{
		if (changed_indices.empty())
		{
			return;
		}
		SortWithoutDuplicates(changed_indices);

		using Element = decltype(create_element(u32{}));
		std::vector<Element> elements{};
		elements.reserve(changed_indices.size());

		buffer.BeginWrites(ctx, cmd_buf, retired, element_count * sizeof(Element));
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
}
