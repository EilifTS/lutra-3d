#include <gtest/gtest.h>
#include <lutra-3d-gltf/Gltf.h>
#include "SceneRendering.h"
#include "TestFolder.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
	constexpr Pixel black{ 0, 0, 0, 255 };
	const l3d::Lighting sun_and_sky{ .sun = { .direction = { -1.0f, -0.6f, -1.0f }, .illuminance = { 1.5f, 1.5f, 1.5f } }, .sky = l3d::Sky::Uniform({ 0.1f, 0.1f, 0.1f }) };
	const l3d::Transform in_front_of_the_camera{ .position = { 0.0f, 0.0f, -2.0f } };

	/* The same square as AddSquare makes */
	std::string CreateSquareBuffer()
	{
		std::string bytes{};
		Append<float>(bytes, { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 });
		Append<float>(bytes, { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 });
		Append<float>(bytes, { 0, 1, 1, 1, 1, 0, 0, 0 });
		Append<uint16_t>(bytes, { 0, 1, 2, 0, 2, 3 });
		return bytes;
	}

	/* The parts of a glTF file with a square that differ between the tests */
	struct SquareFile
	{
		std::string attributes{ R"("POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2)" };
		std::string primitive_material{ R"(, "material": 0)" };
		std::string material{ "{}" };
		std::string nodes{ R"({ "mesh": 0 })" };
		std::string buffer_uri{ R"("uri": "square.bin",)" };
		std::string image{ R"({ "uri": "image.png" })" };
		std::string more_buffer_views{};
		std::string more{};
		u32 index_count{ 6 };
		size_t buffer_size{ 140 };

		std::string ToJson() const
		{
			return R"({ "asset": { "version": "2.0" }, "scene": 0, "scenes": [{ "nodes": [0] }],
				"nodes": [)" + nodes + R"(],
				"meshes": [{ "primitives": [{ "attributes": {)" + attributes + R"(}, "indices": 3)" + primitive_material + R"( }] }],
				"materials": [)" + material + R"(],
				"textures": [{ "source": 0 }],
				"images": [)" + image + R"(],
				"accessors": [
					{ "bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [-1, -1, 0], "max": [1, 1, 0] },
					{ "bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3" },
					{ "bufferView": 2, "componentType": 5126, "count": 4, "type": "VEC2" },
					{ "bufferView": 3, "componentType": 5123, "count": )" + std::to_string(index_count) + R"(, "type": "SCALAR" }],
				"bufferViews": [
					{ "buffer": 0, "byteOffset": 0, "byteLength": 48 },
					{ "buffer": 0, "byteOffset": 48, "byteLength": 48 },
					{ "buffer": 0, "byteOffset": 96, "byteLength": 32 },
					{ "buffer": 0, "byteOffset": 128, "byteLength": 12 })" + more_buffer_views + R"(],
				"buffers": [{ )" + buffer_uri + R"( "byteLength": )" + std::to_string(buffer_size) + " }]" + more + " }";
		}

		/* Returns the path of the .gltf file */
		std::string WriteTo(const TestFolder& folder) const
		{
			folder.Write("square.bin", CreateSquareBuffer());
			return folder.Write("square.gltf", ToJson());
		}
	};

	lgx::Image CreateTwoColorImage()
	{
		const std::vector<uint8_t> pixels = { 255, 40, 20, 255, 30, 200, 90, 255 };
		lgx::Image image(2, 1);
		for (u32 i = 0; i < pixels.size(); i++)
		{
			image.SetData(i, static_cast<char>(pixels[i]));
		}
		return image;
	}

	void WriteImage(const TestFolder& folder, const std::string& name)
	{
		ASSERT_TRUE(CreateTwoColorImage().Save(folder.PathOf(name).c_str()));
	}

	RenderedImage RenderGltf(const std::string& path, const l3d::GltfOptions& options = {})
	{
		SceneTest test{};
		test.scene.lighting = sun_and_sky;
		const l3d::GltfResult result = l3d::LoadGltf(test.scene, path, options);
		EXPECT_TRUE(result.model.has_value()) << result.error;
		EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
		if (result.model)
		{
			l3d::AddInstances(test.scene, *result.model, in_front_of_the_camera.ToMatrix());
		}
		return test.Render();
	}

	RenderedImage RenderSquare(l3d::Material material, bool has_texture = false, const lma::mat4& transform = l3d::Transform{}.ToMatrix())
	{
		SceneTest test{};
		test.scene.lighting = sun_and_sky;
		if (has_texture)
		{
			material.base_color_texture = test.scene.AddTexture(CreateTwoColorImage(), l3d::TextureContent::Color);
		}
		test.scene.AddInstance({ .mesh = AddSquare(test.scene), .material = test.scene.AddMaterial(material), .transform = in_front_of_the_camera.ToMatrix() * transform });
		return test.Render();
	}

	const std::string textured_material = R"({ "pbrMetallicRoughness": { "baseColorTexture": { "index": 0 }, "baseColorFactor": [0.5, 1, 1, 1], "metallicFactor": 0.25, "roughnessFactor": 0.6 } })";
	const l3d::Material material_without_the_texture{ .base_color = { 0.5f, 1.0f, 1.0f }, .metallic = 0.25f, .roughness = 0.6f };
}

