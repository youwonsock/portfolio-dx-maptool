#include "pch.h"
#include "MapRenderer.h"

#include "SpaceDivideTree.h"
#include "ObjectManager.h"
#include "Engine/ModelRenderer.h"
#include "DXCore/AssetLocator.h"

// map renderer의 skybox와 환경 매핑은 skybox 오브젝트로 이전 하고,
// shadow는 manager를 만들거나 ShadowRenderer를 만들어 이전하자.

void MapRenderer::Init(const Cube& terrainBounds)
{
	terrainShader = ResourceManager::GetInstance().Get<Shader>(L"MapToolShader");
	objectShader = ResourceManager::GetInstance().Get<Shader>(L"ObjectShader");

	transformDesc.World = Matrix::Identity;
	terrainShader->PushTransformData(transformDesc);

	lightDesc.ambient = Vector4(0.65f);
	lightDesc.diffuse = Vector4(0.95f);
	lightDesc.specular = Vector4(0.65f);
	lightDesc.emissive = Vector4(0.25f);
	lightDesc.direction = Vector3(0.5773503f, -0.5773503f, 0.5773503f);


	skyboxShader = ResourceManager::GetInstance().Load<Shader>(L"SkyboxShader", L"Shader/MapToolShader/SkyBox.fx");
	cubemapTexture = std::make_shared<Texture>();
	const auto cubemapPath = dx::AssetLocator::Instance().Resolve("ENV_FantasySky_01");
	if (!cubemapPath || !cubemapTexture->LoadCubemapTexture(cubemapPath->wstring()))
	{
		const std::wstring resolved = cubemapPath ? cubemapPath->wstring() : L"<unresolved>";
		const std::wstring message = L"Missing cubemap asset [ENV_FantasySky_01] at " + resolved +
			L"; using generated fallback cubemap\n";
		OutputDebugStringW(message.c_str());
		cubemapTexture->CreateCubemapTexture(4, 4);
	}


	cubemapSRV = skyboxShader->GetSRV("CubeMapTexture");
	HRESULT hr = cubemapSRV->SetResource(cubemapTexture->GetShaderResourceView().Get());

	box = ResourceManager::GetInstance().Get<Mesh>(L"Cube");

	// A sphere exposes a continuous range of reflection vectors, making the
	// cubemap contribution visually verifiable from a single editor view.
	mappingMesh = ResourceManager::GetInstance().Get<Mesh>(L"Sphere");

	depthMapShadow.Init(terrainBounds, lightDesc.direction);
	SetNormalMappingEnabled(normalMappingEnabled);
	SetShadowEnabled(shadowEnabled);
}

void MapRenderer::Render()
{
	if (!environmentMappingEnabled || !mappingMesh || !skyboxShader || !cubemapTexture)
		return;
	if (showcaseMode != PortfolioShowcaseMode::None &&
		showcaseMode != PortfolioShowcaseMode::NormalEnvironment)
		return;

	// A compact reflective/refractive marker keeps the original environment
	// mapping path live in the main pass and makes it part of smoke coverage.
	const bool materialShowcase = showcaseMode == PortfolioShowcaseMode::NormalEnvironment;
	const Vector3 scale = materialShowcase ? Vector3(3.5f) : Vector3(4.0f);
	const Vector3 position = materialShowcase
		? Vector3(15.0f, 18.0f, -8.0f) : Vector3(28.0f, 14.0f, -18.0f);
	const Matrix rotation = materialShowcase
		? Matrix::CreateRotationY(0.55f) * Matrix::CreateRotationX(-0.20f)
		: Matrix::Identity;
	transformDesc.World = Matrix::CreateScale(scale) * rotation * Matrix::CreateTranslation(position);
	skyboxShader->PushTransformData(transformDesc);

	UINT stride = mappingMesh->GetVertexBuffer()->GetStride();
	UINT offset = mappingMesh->GetVertexBuffer()->GetOffset();
	Global::g_immediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	Global::g_immediateContext->IASetVertexBuffers(0, 1,
		mappingMesh->GetVertexBuffer()->GetVertexBuffer().GetAddressOf(), &stride, &offset);
	Global::g_immediateContext->IASetIndexBuffer(
		mappingMesh->GetIndexBuffer()->GetIndexBuffer().Get(), DXGI_FORMAT_R32_UINT, 0);
	skyboxShader->DrawIndexed(0, 1, mappingMesh->GetIndexBuffer()->GetIndexCount());
}

void MapRenderer::BeginShadow(const Cube& terrainBounds)
{
	depthMapShadow.Update(terrainBounds, lightDesc.direction);
	depthMapShadow.renderTarget.Begin();

	terrainShader->PushGlobalData(depthMapShadow.lightView, depthMapShadow.lightProj);
	objectShader->PushGlobalData(depthMapShadow.lightView, depthMapShadow.lightProj);
}

void MapRenderer::EndShadow()
{
	depthMapShadow.renderTarget.End();

	ShadowDesc desc;
	desc.shadowViewProjection = depthMapShadow.shadowMatrix;
	terrainShader->PushShadowData(desc);
	objectShader->PushShadowData(desc);

	terrainShader->GetSRV("ShadowMap")->SetResource(depthMapShadow.renderTarget.textureSRV.Get());
	objectShader->GetSRV("ShadowMap")->SetResource(depthMapShadow.renderTarget.textureSRV.Get() );

	// set view, proj again (temp)
	view = CameraManager::GetInstance().GetMainCamera()->viewMatrix;
	proj = CameraManager::GetInstance().GetMainCamera()->projectionMatrix;

	terrainShader->PushGlobalData(view, proj);
	objectShader->PushGlobalData(view, proj);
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
		objectShader->GetScalar("EnableNormalMapping")->SetBool(enabled);
}

void MapRenderer::SetShadowEnabled(bool enabled)
{
	shadowEnabled = enabled;
	if (terrainShader)
		terrainShader->GetScalar("EnableDepthShadow")->SetBool(enabled);
	if (objectShader)
		objectShader->GetScalar("EnableDepthShadow")->SetBool(enabled);
}

void MapRenderer::Update()
{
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
}
