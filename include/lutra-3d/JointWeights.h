#pragma once
#include <lutra-math/Types.h>
#include <array>

namespace l3d
{
	/* How much a vertex follows each of up to four joints */
	struct JointWeights
	{
		std::array<u32, 4> joints{};

		/* None is negative and their sum has to be 1. The joints with a weight of 0 are not used. */
		std::array<float, 4> weights{ 1.0f, 0.0f, 0.0f, 0.0f };
	};
}
