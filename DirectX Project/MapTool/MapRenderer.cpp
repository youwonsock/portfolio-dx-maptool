#include "pch.h"
#include "MapRenderer.h"

#include "SpaceDivideTree.h"
#include "ObjectManager.h"
#include "Engine/ModelRenderer.h"
#include "DXCore/AssetLocator.h"

// map renderer의 skybox와 환경 매핑은 skybox 오브젝트로 이전 하고,
// shadow는 manager를 만들거나 ShadowRenderer를 만들어 이전하자.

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


	skyboxShader = ResourceManager::GetInstance().Load<Shader>(L"SkyboxShader", L"Shader/MapToolShader/SkyBox.fx");
	if (!skyboxShader)
	{
		Release();
		return false;
	}
	cubemapTexture = std::make_shared<Texture>();
	const auto cubemapPath = dx::AssetLocator::Instance().Resolve("ENV_FantasySky_01");
	if (!cubemapPath || !cubemapTexture->LoadCubemapTexture(cubemapPath->wstring()))
	{
		OutputDebugStringW(L"Missing or invalid cubemap asset [ENV_FantasySky_01]\n");
		Release();
		return false;
	}


	cubemapSRV = skyboxShader->GetSRV("CubeMapTexture");
	if (!cubemapSRV || FAILED(cubemapSRV->SetResource(cubemapTexture->GetShaderResourceView().Get())))
	{
		Release();
		return false;
	}

	box = ResourceManager::GetInstance().Get<Mesh>(L"Cube");

	// A sphere exposes a continuous range of reflection vectors, making the
	// cubemap contribution visually verifiable from a single editor view.
	mappingMesh = ResourceManager::GetInstance().Get<Mesh>(L"Sphere");
	if (!box || !mappingMesh)
	{
		Release();
		return false;
	}

	if (!depthMapShadow.Init(terrainBounds, lightDesc.direction))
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
	if (cubemapSRV)
		cubemapSRV->SetResource(nullptr);
	if (terrainShader)
		if (auto shadow = terrainShader->GetSRV("ShadowMap"))
			shadow->SetResource(nullptr);
	if (objectShader)
		if (auto shadow = objectShader->GetSRV("ShadowMap"))
			shadow->SetResource(nullptr);
	depthMapShadow.Release();
	cubemapSRV.Reset();
	cubemapTexture.reset();
	skyboxShader.reset();
	terrainShader.reset();
	objectShader.reset();
	box.reset();
	mappingMesh.reset();
}

void MapRenderer::Render()
{
	if (!environmentMappingEnabled || !mappingMesh || !skyboxShader || !cubemapTexture ||
		!Global::g_immediateContext || !mappingMesh->GetVertexBuffer() ||
		!mappingMesh->GetIndexBuffer() || !mappingMesh->GetVertexBuffer()->GetVertexBuffer() ||
		!mappingMesh->GetIndexBuffer()->GetIndexBuffer())
		return;

	// Reflective/refractive marker for the editor's environment-mapping preview.
	transformDesc.World = Matrix::CreateScale(Vector3(4.0f)) *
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

bool MapRenderer::BeginShadow(const Cube& terrainBounds)
{
	if (!terrainShader || !objectShader || !depthMapShadow.Update(terrainBounds, lightDesc.direction))
		return false;
	if (!depthMapShadow.renderTarget.Begin())
		return false;

	if (!terrainShader->PushGlobalData(depthMapShadow.lightView, depthMapShadow.lightProj) ||
		!objectShader->PushGlobalData(depthMapShadow.lightView, depthMapShadow.lightProj))
	{
		depthMapShadow.renderTarget.End();
		return false;
	}
	return true;
}

bool MapRenderer::EndShadow()
{
	const auto mainCamera = CameraManager::GetInstance().GetMainCamera();
	if (!terrainShader || !objectShader || !depthMapShadow.renderTarget.textureSRV || !mainCamera)
	{
		depthMapShadow.renderTarget.End();
		return false;
	}
	depthMapShadow.renderTarget.End();

	ShadowDesc desc;
	desc.shadowViewProjection = depthMapShadow.shadowMatrix;
	if (!terrainShader->PushShadowData(desc) || !objectShader->PushShadowData(desc))
		return false;

	if (auto shadow = terrainShader->GetSRV("ShadowMap");
		!shadow || FAILED(shadow->SetResource(depthMapShadow.renderTarget.textureSRV.Get())))
		return false;
	if (auto shadow = objectShader->GetSRV("ShadowMap");
		!shadow || FAILED(shadow->SetResource(depthMapShadow.renderTarget.textureSRV.Get())))
		return false;

	// set view, proj again (temp)
	view = mainCamera->viewMatrix;
	proj = mainCamera->projectionMatrix;

	return terrainShader->PushGlobalData(view, proj) && objectShader->PushGlobalData(view, proj);
}

Camera* MapRenderer::GetShadowCamera()
{
	return &depthMapShadow.lightCamera;
}

UINT MapRenderer::GetShadowResolution() const
{
	return depthMapShadow.resolution;
}

ID3D11ShaderResourceView* MapRenderer::GetShadowMapSrv() const
{
	return depthMapShadow.renderTarget.textureSRV.Get();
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
		double gt = TimeManager::GetInstance().GetGameTime();
		//lightDesc.direction = Vector3(cosf(gt), -1.0f, sinf(gt));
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