TEST(Gltf, LoadGltf_WithFilesNextToIt_LooksLikeTheSameSceneInCode)
{
	const TestFolder folder{};
	WriteImage(folder, "two colors.png");

	const RenderedImage image = RenderGltf(SquareFile{ .material = textured_material, .image = R"({ "uri": "two%20colors.png" })" }.WriteTo(folder));

	EXPECT_EQ(image.pixels, RenderSquare(material_without_the_texture, true).pixels);
}

TEST(Gltf, LoadGltf_OfAGlb_ReadsTheImageInsideOfIt)
{
	const TestFolder folder{};
	WriteImage(folder, "image.png");
	std::ifstream image_file(folder.PathOf("image.png"), std::ios::binary);
	const std::string image_content(std::istreambuf_iterator<char>(image_file), {});

	std::string buffer = CreateSquareBuffer() + image_content;
	buffer.resize((buffer.size() + 3) / 4 * 4);
	std::string json = SquareFile{
		.material = textured_material,
		.buffer_uri = "",
		.image = R"({ "bufferView": 4, "mimeType": "image/png" })",
		.more_buffer_views = R"(, { "buffer": 0, "byteOffset": 140, "byteLength": )" + std::to_string(image_content.size()) + " }",
		.buffer_size = buffer.size(),
	}.ToJson();
	json.resize((json.size() + 3) / 4 * 4, ' ');

	std::string glb = "glTF";
	const auto append_chunk = [&glb](const char* type, const std::string& content)
	{
		Append<u32>(glb, { static_cast<u32>(content.size()) });
		glb += std::string(type, 4) + content;
	};
	constexpr u32 version = 2;
	const u32 header_and_chunk_headers_size = 12 + 2 * 8;
	Append<u32>(glb, { version, static_cast<u32>(header_and_chunk_headers_size + json.size() + buffer.size()) });
	append_chunk("JSON", json);
	append_chunk("BIN\0", buffer);

	EXPECT_EQ(RenderGltf(folder.Write("square.glb", glb)).pixels, RenderSquare(material_without_the_texture, true).pixels);
}

TEST(Gltf, LoadGltf_WithAnImageInADataUri_ReadsIt)
{
	const TestFolder folder{};
	/* A PNG with one pixel in the color (255, 0, 0) */
	const std::string red_png = "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC";
	const SquareFile file{
		.material = R"({ "pbrMetallicRoughness": { "baseColorTexture": { "index": 0 }, "metallicFactor": 0, "roughnessFactor": 0.5 } })",
		.image = R"({ "uri": "data:image/png;base64,)" + red_png + R"(" })",
	};

	const RenderedImage image = RenderGltf(file.WriteTo(folder));

	EXPECT_EQ(image.pixels, RenderSquare({ .base_color = { 1.0f, 0.0f, 0.0f } }).pixels);
}

TEST(Gltf, LoadGltf_WithNodesInsideOfEachOther_CombinesTheirTransforms)
{
	const TestFolder folder{};
	/* The matrix has its columns after each other, and moves by (0.4, 0, 0) */
	const SquareFile file{
		.nodes = R"({ "children": [1], "translation": [0, 0.3, 0], "rotation": [0, 0, 0.3826834, 0.9238795] },
			{ "children": [2], "matrix": [1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0.4, 0, 0, 1] },
			{ "mesh": 0, "scale": [0.5, 0.2, 1] })",
	};

	const RenderedImage image = RenderGltf(file.WriteTo(folder));

	const l3d::Transform outer{ .position = { 0.0f, 0.3f, 0.0f }, .rotation = lma::quat::RotationZ(static_cast<float>(lma::pi / 4.0)) };
	const l3d::Transform inner{ .position = { 0.4f, 0.0f, 0.0f }, .scale = { 0.5f, 0.2f, 1.0f } };
	EXPECT_EQ(image.pixels, RenderSquare({ .metallic = 1.0f, .roughness = 1.0f }, false, outer.ToMatrix() * inner.ToMatrix()).pixels);
}

