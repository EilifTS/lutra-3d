#pragma once
#include <lutra-3d/internal/BufferLayouts.h>
#include <lutra-math/Vector.h>
#include <algorithm>
#include <limits>

namespace l3d
{
	/* The smallest box around everything that is added */
	class BoxAround
	{
	public:
		void Add(const lma::vec3& position) { Add(position, position); }
		void Add(const gpu::Box& box) { Add(box.center - box.half_size, box.center + box.half_size); }

		bool IsEmpty() const { return lower_corner.x() > upper_corner.x(); }

		/* There has to be something in it */
		gpu::Box ToBox() const
		{
			return { .center = (lower_corner + upper_corner) * 0.5f, .half_size = (upper_corner - lower_corner) * 0.5f };
		}

	private:
		void Add(const lma::vec3& lower, const lma::vec3& upper)
		{
			for (int axis = 0; axis < 3; axis++)
			{
				lower_corner[axis] = std::min(lower_corner[axis], lower[axis]);
				upper_corner[axis] = std::max(upper_corner[axis], upper[axis]);
			}
		}

		static constexpr float infinity = std::numeric_limits<float>::infinity();
		lma::vec3 lower_corner{ infinity, infinity, infinity };
		lma::vec3 upper_corner{ -infinity, -infinity, -infinity };
	};
}
