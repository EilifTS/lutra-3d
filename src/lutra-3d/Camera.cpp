#include <lutra-3d/Camera.h>
#include <cmath>

namespace l3d
{
	void Camera::LookAt(const lma::vec3& target)
	{
		const lma::vec3 direction = target - position;
		const float horizontal_distance = std::hypot(direction.x(), direction.z());

		const float yaw = std::atan2(-direction.x(), -direction.z());
		const float pitch = std::atan2(direction.y(), horizontal_distance);
		rotation = lma::quat::RotationY(yaw) * lma::quat::RotationX(pitch);
	}
}