TEST(Gltf, LoadGltf_WithoutNormalsOrMaterial_MakesTheSurfaceFlatAndUsesTheDefaults)
{
	const TestFolder folder{};

	const RenderedImage image = RenderGltf(SquareFile{ .attributes = R"("POSITION": 0)", .primitive_material = "" }.WriteTo(folder));

	EXPECT_EQ(image.pixels, RenderSquare({ .metallic = 1.0f, .roughness = 1.0f }).pixels);
}

TEST(Gltf, LoadGltf_WithFlatShading_IgnoresTheNormals)
{
	const TestFolder folder{};
	/* The positions as normals point away from the middle, like those of something round */
	const std::string path = SquareFile{ .attributes = R"("POSITION": 0, "NORMAL": 0)" }.WriteTo(folder);

	const RenderedImage flat = RenderGltf(path, { .flat_shading = true });

	const RenderedImage expected = RenderSquare({ .metallic = 1.0f, .roughness = 1.0f });
	EXPECT_EQ(flat.pixels, expected.pixels);
	EXPECT_NE(RenderGltf(path).pixels, expected.pixels);
}

TEST(Gltf, LoadGltf_WithAMaterialForPartsWithAndWithoutNormals_KeepsTheNormalsOfTheFirst)
{
	const TestFolder folder{};
	const auto load = [&folder](const std::string& nodes)
	{
		const std::string more = R"(, "meshes": [
			{ "primitives": [{ "attributes": { "POSITION": 0, "NORMAL": 0 }, "indices": 3, "material": 0 }] },
			{ "primitives": [{ "attributes": { "POSITION": 0 }, "indices": 3, "material": 0 }] }])";
		std::string json = SquareFile{ .nodes = nodes, .more = more }.ToJson();
		const size_t first_meshes = json.find("\"meshes\"");
		json.erase(first_meshes, json.find("\"materials\"") - first_meshes);
		folder.Write("square.bin", CreateSquareBuffer());
		return folder.Write("two.gltf", json);
	};

	const RenderedImage both = RenderGltf(load(R"({ "children": [1, 2] }, { "mesh": 0, "translation": [-1, 0, 0], "scale": [0.8, 1, 1] }, { "mesh": 1, "translation": [1, 0, 0], "scale": [0.8, 1, 1] })"));
	const RenderedImage only_with_normals = RenderGltf(load(R"({ "children": [1] }, { "mesh": 0, "translation": [-1, 0, 0], "scale": [0.8, 1, 1] })"));
	const RenderedImage only_without = RenderGltf(load(R"({ "children": [1] }, { "mesh": 1, "translation": [1, 0, 0], "scale": [0.8, 1, 1] })"));

	EXPECT_EQ(both.At(-0.5f, -0.2f), only_with_normals.At(-0.5f, -0.2f));
	EXPECT_EQ(both.At(0.5f, -0.2f), only_without.At(0.5f, -0.2f));
	EXPECT_NE(both.At(-0.5f, -0.2f), both.At(0.5f, -0.2f));
}

TEST(Gltf, LoadGltf_ReadsTheRestOfTheMaterial)
{
	const TestFolder folder{};
	const SquareFile file{
		.material = R"({ "doubleSided": true, "emissiveFactor": [0.1, 0.2, 0.05], "extensions": { "KHR_materials_emissive_strength": { "emissiveStrength": 3 } } })",
		.nodes = R"({ "mesh": 0, "rotation": [0, 1, 0, 0] })",
		.more = R"(, "extensionsUsed": ["KHR_materials_emissive_strength"], "extensionsRequired": ["KHR_materials_emissive_strength"])",
	};

	const RenderedImage image = RenderGltf(file.WriteTo(folder));

	const l3d::Material expected{ .metallic = 1.0f, .roughness = 1.0f, .emissive = { 0.3f, 0.6f, 0.15f }, .double_sided = true };
	const l3d::Transform turned_around{ .rotation = lma::quat(0.0f, 0.0f, 1.0f, 0.0f) };
	EXPECT_EQ(image.pixels, RenderSquare(expected, false, turned_around.ToMatrix()).pixels);
	EXPECT_NE(image.Middle(), black);
}

