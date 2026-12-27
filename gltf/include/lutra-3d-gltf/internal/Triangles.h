#pragma once
#include <lutra-3d/JointWeights.h>
#include <lutra-3d/Vertex.h>
#include <lutra-math/Types.h>
#include <vector>

namespace l3d
{
	struct Triangles
	{
		std::vector<Vertex> vertices{};
		std::vector<u32> indices{};

		/* One for each vertex if something moves them */
		std::vector<JointWeights> joint_weights{};
	};

	/* The same triangles without the vertices that only differ from an earlier one in their normal, or that none use */
	Triangles MergeVertices(const Triangles& triangles);
}
