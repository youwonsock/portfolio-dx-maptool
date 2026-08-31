#include "pch.h"
#include "DepthMapShadow.h"

#include <cfloat>

DepthMapShadow::DepthMapShadow() = default;
DepthMapShadow::~DepthMapShadow() = default;

bool DepthMapShadow::Init(const Cube& terrainBounds, const Vector3& lightDirection)
{
	Release();
	if (!renderTarget.Init(static_cast<float>(resolution), static_cast<float>(resolution)))
		return false;
	textureMatrix = Matrix::Identity;
	textureMatrix._11 = 0.5f;
	textureMatrix._22 = -0.5f;
	textureMatrix._41 = 0.5f;
	textureMatrix._42 = 0.5f;
	if (!Update(terrainBounds, lightDirection))
	{
		Release();
		return false;
	}
	return true;
}

bool DepthMapShadow::Update(const Cube& terrainBounds, const Vector3& requestedDirection)
{
	const auto finite = [](const Vector3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	};
	if (!finite(terrainBounds.center) || !finite(terrainBounds.min) ||
		!finite(terrainBounds.max) || terrainBounds.size.x <= 0.0f ||
		terrainBounds.size.y <= 0.0f || terrainBounds.size.z <= 0.0f ||
		!finite(terrainBounds.size) || !finite(requestedDirection))
		return false;
	Vector3 direction = requestedDirection;
	if (direction.LengthSquared() < 1e-6f)
		return false;
	direction.Normalize();

	float largestExtent = terrainBounds.size.x;
	if (terrainBounds.size.y > largestExtent) largestExtent = terrainBounds.size.y;
	if (terrainBounds.size.z > largestExtent) largestExtent = terrainBounds.size.z;
	const float margin = largestExtent * 0.1f + 10.0f;
	const Vector3 target = terrainBounds.center;
	const Vector3 eye = target - direction * (largestExtent * 2.0f + margin);
	Vector3 up = std::abs(direction.y) > 0.98f ? Vector3::Forward : Vector3::Up;
	XMStoreFloat4x4(&lightView, XMMatrixLookAtLH(
		XMLoadFloat3(&eye), XMLoadFloat3(&target), XMLoadFloat3(&up)));

	const Vector3 minimum = terrainBounds.min - Vector3(margin, margin, margin);
	const Vector3 maximum = terrainBounds.max + Vector3(margin, margin, margin);
	const std::array<Vector3, 8> corners = {
		Vector3(minimum.x, minimum.y, minimum.z), Vector3(maximum.x, minimum.y, minimum.z),
		Vector3(minimum.x, maximum.y, minimum.z), Vector3(maximum.x, maximum.y, minimum.z),
		Vector3(minimum.x, minimum.y, maximum.z), Vector3(maximum.x, minimum.y, maximum.z),
		Vector3(minimum.x, maximum.y, maximum.z), Vector3(maximum.x, maximum.y, maximum.z)};

	Vector3 lightMinimum(FLT_MAX, FLT_MAX, FLT_MAX);
	Vector3 lightMaximum(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	for (const auto& corner : corners)
	{
		const Vector3 point = Vector3::Transform(corner, lightView);
		if (point.x < lightMinimum.x) lightMinimum.x = point.x;
		if (point.y < lightMinimum.y) lightMinimum.y = point.y;
		if (point.z < lightMinimum.z) lightMinimum.z = point.z;
		if (point.x > lightMaximum.x) lightMaximum.x = point.x;
		if (point.y > lightMaximum.y) lightMaximum.y = point.y;
		if (point.z > lightMaximum.z) lightMaximum.z = point.z;
	}

	const float width = lightMaximum.x - lightMinimum.x;
	const float height = lightMaximum.y - lightMinimum.y;
	const float texelX = width / static_cast<float>(resolution);
	const float texelY = height / static_cast<float>(resolution);
	float centerX = (lightMinimum.x + lightMaximum.x) * 0.5f;
	float centerY = (lightMinimum.y + lightMaximum.y) * 0.5f;
	if (texelX > 0.0f) centerX = std::round(centerX / texelX) * texelX;
	if (texelY > 0.0f) centerY = std::round(centerY / texelY) * texelY;
	const float nearPlane = (std::max)(0.1f, lightMinimum.z);
	const float farPlane = (std::max)(nearPlane + 1.0f, lightMaximum.z);
	XMStoreFloat4x4(&lightProj, XMMatrixOrthographicOffCenterLH(
		centerX - width * 0.5f, centerX + width * 0.5f,
		centerY - height * 0.5f, centerY + height * 0.5f, nearPlane, farPlane));
	shadowMatrix = lightView * lightProj * textureMatrix;
	lightCamera.position = eye;
	lightCamera.viewMatrix = lightView;
	lightCamera.projectionMatrix = lightProj;
	lightCamera.GetFrustum().Update(lightView, lightProj);
	return true;
}

void DepthMapShadow::Release()
{
	renderTarget.Release();
	lightView = Matrix::Identity;
	lightProj = Matrix::Identity;
	textureMatrix = Matrix::Identity;
	shadowMatrix = Matrix::Identity;
}