TEST(Gltf, LoadGltf_WithTheCustomPropertySway_LetsTheMaterialSway)
{
	const TestFolder folder{};
	const lma::mat4 above_its_origin = l3d::Transform{ .position = { 0.0f, 1.0f, 0.0f } }.ToMatrix();
	const std::string extras = R"({ "note": "\"sway\": 3", "sway of the parts": { "sway": 2 }, "sway" : 0.05, "order": ["sway"] })";
	const std::string path = SquareFile{ .material = R"({ "extras": )" + extras + " }" }.WriteTo(folder);

	SceneTest test{};
	test.scene.lighting = sun_and_sky;
	test.scene.wind = { .speed = 5.0f };
	const l3d::GltfResult result = l3d::LoadGltf(test.scene, path);
	ASSERT_TRUE(result.model.has_value()) << result.error;
	EXPECT_TRUE(result.warnings.empty());
	l3d::AddInstances(test.scene, *result.model, in_front_of_the_camera.ToMatrix() * above_its_origin);
	const RenderedImage image = test.Render();

	const auto render_expected = [&](const float sway) {
		SceneTest expected{};
		expected.scene.lighting = sun_and_sky;
		expected.scene.wind = { .speed = 5.0f };
		const l3d::MaterialHandle material = expected.scene.AddMaterial({ .metallic = 1.0f, .roughness = 1.0f, .sway = sway });
		expected.scene.AddInstance({ .mesh = AddSquare(expected.scene), .material = material, .transform = in_front_of_the_camera.ToMatrix() * above_its_origin });
		return expected.Render().pixels;
	};
	EXPECT_EQ(image.pixels, render_expected(0.05f));
	EXPECT_NE(image.pixels, render_expected(0.0f));
}

TEST(Gltf, LoadGltf_WithASwayThatIsNotOne_WarnsAndDoesNotSway)
{
	for (const std::string value : { R"("a lot")", "-1", "null" })
	{
		const TestFolder folder{};
		SceneTest test{};

		const l3d::GltfResult result = l3d::LoadGltf(test.scene, SquareFile{ .material = R"({ "extras": { "sway": )" + value + " } }" }.WriteTo(folder));

		EXPECT_TRUE(result.model.has_value()) << value;
		ASSERT_EQ(result.warnings.size(), 1u) << value;
		EXPECT_NE(result.warnings.front().find("sway"), std::string::npos) << value;
	}
}

TEST(Gltf, LoadGltf_WithAnAlphaMask_ComparesTheCutoffWithTheTextureTimesTheFactor)
{
	const TestFolder folder{};
	lgx::Image image(2, 1);
	constexpr uint8_t left_alpha = 128;
	constexpr uint8_t right_alpha = 230;
	image.SetData(3, static_cast<char>(left_alpha));
	image.SetData(7, static_cast<char>(right_alpha));
	ASSERT_TRUE(image.Save(folder.PathOf("image.png").c_str()));
	const SquareFile file{
		.material = R"({ "alphaMode": "MASK", "alphaCutoff": 0.4, "pbrMetallicRoughness": { "baseColorTexture": { "index": 0 }, "baseColorFactor": [1, 1, 1, 0.5] } })",
	};
	SceneTest test{};
	test.scene.lighting = { .sun = { .illuminance = {} }, .sky = l3d::Sky::Uniform({ 1.0f, 1.0f, 1.0f }) };

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(folder));
	ASSERT_TRUE(result.model.has_value()) << result.error;
	l3d::AddInstances(test.scene, *result.model, in_front_of_the_camera.ToMatrix());
	const RenderedImage rendered = test.Render();

	/* 0.25 is cut off and 0.45 is not. The surface is black, and the sky behind it bright. */
	EXPECT_GT(rendered.At(-0.25f, 0.0f).r, 200);
	EXPECT_LT(rendered.At(0.25f, 0.0f).r, 100);
}

