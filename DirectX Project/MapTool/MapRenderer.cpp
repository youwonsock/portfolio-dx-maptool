#include "pch.h"
#include "MapRenderer.h"

#include "DXCore/AssetLocator.h"

#include <cfloat>

bool MapRenderer::InitShadow(const Cube& terrainBounds, const Vector3& lightDirection)
{
	ReleaseShadow();
	if (!shadowRenderTarget.Init(static_cast<float>(shadowResolution),
		static_cast<float>(shadowResolution)))
		return false;

	textureMatrix = Matrix::Identity;
	textureMatrix._11 = 0.5f;
	textureMatrix._22 = -0.5f;
	textureMatrix._41 = 0.5f;
	textureMatrix._42 = 0.5f;
	if (!UpdateShadow(terrainBounds, lightDirection))
	{
		ReleaseShadow();
		return false;
	}
	return true;
}

bool MapRenderer::UpdateShadow(const Cube& terrainBounds, const Vector3& requestedDirection)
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
	const Vector3 up = std::abs(direction.y) > 0.98f ? Vector3::Forward : Vector3::Up;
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
	const float texelX = width / static_cast<float>(shadowResolution);
	const float texelY = height / static_cast<float>(shadowResolution);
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
	shadowCamera.position = eye;
	shadowCamera.viewMatrix = lightView;
	shadowCamera.projectionMatrix = lightProj;
	shadowCamera.GetFrustum().Update(lightView, lightProj);
	return true;
}

void MapRenderer::ReleaseShadow()
{
	shadowRenderTarget.Release();
	lightView = Matrix::Identity;
	lightProj = Matrix::Identity;
	textureMatrix = Matrix::Identity;
	shadowMatrix = Matrix::Identity;
}

bool MapRenderer::InitSkybox()
{
	ReleaseSkybox();

	skyboxShader = ResourceManager::GetInstance().Load<Shader>(
		L"SkyboxShader", L"Shader/MapToolShader/SkyBox.fx");
	if (!skyboxShader)
		return false;

	cubemapTexture = std::make_shared<Texture>();
	const auto cubemapPath = dx::AssetLocator::Instance().Resolve("ENV_FantasySky_01");
	if (!cubemapPath || !cubemapTexture->LoadCubemapTexture(cubemapPath->wstring()))
	{
		OutputDebugStringW(L"Missing or invalid cubemap asset [ENV_FantasySky_01]\n");
		ReleaseSkybox();
		return false;
	}

	cubemapSRV = skyboxShader->GetSRV("CubeMapTexture");
	if (!cubemapSRV ||
		FAILED(cubemapSRV->SetResource(cubemapTexture->GetShaderResourceView().Get())))
	{
		ReleaseSkybox();
		return false;
	}

	box = ResourceManager::GetInstance().Get<Mesh>(L"Cube");
	mappingMesh = ResourceManager::GetInstance().Get<Mesh>(L"Sphere");
	if (!box || !mappingMesh)
	{
		ReleaseSkybox();
		return false;
	}

	return true;
}

void MapRenderer::ReleaseSkybox()
{
	if (cubemapSRV)
		cubemapSRV->SetResource(nullptr);
	cubemapSRV.Reset();
	cubemapTexture.reset();
	skyboxShader.reset();
	box.reset();
	mappingMesh.reset();
}

bool MapRenderer::Init(const Cube& terrainBounds)
{
	Release();
	terrainShader = ResourceManager::GetInstance().Get<Shader>(L"MapToolShader");
	objectShader = ResourceManager::GetInstance().Get<Shader>(L"ObjectShader");
	if (!terrainShader || !objectShader)
	{
		Release();
		return false;
	}

	transformDesc.World = Matrix::Identity;
	if (!terrainShader->PushTransformData(transformDesc))
	{
		Release();
		return false;
	}

	lightDesc.ambient = Vector4(0.65f);
	lightDesc.diffuse = Vector4(0.95f);
	lightDesc.specular = Vector4(0.65f);
	lightDesc.emissive = Vector4(0.25f);
	lightDesc.direction = Vector3(0.5773503f, -0.5773503f, 0.5773503f);


	if (!InitSkybox())
	{
		Release();
		return false;
	}

	if (!InitShadow(terrainBounds, lightDesc.direction))
	{
		Release();
		return false;
	}
	SetNormalMappingEnabled(normalMappingEnabled);
	SetShadowEnabled(shadowEnabled);
	return true;
}

void MapRenderer::Release()
{
	if (terrainShader)
		if (auto diffuse = terrainShader->GetSRV("DiffuseMap"))
			diffuse->SetResource(nullptr);
	if (terrainShader)
		if (auto shadow = terrainShader->GetSRV("ShadowMap"))
			shadow->SetResource(nullptr);
	if (objectShader)
		if (auto shadow = objectShader->GetSRV("ShadowMap"))
			shadow->SetResource(nullptr);
	ReleaseShadow();
	ReleaseSkybox();
	terrainShader.reset();
	objectShader.reset();
	environmentProbeVisible = true;
	environmentProbeScale = 4.0f;
}

