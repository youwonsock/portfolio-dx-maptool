#include "pch.h"
#include "DepthMapShadow.h"

#include <cfloat>

DepthMapShadow::DepthMapShadow() = default;
DepthMapShadow::~DepthMapShadow() = default;

void DepthMapShadow::Init(const Cube& terrainBounds, const Vector3& lightDirection)
{
	const HRESULT result = renderTarget.Create(static_cast<float>(resolution), static_cast<float>(resolution));
	if (FAILED(result))
		Utils::ShowErrorMessage(result);
	textureMatrix = Matrix::Identity;
	textureMatrix._11 = 0.5f;
	textureMatrix._22 = -0.5f;
	textureMatrix._41 = 0.5f;
	textureMatrix._42 = 0.5f;
	Update(terrainBounds, lightDirection);
}

void DepthMapShadow::Update(const Cube& terrainBounds, const Vector3& requestedDirection)
{
	Vector3 direction = requestedDirection;
	if (direction.LengthSquared() < 1e-6f)
		direction = Vector3(1.0f, -1.0f, 1.0f);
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
}
