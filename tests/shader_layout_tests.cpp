#include <gtest/gtest.h>
#include <lutra-math/Types.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

/* The words of a compiled shader, from the header that it was written to as an array of bytes */
static std::vector<u32> read_spirv(const std::filesystem::path& header)
{
	std::ifstream file(header);
	const std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

	std::vector<u32> words{};
	u32 byte_count = 0;
	size_t position = text.find("[] = {");
	while (position != std::string::npos && (position = text.find("0x", position)) != std::string::npos)
	{
		if (byte_count % 4 == 0)
		{
			words.push_back(0);
		}
		words.back() |= static_cast<u32>(std::stoul(text.substr(position, 4), nullptr, 16)) << (8 * (byte_count % 4));
		byte_count++;
		position += 4;
	}
	return words;
}

/* The structs in the buffers and push constants of a compiled shader */
class ShaderLayouts
{
public:
	explicit ShaderLayouts(const std::vector<u32>& spirv)
	{
		constexpr size_t header_size = 5;
		for (size_t i = header_size; i < spirv.size(); i += spirv[i] >> 16)
		{
			ReadInstruction(spirv[i] & 0xFFFF, &spirv[i + 1], spirv[i] >> 16);
		}
	}

	std::vector<std::string> FindGaps() const
	{
		std::vector<std::string> gaps{};
		for (const auto& [type, offsets] : member_offsets)
		{
			u32 end_of_last_member = 0;
			for (const auto& [member, offset] : offsets)
			{
				if (offset != end_of_last_member)
				{
					gaps.push_back("before member " + std::to_string(member) + " of " + names.at(type));
				}
				end_of_last_member = offset + sizes.at(member_types.at(type)[member]);
			}
		}
		for (const auto& [array, stride] : array_strides)
		{
			const u32 element_type = element_types.at(array);
			if (stride != sizes.at(element_type))
			{
				gaps.push_back("after " + (names.contains(element_type) ? names.at(element_type) : "an element of an array"));
			}
		}
		return gaps;
	}

	std::set<std::string> StructNames() const
	{
		std::set<std::string> struct_names{};
		for (const auto& [type, offsets] : member_offsets)
		{
			struct_names.insert(names.at(type));
		}
		return struct_names;
	}

private:
	/* The numbers are from the SPIR-V specification */
	void ReadInstruction(u32 opcode, const u32* operands, u32 word_count)
	{
		constexpr u32 decoration_array_stride = 6;
		constexpr u32 decoration_offset = 35;
		switch (opcode)
		{
		case 5: /* OpName */
			names[operands[0]] = reinterpret_cast<const char*>(operands + 1);
			break;
		case 71: /* OpDecorate */
			if (operands[1] == decoration_array_stride)
			{
				array_strides[operands[0]] = operands[2];
			}
			break;
		case 72: /* OpMemberDecorate */
			if (operands[2] == decoration_offset)
			{
				member_offsets[operands[0]][operands[1]] = operands[3];
			}
			break;
		case 21: /* OpTypeInt */
		case 22: /* OpTypeFloat */
			sizes[operands[0]] = operands[1] / 8;
			break;
		case 23: /* OpTypeVector */
		case 24: /* OpTypeMatrix */
			sizes[operands[0]] = sizes[operands[1]] * operands[2];
			break;
		case 43: /* OpConstant */
			constants[operands[1]] = operands[2];
			break;
		case 28: /* OpTypeArray */
			element_types[operands[0]] = operands[1];
			sizes[operands[0]] = sizes[operands[1]] * constants[operands[2]];
			break;
		case 29: /* OpTypeRuntimeArray */
			element_types[operands[0]] = operands[1];
			break;
		case 30: /* OpTypeStruct */
			for (const u32* member_type = operands + 1; member_type != operands + word_count - 1; member_type++)
			{
				member_types[operands[0]].push_back(*member_type);
				sizes[operands[0]] += sizes[*member_type];
			}
			break;
		default:
			break;
		}
	}

	/* By the id of a type */
	std::map<u32, std::string> names{};
	std::map<u32, u32> sizes{};
	std::map<u32, std::vector<u32>> member_types{};
	std::map<u32, std::map<u32, u32>> member_offsets{};
	std::map<u32, u32> element_types{};
	std::map<u32, u32> array_strides{};

	/* By the id of the constant */
	std::map<u32, u32> constants{};
};

/* C++ leaves no gaps in the same structs, so without any in the shaders every member is at the same place in both */
TEST(ShaderLayouts, AllCompiledShaders_HaveNoGapsInTheirStructs)
{
	std::set<std::string> struct_names{};
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(SHADER_DIR))
	{
		const std::string file_name = entry.path().filename().string();
		const bool is_compiled_shader = file_name.ends_with(".vs.h") || file_name.ends_with(".ps.h") || file_name.ends_with(".cs.h");
		if (!is_compiled_shader)
		{
			continue;
		}

		const ShaderLayouts layouts(read_spirv(entry.path()));

		for (const std::string& gap : layouts.FindGaps())
		{
			ADD_FAILURE() << file_name << " has a gap " << gap;
		}
		struct_names.merge(layouts.StructNames());
	}

	for (const char* name : { "VertexPosition", "VertexAttributes", "Material", "Instance", "Box", "Candidate", "LocalLight", "View", "Wind", "PolygonParticle", "LightingParameters", "type.PushConstant.CullingConstants" })
	{
		EXPECT_TRUE(struct_names.contains(name)) << name << " is not in any shader";
	}
}
