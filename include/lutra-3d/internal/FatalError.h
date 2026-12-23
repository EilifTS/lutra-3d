#pragma once
#include <string>

namespace l3d
{
	/* Prints the message and stops the program, in release builds too */
	[[noreturn]] void FatalError(const std::string& message);
}
