#pragma once
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

/* A folder that is deleted at the end of the test */
class TestFolder
{
public:
	TestFolder()
		: path(std::filesystem::temp_directory_path() / ("lutra_3d_test_" + std::to_string(std::random_device{}())))
	{
		std::filesystem::create_directories(path);
	}
	~TestFolder() { std::filesystem::remove_all(path); }

	TestFolder(const TestFolder&) = delete;
	TestFolder& operator=(const TestFolder&) = delete;

	std::string PathOf(const std::string& name) const { return (path / name).string(); }

	std::string Write(const std::string& name, const std::string& content) const
	{
		std::ofstream(path / name, std::ios::binary) << content;
		return PathOf(name);
	}

private:
	std::filesystem::path path{};
};

template <typename T>
void Append(std::string& bytes, const std::vector<T>& values)
{
	bytes.append(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
}
