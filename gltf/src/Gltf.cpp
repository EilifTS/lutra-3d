#include <lutra-3d-gltf/Gltf.h>
#include <lutra-3d-gltf/internal/Triangles.h>
#include "Accessors.h"
#include "Extras.h"
#include "NodeReader.h"
#include <lutra-3d/JointWeights.h>
#include <lutra-3d/Material.h>
#include <lutra-3d/Texture.h>
#include <lutra-3d/Vertex.h>
#include <lutra-gfx/Image.h>
#include <cgltf.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace l3d
{
	namespace
	{
		/* A mesh of a glTF file consists of primitives, which have one material each */
		struct PlacedPrimitive
		{
			const cgltf_primitive* primitive{};
			lma::mat4 transform{};
			const cgltf_node* node{};

			/* Null if the primitive does not follow joints */
			const cgltf_skin* skin{};
		};

		/* Reads everything from the file before anything is added to a scene, so that the scene is left alone on errors */
		class GltfReader
		{
		public:
			GltfReader(const std::string& path, const GltfOptions& options) : path(path), options(options) {}

			/* These return false if there is an error. ReadImages has to be after ReadShapes. */
			bool ReadShapes();
			bool ReadImages();

			Model AddTo(Scene& scene);
			GltfTriangles GetTriangles() const;

			std::string error{};
			std::vector<std::string> warnings{};

		private:
			bool Parse();

			void PlacePrimitives(const cgltf_node& node);
			bool IsFlat(const cgltf_primitive& primitive) const;
			bool ReadTriangles(const cgltf_primitive& primitive);
			bool ReadJointWeights(const cgltf_primitive& primitive, std::vector<JointWeights>& joint_weights);

			bool ReadMotion();
			bool RequireJoints(const PlacedPrimitive& placed);

			bool ReadImagesOf(const cgltf_material& material);
			bool ReadImage(const cgltf_image& image);

			Material CreateMaterial(Scene& scene, Model& model, const cgltf_material* material);
			float ReadSway(const cgltf_material& material);
			TextureHandle AddTextureOnce(Scene& scene, Model& model, const cgltf_texture_view& view, TextureContent content);

			bool Fail(const std::string& message);
			void Warn(const std::string& message);

			std::string path{};
			GltfOptions options{};
			std::unique_ptr<cgltf_data, decltype(&cgltf_free)> file{ nullptr, cgltf_free };

			std::vector<PlacedPrimitive> placed_primitives{};
			std::set<const cgltf_primitive*> skinned_primitives{};
			std::map<const cgltf_primitive*, Triangles> triangles_by_primitive{};
			std::map<const cgltf_image*, lgx::Image> images{};
			std::map<std::tuple<const cgltf_image*, TextureContent, TextureWrap>, TextureHandle> added_textures{};

			/* In the order of the file */
			std::vector<ModelSkin> skins{};
			std::vector<ModelAnimation> animations{};
		};
	}

	GltfResult LoadGltf(Scene& scene, const std::string& path, const GltfOptions& options)
	{
		GltfReader reader(path, options);
		if (!reader.ReadShapes() || !reader.ReadImages())
		{
			return { .error = reader.error };
		}

		Model model = reader.AddTo(scene);
		return { .model = std::move(model), .warnings = reader.warnings };
	}

	GltfTrianglesResult ReadGltfTriangles(const std::string& path)
	{
		GltfReader reader(path, {});
		if (!reader.ReadShapes())
		{
			return { .error = reader.error };
		}
		return { .triangles = reader.GetTriangles() };
	}

	std::vector<InstanceHandle> AddInstances(Scene& scene, const Model& model, const lma::mat4& transform)
	{
		std::vector<InstanceHandle> instances{};
		for (const ModelPart& part : model.parts)
		{
			instances.push_back(scene.AddInstance({ .mesh = part.mesh, .material = part.material, .transform = transform * part.transform }));
			if (part.skin)
			{
				scene.SetPose(instances.back(), model.skins[*part.skin].joint_matrices);
			}
		}
		return instances;
	}

	void RemoveModel(Scene& scene, const Model& model)
	{
		for (const MeshHandle mesh : model.meshes)
		{
			scene.RemoveMesh(mesh);
		}
		for (const MaterialHandle material : model.materials)
		{
			scene.RemoveMaterial(material);
		}
		for (const TextureHandle texture : model.textures)
		{
			scene.RemoveTexture(texture);
		}
	}

	bool GltfReader::Fail(const std::string& message)
	{
		error = "Could not load " + path + ": " + message;
		return false;
	}

	void GltfReader::Warn(const std::string& message)
	{
		if (std::ranges::find(warnings, message) == warnings.end())
		{
			warnings.push_back(message);
		}
	}

	bool GltfReader::ReadShapes()
	{
		if (!Parse())
		{
			return false;
		}

		const cgltf_scene* scene = file->scene;
		if (scene == nullptr && file->scenes_count > 0)
		{
			scene = &file->scenes[0];
		}
		if (scene == nullptr)
		{
			return Fail("There is no scene in it");
		}
		for (size_t i = 0; i < scene->nodes_count; i++)
		{
			PlacePrimitives(*scene->nodes[i]);
		}
		if (!ReadMotion())
		{
			return false;
		}

		for (const PlacedPrimitive& placed : placed_primitives)
		{
			const cgltf_primitive& primitive = *placed.primitive;
			if (!triangles_by_primitive.contains(&primitive) && !ReadTriangles(primitive))
			{
				return false;
			}
			if (placed.skin != nullptr && !RequireJoints(placed))
			{
				return false;
			}
		}
		return true;
	}

	bool GltfReader::ReadImages()
	{
		for (const PlacedPrimitive& placed : placed_primitives)
		{
			const cgltf_material* const material = placed.primitive->material;
			if (material != nullptr && !ReadImagesOf(*material))
			{
				return false;
			}
		}
		return true;
	}

	static const char* describe(cgltf_result result)
	{
		switch (result)
		{
		case cgltf_result_data_too_short: return "It refers to data outside of its buffers";
		case cgltf_result_unknown_format: return "It is not a glTF file";
		case cgltf_result_invalid_json: return "It is not a glTF file";
		case cgltf_result_invalid_gltf: return "It does not follow the glTF specification";
		case cgltf_result_file_not_found: return "The file, or one that it needs, does not exist";
		case cgltf_result_io_error: return "The file, or one that it needs, could not be read";
		case cgltf_result_out_of_memory: return "There is not enough memory";
		case cgltf_result_legacy_gltf: return "It is for a version of glTF before 2.0";
		default: return "Unknown error";
		}
	}

	bool GltfReader::Parse()
	{
		const cgltf_options options{};
		cgltf_data* parsed = nullptr;
		cgltf_result result = cgltf_parse_file(&options, path.c_str(), &parsed);
		file.reset(parsed);

		if (result == cgltf_result_success)
		{
			result = cgltf_load_buffers(&options, file.get(), path.c_str());
		}
		if (result == cgltf_result_success)
		{
			result = cgltf_validate(file.get());
		}
		if (result != cgltf_result_success)
		{
			return Fail(describe(result));
		}

		constexpr std::array<std::string_view, 2> supported_extensions = { "KHR_materials_emissive_strength", "KHR_mesh_quantization" };
		for (size_t i = 0; i < file->extensions_required_count; i++)
		{
			const char* const extension = file->extensions_required[i];
			if (std::ranges::find(supported_extensions, extension) == supported_extensions.end())
			{
				return Fail(std::string("It needs the extension ") + extension + ", which is not supported");
			}
		}
		return true;
	}

	static bool is_mirroring(const lma::mat4& transform)
	{
		const lma::vec3 row0{ transform[0], transform[1], transform[2] };
		const lma::vec3 row1{ transform[4], transform[5], transform[6] };
		const lma::vec3 row2{ transform[8], transform[9], transform[10] };
		return lma::vec3::Dot(row0, lma::vec3::Cross(row1, row2)) < 0.0f;
	}

	static constexpr const char* mirrored_warning = "Mirrored parts are not supported, and are shown inside out";

	void GltfReader::PlacePrimitives(const cgltf_node& node)
	{
		if (node.mesh != nullptr)
		{
			const lma::mat4 transform = GetTransform(node);
			if (node.has_mesh_gpu_instancing)
			{
				Warn("The extension EXT_mesh_gpu_instancing is not supported, so only one of the instances is shown");
			}

			for (size_t i = 0; i < node.mesh->primitives_count; i++)
			{
				const cgltf_primitive& primitive = node.mesh->primitives[i];
				if (primitive.type != cgltf_primitive_type_triangles)
				{
					Warn("Points, lines, triangle strips and triangle fans are not supported, and are not shown");
					continue;
				}
				if (primitive.targets_count > 0)
				{
					Warn("Morph targets are not supported");
				}

				const bool has_joints = cgltf_find_accessor(&primitive, cgltf_attribute_type_joints, 0) != nullptr && cgltf_find_accessor(&primitive, cgltf_attribute_type_weights, 0) != nullptr;
				if (node.skin != nullptr && has_joints)
				{
					skinned_primitives.insert(&primitive);
					placed_primitives.push_back({ .primitive = &primitive, .transform = Transform{}.ToMatrix(), .node = &node, .skin = node.skin });
					continue;
				}
				if (node.skin != nullptr)
				{
					Warn("There are parts with a skin but without joints and weights, which do not follow the skin");
				}
				if (is_mirroring(transform))
				{
					Warn(mirrored_warning);
				}
				placed_primitives.push_back({ .primitive = &primitive, .transform = transform, .node = &node });
			}
		}

		for (size_t i = 0; i < node.children_count; i++)
		{
			PlacePrimitives(*node.children[i]);
		}
	}

	bool GltfReader::ReadMotion()
	{
		const NodeReader node_reader(*file);
		for (size_t i = 0; i < file->skins_count; i++)
		{
			std::optional<ModelSkin> skin = node_reader.ReadSkin(file->skins[i]);
			if (!skin)
			{
				return Fail("There is a skin without an inverse bind matrix for each joint");
			}
			skins.push_back(std::move(*skin));
		}
		for (size_t i = 0; i < file->animations_count; i++)
		{
			std::optional<ModelAnimation> animation = node_reader.ReadAnimation(file->animations[i]);
			if (!animation)
			{
				return Fail("There is an animation with keyframes that could not be read, or that are not in order");
			}
			animations.push_back(std::move(*animation));
		}
		return true;
	}

	/* Every joint that the vertices follow has to be in the skin */
	bool GltfReader::RequireJoints(const PlacedPrimitive& placed)
	{
		const std::vector<lma::mat4>& joint_matrices = skins[cgltf_skin_index(file.get(), placed.skin)].joint_matrices;
		if (std::ranges::any_of(joint_matrices, is_mirroring))
		{
			Warn(mirrored_warning);
		}

		for (const JointWeights& joint_weights : triangles_by_primitive[placed.primitive].joint_weights)
		{
			if (std::ranges::max(joint_weights.joints) >= joint_matrices.size())
			{
				return Fail("There is a vertex that follows a joint that is not in the skin");
			}
		}
		return true;
	}

	static const cgltf_accessor* find_attribute(const cgltf_primitive& primitive, cgltf_attribute_type type)
	{
		for (size_t i = 0; i < primitive.attributes_count; i++)
		{
			const cgltf_attribute& attribute = primitive.attributes[i];
			if (attribute.type == type && attribute.index == 0)
			{
				return attribute.data;
			}
		}
		return nullptr;
	}

	struct Influence
	{
		u32 joint{};
		float weight{};
	};

	/* The influences that count the most, which are made to have a sum of 1. Without any the vertex follows the first joint. */
	static JointWeights create_joint_weights(std::vector<Influence>& influences)
	{
		JointWeights joint_weights{};
		std::ranges::stable_sort(influences, std::ranges::greater{}, &Influence::weight);
		influences.resize(std::min(influences.size(), joint_weights.joints.size()));

		double sum = 0.0;
		for (const Influence& influence : influences)
		{
			sum += influence.weight;
		}
		for (size_t i = 0; i < influences.size(); i++)
		{
			joint_weights.joints[i] = influences[i].joint;
			joint_weights.weights[i] = static_cast<float>(influences[i].weight / sum);
		}
		return joint_weights;
	}

	bool GltfReader::ReadJointWeights(const cgltf_primitive& primitive, std::vector<JointWeights>& joint_weights)
	{
		/* Each set has four joints for every vertex */
		std::vector<std::vector<lma::vec4>> joint_sets{};
		std::vector<std::vector<lma::vec4>> weight_sets{};
		for (int set = 0; ; set++)
		{
			const cgltf_accessor* const joints = cgltf_find_accessor(&primitive, cgltf_attribute_type_joints, set);
			const cgltf_accessor* const weights = cgltf_find_accessor(&primitive, cgltf_attribute_type_weights, set);
			if (joints == nullptr || weights == nullptr)
			{
				break;
			}
			joint_sets.push_back(ReadElements<lma::vec4>(*joints, cgltf_type_vec4));
			weight_sets.push_back(ReadElements<lma::vec4>(*weights, cgltf_type_vec4));
			const bool are_joints_integers = joints->component_type == cgltf_component_type_r_8u || joints->component_type == cgltf_component_type_r_16u;
			if (!are_joints_integers || joint_sets.back().empty() || weight_sets.back().empty())
			{
				return Fail("The joints and weights of a mesh could not be read");
			}
		}

		std::vector<Influence> influences{};
		for (size_t vertex = 0; vertex < joint_sets.front().size(); vertex++)
		{
			influences.clear();
			for (size_t set = 0; set < joint_sets.size(); set++)
			{
				for (int i = 0; i < 4; i++)
				{
					const float weight = weight_sets[set][vertex][i];
					if (!std::isfinite(weight))
					{
						return Fail("There is a weight of a joint that is not a number, or infinite");
					}
					if (weight > 0.0f)
					{
						influences.push_back({ .joint = static_cast<u32>(joint_sets[set][vertex][i]), .weight = weight });
					}
				}
			}
			if (influences.size() > 4)
			{
				Warn("Vertices can not follow more than four joints, so some only follow the four that they follow the most");
			}
			joint_weights.push_back(create_joint_weights(influences));
		}
		return true;
	}

	/* glTF says that triangles without normals are flat */
	bool GltfReader::IsFlat(const cgltf_primitive& primitive) const
	{
		return options.flat_shading || find_attribute(primitive, cgltf_attribute_type_normal) == nullptr;
	}

	bool GltfReader::ReadTriangles(const cgltf_primitive& primitive)
	{
		const cgltf_accessor* const position_accessor = find_attribute(primitive, cgltf_attribute_type_position);
		if (position_accessor == nullptr)
		{
			return Fail("There is a mesh without positions");
		}
		const std::vector<lma::vec3> positions = ReadElements<lma::vec3>(*position_accessor, cgltf_type_vec3);
		if (positions.empty())
		{
			return Fail("The positions of a mesh could not be read");
		}

		std::vector<lma::vec3> normals{};
		if (const cgltf_accessor* const accessor = find_attribute(primitive, cgltf_attribute_type_normal))
		{
			normals = ReadElements<lma::vec3>(*accessor, cgltf_type_vec3);
		}
		std::vector<lma::vec2> texture_coordinates{};
		if (const cgltf_accessor* const accessor = find_attribute(primitive, cgltf_attribute_type_texcoord))
		{
			texture_coordinates = ReadElements<lma::vec2>(*accessor, cgltf_type_vec2);
		}
		if (find_attribute(primitive, cgltf_attribute_type_color) != nullptr)
		{
			Warn("Vertex colors are not supported");
		}

		Triangles triangles{};
		for (size_t i = 0; i < positions.size(); i++)
		{
			triangles.vertices.push_back({
				.position = positions[i],
				.normal = normals.empty() ? lma::vec3{} : normals[i],
				.texture_coordinates = texture_coordinates.empty() ? lma::vec2{} : texture_coordinates[i],
			});
		}

		if (skinned_primitives.contains(&primitive) && !ReadJointWeights(primitive, triangles.joint_weights))
		{
			return false;
		}

		triangles.indices.resize(primitive.indices != nullptr ? primitive.indices->count : positions.size());
		if (primitive.indices == nullptr)
		{
			std::iota(triangles.indices.begin(), triangles.indices.end(), 0u);
		}
		else if (cgltf_accessor_unpack_indices(primitive.indices, triangles.indices.data(), sizeof(u32), triangles.indices.size()) != triangles.indices.size())
		{
			return Fail("The indices of a mesh could not be read");
		}
		if (triangles.indices.empty() || triangles.indices.size() % 3 != 0)
		{
			return Fail("There is a mesh whose indices do not make up triangles");
		}

		if (IsFlat(primitive))
		{
			triangles = MergeVertices(triangles);
		}
		for (Vertex& vertex : triangles.vertices)
		{
			/* Every vertex has to have a normal, also those that do not use it */
			const bool has_normal = lma::vec3::Dot(vertex.normal, vertex.normal) > 0.0f;
			vertex.normal = has_normal ? vertex.normal.GetNormalized() : lma::vec3{ 0.0f, 1.0f, 0.0f };
		}

		triangles_by_primitive[&primitive] = std::move(triangles);
		return true;
	}

	static std::array<const cgltf_texture_view*, 5> get_texture_views(const cgltf_material& material)
	{
		return {
			&material.pbr_metallic_roughness.base_color_texture,
			&material.pbr_metallic_roughness.metallic_roughness_texture,
			&material.normal_texture,
			&material.occlusion_texture,
			&material.emissive_texture,
		};
	}

	bool GltfReader::ReadImagesOf(const cgltf_material& material)
	{
		for (const cgltf_texture_view* const view : get_texture_views(material))
		{
			if (view->texture == nullptr)
			{
				continue;
			}
			const cgltf_image* const image = view->texture->image;
			if (image == nullptr)
			{
				Warn("Only PNG and JPG images are supported, other textures are not shown");
				continue;
			}
			if (!images.contains(image) && !ReadImage(*image))
			{
				return false;
			}
		}
		return true;
	}

	/* The image of a URI that starts with data: and has the content of the file in it */
	static bool load_from_data_uri(lgx::Image& image, std::string_view uri)
	{
		constexpr std::string_view start_of_content = ";base64,";
		const size_t position = uri.find(start_of_content);
		if (position == std::string_view::npos)
		{
			return false;
		}
		std::string_view base64 = uri.substr(position + start_of_content.size());
		while (base64.ends_with('='))
		{
			base64.remove_suffix(1);
		}

		const cgltf_options options{};
		const size_t size = base64.size() * 3 / 4;
		void* decoded = nullptr;
		if (cgltf_load_buffer_base64(&options, size, base64.data(), &decoded) != cgltf_result_success)
		{
			return false;
		}
		const std::unique_ptr<void, decltype(&std::free)> decoded_owner(decoded, std::free);
		return image.LoadFromMemory(decoded, size);
	}

	bool GltfReader::ReadImage(const cgltf_image& gltf_image)
	{
		lgx::Image image{};
		if (gltf_image.buffer_view != nullptr)
		{
			if (!image.LoadFromMemory(cgltf_buffer_view_data(gltf_image.buffer_view), gltf_image.buffer_view->size))
			{
				return Fail("An image inside of it could not be read, or is not a PNG or JPG");
			}
		}
		else if (gltf_image.uri == nullptr)
		{
			return Fail("It has an image without content");
		}
		else if (std::string_view(gltf_image.uri).starts_with("data:"))
		{
			if (!load_from_data_uri(image, gltf_image.uri))
			{
				return Fail("An image inside of it could not be read, or is not a PNG or JPG");
			}
		}
		else
		{
			std::string relative_path = gltf_image.uri;
			relative_path.resize(cgltf_decode_uri(relative_path.data()));
			const std::string image_path = (std::filesystem::path(path).parent_path() / relative_path).string();
			if (!image.Load(image_path.c_str()))
			{
				return Fail("The image " + image_path + " could not be read, or is not a PNG or JPG");
			}
		}

		images[&gltf_image] = std::move(image);
		return true;
	}

	/* Where a vertex is in the pose of the file. The joints can be empty if there are no joint weights. */
	static lma::vec3 get_position(const Triangles& triangles, size_t vertex, const lma::mat4& transform, const std::vector<lma::mat4>& joint_matrices)
	{
		lma::mat4 matrix = transform;
		if (!joint_matrices.empty())
		{
			const JointWeights& joint_weights = triangles.joint_weights[vertex];
			matrix = joint_matrices[joint_weights.joints[0]] * joint_weights.weights[0];
			for (size_t i = 1; i < joint_weights.joints.size(); i++)
			{
				matrix += joint_matrices[joint_weights.joints[i]] * joint_weights.weights[i];
			}
		}

		const lma::vec3& position = triangles.vertices[vertex].position;
		lma::vec3 transformed{};
		for (int axis = 0; axis < 3; axis++)
		{
			const lma::vec3 row{ matrix[4 * axis], matrix[4 * axis + 1], matrix[4 * axis + 2] };
			transformed[axis] = lma::vec3::Dot(row, position) + matrix[4 * axis + 3];
		}
		return transformed;
	}

	Model GltfReader::AddTo(Scene& scene)
	{
		const NodeReader node_reader(*file);
		Model model{ .nodes = node_reader.ReadNodes(), .skins = std::move(skins), .animations = std::move(animations) };
		std::map<const cgltf_primitive*, MeshHandle> added_meshes{};
		for (const auto& [primitive, triangles] : triangles_by_primitive)
		{
			const bool is_skinned = !triangles.joint_weights.empty();
			added_meshes[primitive] = is_skinned ? scene.AddMesh(triangles.vertices, triangles.indices, triangles.joint_weights) : scene.AddMesh(triangles.vertices, triangles.indices);
			model.meshes.push_back(added_meshes[primitive]);
		}

		constexpr float infinity = std::numeric_limits<float>::infinity();
		lma::vec3 lower_corner{ infinity, infinity, infinity };
		lma::vec3 upper_corner = -lower_corner;
		std::map<std::pair<const cgltf_material*, bool>, MaterialHandle> added_materials{};
		for (const PlacedPrimitive& placed : placed_primitives)
		{
			const bool is_flat = IsFlat(*placed.primitive);
			const auto [added_material, is_first_use] = added_materials.try_emplace({ placed.primitive->material, is_flat });
			if (is_first_use)
			{
				Material material = CreateMaterial(scene, model, placed.primitive->material);
				material.flat_shading = is_flat;
				added_material->second = scene.AddMaterial(material);
				model.materials.push_back(added_material->second);
			}

			ModelPart& part = model.parts.emplace_back();
			part.mesh = added_meshes[placed.primitive];
			part.material = added_material->second;
			part.transform = placed.transform;
			part.node = node_reader.GetIndex(*placed.node);
			std::vector<lma::mat4> joint_matrices{};
			if (placed.skin != nullptr)
			{
				part.skin = static_cast<u32>(cgltf_skin_index(file.get(), placed.skin));
				joint_matrices = model.skins[*part.skin].joint_matrices;
			}

			const Triangles& triangles = triangles_by_primitive[placed.primitive];
			for (size_t vertex = 0; vertex < triangles.vertices.size(); vertex++)
			{
				const lma::vec3 position = get_position(triangles, vertex, placed.transform, joint_matrices);
				for (int axis = 0; axis < 3; axis++)
				{
					lower_corner[axis] = std::min(lower_corner[axis], position[axis]);
					upper_corner[axis] = std::max(upper_corner[axis], position[axis]);
				}
			}
		}

		if (!model.parts.empty())
		{
			model.lower_corner = lower_corner;
			model.upper_corner = upper_corner;
		}
		return model;
	}

	GltfTriangles GltfReader::GetTriangles() const
	{
		GltfTriangles all{};
		std::map<const cgltf_material*, u32> added_materials{};
		for (const PlacedPrimitive& placed : placed_primitives)
		{
			const cgltf_material* const material = placed.primitive->material;
			const auto [added_material, is_first_use] = added_materials.try_emplace(material, static_cast<u32>(all.materials.size()));
			if (is_first_use)
			{
				const bool has_name = material != nullptr && material->name != nullptr;
				all.materials.push_back(has_name ? material->name : "");
			}

			const Triangles& triangles = triangles_by_primitive.at(placed.primitive);
			const u32 first_vertex = static_cast<u32>(all.positions.size());
			for (const u32 index : triangles.indices)
			{
				all.indices.push_back(first_vertex + index);
			}
			all.triangle_materials.insert(all.triangle_materials.end(), triangles.indices.size() / 3, added_material->second);

			const std::vector<lma::mat4> joint_matrices = placed.skin != nullptr ? skins[cgltf_skin_index(file.get(), placed.skin)].joint_matrices : std::vector<lma::mat4>{};
			for (size_t vertex = 0; vertex < triangles.vertices.size(); vertex++)
			{
				all.positions.push_back(get_position(triangles, vertex, placed.transform, joint_matrices));
			}
		}
		return all;
	}

	Material GltfReader::CreateMaterial(Scene& scene, Model& model, const cgltf_material* gltf_material)
	{
		if (gltf_material == nullptr)
		{
			/* What glTF says for meshes without a material */
			return { .metallic = 1.0f, .roughness = 1.0f };
		}
		if (!gltf_material->has_pbr_metallic_roughness && gltf_material->has_pbr_specular_glossiness)
		{
			Warn("The extension KHR_materials_pbrSpecularGlossiness is not supported, so some materials look wrong");
		}

		const cgltf_pbr_metallic_roughness& surface = gltf_material->pbr_metallic_roughness;
		const float* const base_color = surface.base_color_factor;
		const float* const emissive = gltf_material->emissive_factor;
		const float emissive_strength = gltf_material->has_emissive_strength ? gltf_material->emissive_strength.emissive_strength : 1.0f;

		Material material{
			.base_color = { base_color[0], base_color[1], base_color[2] },
			.base_color_texture = AddTextureOnce(scene, model, surface.base_color_texture, TextureContent::Color),
			.metallic = surface.metallic_factor,
			.roughness = surface.roughness_factor,
			.metallic_roughness_texture = AddTextureOnce(scene, model, surface.metallic_roughness_texture, TextureContent::Values),
			.normal_texture = AddTextureOnce(scene, model, gltf_material->normal_texture, TextureContent::Values),
			.normal_scale = gltf_material->normal_texture.scale,
			.occlusion_texture = AddTextureOnce(scene, model, gltf_material->occlusion_texture, TextureContent::Values),
			.occlusion_strength = gltf_material->occlusion_texture.scale,
			.emissive = lma::vec3{ emissive[0], emissive[1], emissive[2] } * emissive_strength,
			.emissive_texture = AddTextureOnce(scene, model, gltf_material->emissive_texture, TextureContent::Color),
			.double_sided = gltf_material->double_sided != 0,
			.sway = ReadSway(*gltf_material),
		};
		if (gltf_material->alpha_mode == cgltf_alpha_mode_mask)
		{
			/* glTF compares it with the alpha of the texture times this one, while Material only has that of the texture */
			material.alpha_cutoff = gltf_material->alpha_cutoff / base_color[3];
		}
		if (gltf_material->alpha_mode == cgltf_alpha_mode_blend)
		{
			material.transparency = Transparency::Fade;
			material.opacity = base_color[3];
		}
		return material;
	}

	float GltfReader::ReadSway(const cgltf_material& material)
	{
		const char* const value = FindProperty(material.extras.data, "sway");
		if (value == nullptr)
		{
			return 0.0f;
		}

		char* end = nullptr;
		const float sway = std::strtof(value, &end);
		const bool is_valid = end != value && std::isfinite(sway) && sway >= 0.0f;
		if (!is_valid)
		{
			Warn("The property sway of a material has to be a number that is not negative, so some things do not sway");
			return 0.0f;
		}
		return sway;
	}

	TextureHandle GltfReader::AddTextureOnce(Scene& scene, Model& model, const cgltf_texture_view& view, TextureContent content)
	{
		if (view.texture == nullptr || view.texture->image == nullptr)
		{
			return {};
		}
		if (view.texcoord != 0)
		{
			Warn("Only the first set of texture coordinates is supported, so some textures are in the wrong place");
		}
		if (view.has_transform)
		{
			Warn("The extension KHR_texture_transform is not supported, so some textures are in the wrong place");
		}

		TextureWrap wrap = TextureWrap::Repeat;
		if (const cgltf_sampler* const sampler = view.texture->sampler)
		{
			const bool is_clamped = sampler->wrap_s == cgltf_wrap_mode_clamp_to_edge && sampler->wrap_t == cgltf_wrap_mode_clamp_to_edge;
			const bool is_repeated = sampler->wrap_s == cgltf_wrap_mode_repeat && sampler->wrap_t == cgltf_wrap_mode_repeat;
			if (!is_clamped && !is_repeated)
			{
				Warn("Textures can only repeat or clamp in both directions, so some repeat that should not");
			}
			wrap = is_clamped ? TextureWrap::Clamp : TextureWrap::Repeat;
		}

		const auto [position, is_first_use] = added_textures.try_emplace({ view.texture->image, content, wrap });
		if (is_first_use)
		{
			position->second = scene.AddTexture(images[view.texture->image], content, wrap);
			model.textures.push_back(position->second);
		}
		return position->second;
	}
}
