#include <lutra-3d/Transform.h>

namespace l3d
{
	lma::mat4 Transform::ToMatrix() const
	{
		lma::mat4 matrix = rotation.ToMat4();
		for (int row = 0; row < 3; row++)
		{
			for (int column = 0; column < 3; column++)
			{
				matrix[4 * row + column] *= scale[column];
			}
			matrix[4 * row + 3] = position[row];
		}
		return matrix;
	}
}