TEST(Gltf, LoadGltf_WithAlphaBlending_FadesByTheFactor)
{
	const TestFolder folder{};
	const SquareFile file{ .material = R"({ "alphaMode": "BLEND", "pbrMetallicRoughness": { "baseColorFactor": [0.8, 0.4, 0.2, 0.5], "metallicFactor": 0 } })" };

	const RenderedImage image = RenderGltf(file.WriteTo(folder));

	const l3d::Material expected{ .base_color = { 0.8f, 0.4f, 0.2f }, .roughness = 1.0f, .transparency = l3d::Transparency::Fade, .opacity = 0.5f };
	EXPECT_EQ(image.pixels, RenderSquare(expected).pixels);
	EXPECT_NE(image.pixels, RenderSquare({ .base_color = { 0.8f, 0.4f, 0.2f }, .roughness = 1.0f }).pixels);
}

TEST(Gltf, LoadGltf_WithATextureThatIsUsedTwice_AddsItOnce)
{
	const TestFolder folder{};
	WriteImage(folder, "image.png");
	SceneWithoutRenderer test{};
	const SquareFile file{ .material = R"({ "occlusionTexture": { "index": 0 }, "normalTexture": { "index": 0 }, "emissiveTexture": { "index": 0 } })" };

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(folder));

	/* Once as values and once as colors */
	ASSERT_TRUE(result.model.has_value()) << result.error;
	EXPECT_EQ(result.model->textures.size(), 2u);
}

TEST(Gltf, LoadGltf_GivesTheCornersOfTheModel)
{
	const TestFolder folder{};
	SceneWithoutRenderer test{};

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, SquareFile{ .nodes = R"({ "mesh": 0, "translation": [5, 6, 7], "scale": [2, 3, 4] })" }.WriteTo(folder));

	ASSERT_TRUE(result.model.has_value()) << result.error;
	EXPECT_EQ(result.model->lower_corner, lma::vec3(3.0f, 3.0f, 7.0f));
	EXPECT_EQ(result.model->upper_corner, lma::vec3(7.0f, 9.0f, 7.0f));
}

TEST(Gltf, ReadGltfTriangles_GivesAllPartsWhereTheyAreInTheFile)
{
	const TestFolder folder{};
	const SquareFile file{ .nodes = R"({ "mesh": 0, "scale": [2, 3, 4], "children": [1] }, { "mesh": 0, "translation": [0, 0, 1] })" };

	const l3d::GltfTrianglesResult result = l3d::ReadGltfTriangles(file.WriteTo(folder));

	ASSERT_TRUE(result.triangles.has_value()) << result.error;
	EXPECT_EQ(result.triangles->positions, (std::vector<lma::vec3>{ { -2, -3, 0 }, { 2, -3, 0 }, { 2, 3, 0 }, { -2, 3, 0 }, { -2, -3, 4 }, { 2, -3, 4 }, { 2, 3, 4 }, { -2, 3, 4 } }));
	EXPECT_EQ(result.triangles->indices, (std::vector<u32>{ 0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7 }));
}

TEST(Gltf, ReadGltfTriangles_NamesTheMaterialOfEachTriangle)
{
	const TestFolder folder{};
	const SquareFile file{
		.primitive_material = R"(, "material": 1 }, { "attributes": { "POSITION": 0 }, "indices": 3 }, { "attributes": { "POSITION": 0 }, "indices": 3, "material": 1)",
		.material = R"({ "name": "Unused" }, { "name": "Grass" })",
	};

	const l3d::GltfTrianglesResult result = l3d::ReadGltfTriangles(file.WriteTo(folder));

	ASSERT_TRUE(result.triangles.has_value()) << result.error;
	EXPECT_EQ(result.triangles->materials, (std::vector<std::string>{ "Grass", "" }));
	EXPECT_EQ(result.triangles->triangle_materials, (std::vector<u32>{ 0, 0, 1, 1, 0, 0 }));
}

TEST(Gltf, ReadGltfTriangles_WithoutTheImages_DoesNotNeedThem)
{
	const TestFolder folder{};

	const l3d::GltfTrianglesResult result = l3d::ReadGltfTriangles(SquareFile{ .material = textured_material }.WriteTo(folder));

	EXPECT_TRUE(result.triangles.has_value()) << result.error;
}

TEST(Gltf, ReadGltfTriangles_OfABrokenFile_SaysWhatIsWrong)
{
	const TestFolder folder{};
	const std::string path = SquareFile{ .index_count = 5 }.WriteTo(folder);

	const l3d::GltfTrianglesResult result = l3d::ReadGltfTriangles(path);

	EXPECT_FALSE(result.triangles.has_value());
	EXPECT_EQ(result.error, "Could not load " + path + ": There is a mesh whose indices do not make up triangles");
}

