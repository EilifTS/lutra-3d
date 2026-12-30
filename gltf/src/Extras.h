#pragma once
#include <string>

namespace l3d
{
	/* Where the value of a custom property starts in the JSON object that a glTF file has as "extras". Null if there is no such
	   property. Only the properties of the object itself count, and not those of objects inside of it. */
	const char* FindProperty(const char* extras, const std::string& name);
}
