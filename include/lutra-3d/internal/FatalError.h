#pragma once
#include <string>

namespace l3d
{
	/* Prints the message and stops the program, in release builds too */
	[[noreturn]] void FatalError(const std::string& message);

	/* For what the program gives to the library. What only a mistake in the library itself can break is an assert instead. */
	inline void Require(bool is_valid, const char* message)
	{
		if (!is_valid)
		{
			FatalError(message);
		}
	}
}
