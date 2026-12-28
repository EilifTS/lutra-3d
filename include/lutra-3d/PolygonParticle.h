#pragma once
#include <lutra-3d/Handle.h>
#include <lutra-math/Quaternion.h>
#include <lutra-math/Vector.h>

namespace l3d
{
	/* A small solid mesh, for things like chunky smoke, sparks, debris and leaves. It is lit like a matte instance with flat
	   shading, and casts shadows. Both sides of the triangles are seen, so a leaf can be a single one. Make it smaller until
	   it is gone, since it can not fade out. */
	struct PolygonParticle
	{
		/* Needs no more than a few triangles. Joints have no effect. */
		MeshHandle mesh{};

		/* Of the origin of the mesh */
		lma::vec3 position{};

		/* What the mesh is multiplied by */
		float size{ 1.0f };
		lma::quat rotation{ lma::quat::Identity() };

		/* The share of the light that it reflects */
		lma::vec3 color{ 1.0f, 1.0f, 1.0f };

		/* Light that it gives off itself. It is not limited to 1, and does not light other things. */
		lma::vec3 emissive{};

		/* How far it moved since the last image, which keeps it sharp with temporal antialiasing */
		lma::vec3 motion{};
	};
}
