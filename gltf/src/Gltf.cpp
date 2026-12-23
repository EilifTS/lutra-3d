#include <lutra-3d-gltf/Gltf.h>
#include <lutra-3d/Material.h>
#include <lutra-3d/Texture.h>
#include <lutra-3d/Vertex.h>
#include <lutra-gfx/Image.h>
#include <cgltf.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <string_view>
#include <tuple>
#include <utility>

namespace l3d
{
	namespace
	{
		struct Triangles
		{
			std::vector<Vertex> vertices{};
			std::vector<u32> indices{};
		};

		/* A mesh of a glTF file consists of primitives, which have one material each */
		struct PlacedPrimitive
		{
			const cgltf_primitive* primitive{};
			lma::mat4 transform{};
		};

		/* Reads everything from the file before anything is added to a scene, so that the scene is left alone on errors */
		class GltfReader
		{
		public:
			explicit GltfReader(const std::string& path) : path(path) {}

			/* Returns false if there is an error */
			bool Read();

			Model AddTo(Scene& scene);

			std::string error{};
			std::vector<std::string> warnings{};

		private:
			bool Parse();
			void WarnAboutUnsupportedFeatures();

			void PlacePrimitives(const cgltf_node& node);
			bool ReadTriangles(const cgltf_primitive& primitive);

			bool ReadImagesOf(const cgltf_material& material);
			bool ReadImage(const cgltf_image& image);

			Material CreateMaterial(Scene& scene, Model& model, const cgltf_material* material);
			TextureHandle AddTextureOnce(Scene& scene, Model& model, const cgltf_texture_view& view, TextureContent content);

			bool Fail(const std::string& message);
			void Warn(const std::string& message);

			std::string path{};
			std::unique_ptr<cgltf_data, decltype(&cgltf_free)> file{ nullptr, cgltf_free };

			std::vector<PlacedPrimitive> placed_primitives{};
			std::map<const cgltf_primitive*, Triangles> triangles_by_primitive{};
			std::map<const cgltf_image*, lgx::Image> images{};
			std::map<std::tuple<const cgltf_image*, TextureContent, TextureWrap>, TextureHandle> added_textures{};
		};
	}

	GltfResult LoadGltf(Scene& scene, const std::string& path)
	{
		GltfReader reader(path);
		if (!reader.Read())
		{
			return { .error = reader.error };
		}

		Model model = reader.AddTo(scene);
		return { .model = std::move(model), .warnings = reader.warnings };
	}

