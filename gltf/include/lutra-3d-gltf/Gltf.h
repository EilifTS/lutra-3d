#pragma once
#include <lutra-3d-gltf/Model.h>
#include <lutra-3d/Handle.h>
#include <lutra-3d/Scene.h>
#include <lutra-math/Matrix.h>
#include <optional>
#include <string>
#include <vector>

namespace l3d
{
	struct GltfResult
	{
		/* Empty if the file could not be loaded, in which case the scene is as it was */
		std::optional<Model> model{};

		/* Why there is no model */
		std::string error{};

		/* What is in the file that is not shown, or not as it should be */
		std::vector<std::string> warnings{};
	};

	struct GltfOptions
	{
		/* Shows every triangle flat, whatever normals the file has. See Material::flat_shading. Files with flat models have
		   the same vertex several times for that, which are merged. */
		bool flat_shading{ false };
	};

	/* Loads a .gltf or .glb file with PNG or JPG images. Only use it for files that you trust.

	   Models have the pose that they have in the file. Animations are only read, since playing them is up to the program.
	   Morph targets and mirrored parts are not supported, which gives warnings. */
	[[nodiscard]] GltfResult LoadGltf(Scene& scene, const std::string& path, const GltfOptions& options = {});

	/* Adds all the parts of the model as they are in the file, each with this transform on top of its own. The instances are
	   in the order of the parts. */
	std::vector<InstanceHandle> AddInstances(Scene& scene, const Model& model, const lma::mat4& transform);

	/* Removes everything that LoadGltf added. The instances have to be removed first. */
	void RemoveModel(Scene& scene, const Model& model);
}
