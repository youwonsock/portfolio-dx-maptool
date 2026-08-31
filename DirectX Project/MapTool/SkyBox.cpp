#include "pch.h"
#include "SkyBox.h"
#include "DXCore/AssetLocator.h"

SkyBox::SkyBox()
{
}

void SkyBox::Render()
{
	if (!shader || !texture || !skyMesh || !skyMesh->GetVertexBuffer() ||
		!skyMesh->GetIndexBuffer() || !skyMesh->GetVertexBuffer()->GetVertexBuffer() ||
		!skyMesh->GetIndexBuffer()->GetIndexBuffer() || !Global::g_immediateContext ||
		!CameraManager::GetInstance().GetMainCamera())
		return;
	Matrix view  = CameraManager::GetInstance().GetMainCamera()->viewMatrix;
	Matrix proj = CameraManager::GetInstance().GetMainCamera()->projectionMatrix;

	if (!shader->PushGlobalData(view, proj))
		return;

	TransformDesc transformDesc;
	transformDesc.World = Matrix::Identity;
	if (!shader->PushTransformData(transformDesc))
		return;

	UINT stride = skyMesh->GetVertexBuffer()->GetStride();
	UINT offset = skyMesh->GetVertexBuffer()->GetOffset();

	Global::g_immediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	Global::g_immediateContext->IASetVertexBuffers(0, 1, skyMesh->GetVertexBuffer()->GetVertexBuffer().GetAddressOf(), &stride, &offset);
	Global::g_immediateContext->IASetIndexBuffer(skyMesh->GetIndexBuffer()->GetIndexBuffer().Get(), DXGI_FORMAT_R32_UINT, 0);

	shader->DrawIndexed(0, 0, skyMesh->GetIndexBuffer()->GetIndexCount());

}

bool SkyBox::Init()
{
	Release();
	shader = ResourceManager::GetInstance().Load<Shader>(L"SkyboxShader", L"Shader/MapToolShader/SkyBox.fx");
	if (!shader)
		return false;
	texture = std::make_shared<Texture>();
	const auto cubemapPath = dx::AssetLocator::Instance().Resolve("ENV_FantasySky_01");
	if (!cubemapPath || !texture->LoadCubemapTexture(cubemapPath->wstring()))
	{
		Release();
		return false;
	}
	skyMesh = ResourceManager::GetInstance().Get<Mesh>(L"Cube");
	if (!skyMesh)
	{
		Release();
		return false;
	}

	ComPtr<ID3DX11EffectShaderResourceVariable> cubemapSRV = shader->GetSRV("CubeMapTexture");
	if (!cubemapSRV || FAILED(cubemapSRV->SetResource(texture->GetShaderResourceView().Get())))
	{
		Release();
		return false;
	}
	return true;
}

SkyBox::~SkyBox()
{
	Release();
}

void SkyBox::Release()
{
	if (shader)
	{
		if (auto srv = shader->GetSRV("CubeMapTexture"))
			srv->SetResource(nullptr);
	}
	texture.reset();
	skyMesh.reset();
	shader.reset();
}