	std::vector<InstanceHandle> AddInstances(Scene& scene, const Model& model, const lma::mat4& transform)
	{
		std::vector<InstanceHandle> instances{};
		for (const Instance& part : model.parts)
		{
			instances.push_back(scene.AddInstance({ .mesh = part.mesh, .material = part.material, .transform = transform * part.transform }));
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

	bool GltfReader::Read()
	{
		if (!Parse())
		{
			return false;
		}
		WarnAboutUnsupportedFeatures();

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

		for (const PlacedPrimitive& placed : placed_primitives)
		{
			const cgltf_primitive& primitive = *placed.primitive;
			if (!triangles_by_primitive.contains(&primitive) && !ReadTriangles(primitive))
			{
				return false;
			}
			if (primitive.material != nullptr && !ReadImagesOf(*primitive.material))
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

	void GltfReader::WarnAboutUnsupportedFeatures()
	{
		if (file->animations_count > 0)
		{
			Warn("Animations are not supported");
		}
		if (file->skins_count > 0)
		{
			Warn("Skins are not supported, so everything is shown as it is without bones");
		}
	}

	/* glTF stores the columns after each other */
	static lma::mat4 get_transform(const cgltf_node& node)
	{
		std::array<float, 16> columns{};
		cgltf_node_transform_world(&node, columns.data());

		lma::mat4 transform{};
		for (int row = 0; row < 4; row++)
		{
			for (int column = 0; column < 4; column++)
			{
				transform[4 * row + column] = columns[4 * column + row];
			}
		}
		return transform;
	}

	static bool is_mirroring(const lma::mat4& transform)
	{
		const lma::vec3 row0{ transform[0], transform[1], transform[2] };
		const lma::vec3 row1{ transform[4], transform[5], transform[6] };
		const lma::vec3 row2{ transform[8], transform[9], transform[10] };
		return lma::vec3::Dot(row0, lma::vec3::Cross(row1, row2)) < 0.0f;
	}

	void GltfReader::PlacePrimitives(const cgltf_node& node)
	{
		if (node.mesh != nullptr)
		{
			const lma::mat4 transform = get_transform(node);
			if (is_mirroring(transform))
			{
				Warn("Mirrored parts are not supported, and are shown inside out");
			}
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
				placed_primitives.push_back({ .primitive = &primitive, .transform = transform });
			}
		}

		for (size_t i = 0; i < node.children_count; i++)
		{
			PlacePrimitives(*node.children[i]);
		}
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

	/* Empty if the attribute does not have the expected type */
	template <typename Vector>
	static std::vector<Vector> read_vectors(const cgltf_accessor& accessor, cgltf_type type)
	{
		std::vector<Vector> vectors(accessor.count);
		const size_t float_count = accessor.count * cgltf_num_components(type);
		static_assert(sizeof(Vector) % sizeof(float) == 0);
		if (accessor.type != type || cgltf_accessor_unpack_floats(&accessor, reinterpret_cast<float*>(vectors.data()), float_count) != float_count)
		{
			return {};
		}
		return vectors;
	}

	/* Every triangle gets vertices of its own, since it has another normal than the ones next to it */
	static Triangles create_flat_triangles(const Triangles& triangles)
	{
		Triangles flat{};
		for (size_t i = 0; i < triangles.indices.size(); i += 3)
		{
			std::array<Vertex, 3> corners{};
			for (size_t corner = 0; corner < 3; corner++)
			{
				corners[corner] = triangles.vertices[triangles.indices[i + corner]];
			}
			const lma::vec3 normal = lma::vec3::Cross(corners[1].position - corners[0].position, corners[2].position - corners[0].position);
			for (Vertex& vertex : corners)
			{
				vertex.normal = normal;
				flat.indices.push_back(static_cast<u32>(flat.vertices.size()));
				flat.vertices.push_back(vertex);
			}
		}
		return flat;
	}

	bool GltfReader::ReadTriangles(const cgltf_primitive& primitive)
	{
		const cgltf_accessor* const position_accessor = find_attribute(primitive, cgltf_attribute_type_position);
		if (position_accessor == nullptr)
		{
			return Fail("There is a mesh without positions");
		}
		const std::vector<lma::vec3> positions = read_vectors<lma::vec3>(*position_accessor, cgltf_type_vec3);
		if (positions.empty())
		{
			return Fail("The positions of a mesh could not be read");
		}

		std::vector<lma::vec3> normals{};
		if (const cgltf_accessor* const accessor = find_attribute(primitive, cgltf_attribute_type_normal))
		{
			normals = read_vectors<lma::vec3>(*accessor, cgltf_type_vec3);
		}
		std::vector<lma::vec2> texture_coordinates{};
		if (const cgltf_accessor* const accessor = find_attribute(primitive, cgltf_attribute_type_texcoord))
		{
			texture_coordinates = read_vectors<lma::vec2>(*accessor, cgltf_type_vec2);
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

		if (normals.empty())
		{
			triangles = create_flat_triangles(triangles);
		}
		for (Vertex& vertex : triangles.vertices)
		{
			/* Triangles without an area have no normal, but can not be seen either */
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

	Model GltfReader::AddTo(Scene& scene)
	{
		Model model{};
		std::map<const cgltf_primitive*, MeshHandle> added_meshes{};
		for (const auto& [primitive, triangles] : triangles_by_primitive)
		{
			added_meshes[primitive] = scene.AddMesh(triangles.vertices, triangles.indices);
			model.meshes.push_back(added_meshes[primitive]);
		}

		constexpr float infinity = std::numeric_limits<float>::infinity();
		lma::vec3 lower_corner{ infinity, infinity, infinity };
		lma::vec3 upper_corner = -lower_corner;
		std::map<const cgltf_material*, MaterialHandle> added_materials{};
		for (const PlacedPrimitive& placed : placed_primitives)
		{
			const cgltf_material* const gltf_material = placed.primitive->material;
			if (!added_materials.contains(gltf_material))
			{
				added_materials[gltf_material] = scene.AddMaterial(CreateMaterial(scene, model, gltf_material));
				model.materials.push_back(added_materials[gltf_material]);
			}
			model.parts.push_back({ .mesh = added_meshes[placed.primitive], .material = added_materials[gltf_material], .transform = placed.transform });

			for (const Vertex& vertex : triangles_by_primitive[placed.primitive].vertices)
			{
				for (int axis = 0; axis < 3; axis++)
				{
					const lma::vec3 row{ placed.transform[4 * axis], placed.transform[4 * axis + 1], placed.transform[4 * axis + 2] };
					const float coordinate = lma::vec3::Dot(row, vertex.position) + placed.transform[4 * axis + 3];
					lower_corner[axis] = std::min(lower_corner[axis], coordinate);
					upper_corner[axis] = std::max(upper_corner[axis], coordinate);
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
		if (gltf_material->alpha_mode == cgltf_alpha_mode_blend)
		{
			Warn("Transparent materials are not supported, and are shown as if they were not transparent");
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
		};
		if (gltf_material->alpha_mode == cgltf_alpha_mode_mask)
		{
			/* glTF compares it with the alpha of the texture times this one, while Material only has that of the texture */
			material.alpha_cutoff = gltf_material->alpha_cutoff / base_color[3];
		}
		return material;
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
