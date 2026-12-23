#include <lutra-3d/internal/FatalError.h>
#include <cstdlib>
#include <iostream>

namespace l3d
{
	void FatalError(const std::string& message)
	{
		std::cerr << "Lutra3D error: " << message << std::endl;
		std::abort();
	}
}
