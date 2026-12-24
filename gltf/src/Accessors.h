#pragma once
#include <cgltf.h>
#include <vector>

namespace l3d
{
	/* Empty if the accessor does not have the expected type */
	template <typename Element>
	std::vector<Element> ReadElements(const cgltf_accessor& accessor, cgltf_type type)
	{
		std::vector<Element> elements(accessor.count);
		const size_t float_count = accessor.count * cgltf_num_components(type);
		static_assert(sizeof(Element) % sizeof(float) == 0);
		if (accessor.type != type || cgltf_accessor_unpack_floats(&accessor, reinterpret_cast<float*>(elements.data()), float_count) != float_count)
		{
			return {};
		}
		return elements;
	}
}