void MapRenderer::RenderEnvironmentProbe()
{
	if (!environmentMappingEnabled || !environmentProbeVisible || !mappingMesh || !skyboxShader || !cubemapTexture ||
		!Global::g_immediateContext || !mappingMesh->GetVertexBuffer() ||
		!mappingMesh->GetIndexBuffer() || !mappingMesh->GetVertexBuffer()->GetVertexBuffer() ||
		!mappingMesh->GetIndexBuffer()->GetIndexBuffer())
		return;

	// Reflective/refractive marker for the editor's environment-mapping preview.
	transformDesc.World = Matrix::CreateScale(Vector3(environmentProbeScale)) *
		Matrix::CreateTranslation(Vector3(28.0f, 14.0f, -18.0f));
	if (!skyboxShader->PushTransformData(transformDesc))
		return;
	UINT stride = mappingMesh->GetVertexBuffer()->GetStride();
	UINT offset = mappingMesh->GetVertexBuffer()->GetOffset();
	Global::g_immediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	Global::g_immediateContext->IASetVertexBuffers(0, 1,
		mappingMesh->GetVertexBuffer()->GetVertexBuffer().GetAddressOf(), &stride, &offset);
	Global::g_immediateContext->IASetIndexBuffer(
		mappingMesh->GetIndexBuffer()->GetIndexBuffer().Get(), DXGI_FORMAT_R32_UINT, 0);
	skyboxShader->DrawIndexed(0, 1, mappingMesh->GetIndexBuffer()->GetIndexCount());
}

void MapRenderer::RenderSkybox()
{
	if (!skyboxShader || !cubemapTexture || !box || !Global::g_immediateContext ||
		!box->GetVertexBuffer() || !box->GetIndexBuffer() ||
		!box->GetVertexBuffer()->GetVertexBuffer() ||
		!box->GetIndexBuffer()->GetIndexBuffer())
		return;

	const auto mainCamera = CameraManager::GetInstance().GetMainCamera();
	if (!mainCamera || !skyboxShader->PushGlobalData(mainCamera->viewMatrix, mainCamera->projectionMatrix))
		return;

	TransformDesc skyboxTransform;
	skyboxTransform.World = Matrix::Identity;
	if (!skyboxShader->PushTransformData(skyboxTransform))
		return;

	UINT stride = box->GetVertexBuffer()->GetStride();
	UINT offset = box->GetVertexBuffer()->GetOffset();
	Global::g_immediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	Global::g_immediateContext->IASetVertexBuffers(
		0, 1, box->GetVertexBuffer()->GetVertexBuffer().GetAddressOf(), &stride, &offset);
	Global::g_immediateContext->IASetIndexBuffer(
		box->GetIndexBuffer()->GetIndexBuffer().Get(), DXGI_FORMAT_R32_UINT, 0);
	skyboxShader->DrawIndexed(0, 0, box->GetIndexBuffer()->GetIndexCount());
}

void MapRenderer::Render()
{
	RenderEnvironmentProbe();
	RenderSkybox();
}

bool MapRenderer::BeginShadow(const Cube& terrainBounds)
{
	if (!terrainShader || !objectShader || !UpdateShadow(terrainBounds, lightDesc.direction))
		return false;
	if (!shadowRenderTarget.Begin())
		return false;

	if (!terrainShader->PushGlobalData(lightView, lightProj) ||
		!objectShader->PushGlobalData(lightView, lightProj))
	{
		shadowRenderTarget.End();
		return false;
	}
	return true;
}

bool MapRenderer::EndShadow()
{
	const auto mainCamera = CameraManager::GetInstance().GetMainCamera();
	if (!terrainShader || !objectShader || !shadowRenderTarget.textureSRV || !mainCamera)
	{
		shadowRenderTarget.End();
		return false;
	}
	shadowRenderTarget.End();

	ShadowDesc desc;
	desc.shadowViewProjection = shadowMatrix;
	if (!terrainShader->PushShadowData(desc) || !objectShader->PushShadowData(desc))
		return false;

	if (auto shadow = terrainShader->GetSRV("ShadowMap");
		!shadow || FAILED(shadow->SetResource(shadowRenderTarget.textureSRV.Get())))
		return false;
	if (auto shadow = objectShader->GetSRV("ShadowMap");
		!shadow || FAILED(shadow->SetResource(shadowRenderTarget.textureSRV.Get())))
		return false;

	view = mainCamera->viewMatrix;
	proj = mainCamera->projectionMatrix;

	return terrainShader->PushGlobalData(view, proj) && objectShader->PushGlobalData(view, proj);
}

Camera* MapRenderer::GetShadowCamera()
{
	return &shadowCamera;
}

UINT MapRenderer::GetShadowResolution() const
{
	return shadowResolution;
}

ID3D11ShaderResourceView* MapRenderer::GetShadowMapSrv() const
{
	return shadowRenderTarget.textureSRV.Get();
}

void MapRenderer::SetNormalMappingEnabled(bool enabled)
{
	normalMappingEnabled = enabled;
	if (objectShader)
		if (auto value = objectShader->GetScalar("EnableNormalMapping"))
			value->SetBool(enabled);
}

void MapRenderer::SetShadowEnabled(bool enabled)
{
	shadowEnabled = enabled;
	if (terrainShader)
		if (auto value = terrainShader->GetScalar("EnableDepthShadow"))
			value->SetBool(enabled);
	if (objectShader)
		if (auto value = objectShader->GetScalar("EnableDepthShadow"))
			value->SetBool(enabled);
}

void MapRenderer::Update()
{
	if (!terrainShader || !objectShader || !skyboxShader || !CameraManager::GetInstance().GetMainCamera())
		return;
	view = CameraManager::GetInstance().GetMainCamera()->viewMatrix;
	proj = CameraManager::GetInstance().GetMainCamera()->projectionMatrix;

	terrainShader->PushGlobalData(view, proj);
	objectShader->PushGlobalData(view, proj);
	
	skyboxShader->PushGlobalData(view, proj);
	
	transformDesc.World = Matrix::Identity;
	skyboxShader->PushTransformData(transformDesc);

	// set global light
	{
		lightDesc.direction = Vector3(0.5773503f, -0.5773503f, 0.5773503f);

		objectShader->PushLightData(lightDesc);
		terrainShader->PushLightData(lightDesc);
	}
}

MapRenderer::MapRenderer()
{
}

MapRenderer::~MapRenderer()
{
	Release();
}