TEST(Gltf, RemoveModel_RemovesEverythingThatWasAdded)
{
	const TestFolder folder{};
	WriteImage(folder, "image.png");
	SceneTest test{};
	const l3d::GltfResult result = l3d::LoadGltf(test.scene, SquareFile{ .material = textured_material }.WriteTo(folder));
	ASSERT_TRUE(result.model.has_value()) << result.error;
	const l3d::Model& model = *result.model;
	const std::vector<l3d::InstanceHandle> instances = l3d::AddInstances(test.scene, model, in_front_of_the_camera.ToMatrix());
	test.Render();

	for (const l3d::InstanceHandle instance : instances)
	{
		test.scene.RemoveInstance(instance);
	}
	l3d::RemoveModel(test.scene, model);

	EXPECT_FALSE(test.scene.Contains(model.textures.at(0)));
	EXPECT_FALSE(test.scene.Contains(model.materials.at(0)));
	EXPECT_FALSE(test.scene.Contains(model.meshes.at(0)));
}

TEST(Gltf, LoadGltf_WithUnsupportedFeatures_WarnsAboutEach)
{
	const TestFolder folder{};
	WriteImage(folder, "image.png");
	SceneWithoutRenderer test{};
	const SquareFile file{
		.material = R"({ "emissiveTexture": { "index": 0, "texCoord": 1 } })",
		.nodes = R"({ "mesh": 0, "scale": [-1, 1, 1] })",
	};

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, file.WriteTo(folder));

	ASSERT_TRUE(result.model.has_value()) << result.error;
	for (const std::string& expected : { "Only the first set of texture coordinates", "Mirrored parts" })
	{
		EXPECT_TRUE(std::ranges::any_of(result.warnings, [&](const std::string& warning) { return warning.starts_with(expected); })) << expected;
	}
	EXPECT_EQ(result.warnings.size(), 2u);
}

struct BrokenFile
{
	std::string name{};
	SquareFile file{};
	std::string expected_error{};

	friend void PrintTo(const BrokenFile& broken_file, std::ostream* stream) { *stream << broken_file.name; }
};

class GltfWithAnError : public testing::TestWithParam<BrokenFile>
{
};

TEST_P(GltfWithAnError, LoadGltf_SaysWhatIsWrong)
{
	const TestFolder folder{};
	SceneWithoutRenderer test{};
	const std::string path = GetParam().file.WriteTo(folder);

	const l3d::GltfResult result = l3d::LoadGltf(test.scene, path);

	EXPECT_FALSE(result.model.has_value());
	EXPECT_TRUE(result.error.starts_with("Could not load " + path)) << result.error;
	EXPECT_NE(result.error.find(GetParam().expected_error), std::string::npos) << result.error;
}

INSTANTIATE_TEST_SUITE_P(, GltfWithAnError, testing::Values(
	BrokenFile{ "MissingImage", { .material = textured_material }, "image.png could not be read" },
	BrokenFile{ "MissingBuffer", { .buffer_uri = R"("uri": "missing.bin",)" }, "one that it needs, does not exist" },
	BrokenFile{ "UnsupportedExtension", { .more = R"(, "extensionsRequired": ["KHR_draco_mesh_compression"])" }, "It needs the extension KHR_draco_mesh_compression" },
	BrokenFile{ "MissingPositions", { .attributes = R"("NORMAL": 1)" }, "There is a mesh without positions" },
	BrokenFile{ "HalfATriangle", { .index_count = 5 }, "do not make up triangles" },
	BrokenFile{ "AccessorOutsideOfItsBuffer", { .index_count = 60 }, "data outside of its buffers" }),
	[](const testing::TestParamInfo<BrokenFile>& test) { return test.param.name; });

TEST(Gltf, LoadGltf_OfSomethingElse_SaysSo)
{
	const TestFolder folder{};
	SceneWithoutRenderer test{};

	const l3d::GltfResult missing = l3d::LoadGltf(test.scene, folder.PathOf("missing.gltf"));
	const l3d::GltfResult text = l3d::LoadGltf(test.scene, folder.Write("text.gltf", "This is not a glTF file"));

	EXPECT_NE(missing.error.find("does not exist"), std::string::npos) << missing.error;
	EXPECT_NE(text.error.find("It is not a glTF file"), std::string::npos) << text.error;
}
