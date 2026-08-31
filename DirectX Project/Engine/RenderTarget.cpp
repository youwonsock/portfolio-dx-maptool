#include "pch.h"
#include "RenderTarget.h"

#include <cmath>
#include <limits>

bool RenderTarget::Init(float width, float height)
{
	Release();
	if (!std::isfinite(width) || !std::isfinite(height) || width < 1.0f || height < 1.0f ||
		width > static_cast<float>((std::numeric_limits<UINT>::max)()) ||
		height > static_cast<float>((std::numeric_limits<UINT>::max)()) ||
		std::floor(width) != width || std::floor(height) != height || !Global::g_device)
		return false;
	HRESULT hr;
	const UINT targetWidth = static_cast<UINT>(width);
	const UINT targetHeight = static_cast<UINT>(height);

	Set(0, 0, static_cast<float>(targetWidth), static_cast<float>(targetHeight));

	D3D11_TEXTURE2D_DESC textureDesc;
	ZeroMemory(&textureDesc, sizeof(textureDesc));
	textureDesc.Width = targetWidth;
	textureDesc.Height = targetHeight;
	textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	textureDesc.MipLevels = 1;
	textureDesc.ArraySize = 1;
	textureDesc.SampleDesc.Count = 1; // multisampling setting
	textureDesc.SampleDesc.Quality = 0; // vendor-specific flag
	textureDesc.Usage = D3D11_USAGE_DEFAULT; // D3D11_USAGE_DEFAULT
	textureDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; // D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE
	textureDesc.CPUAccessFlags = 0; // D3D11_CPU_ACCESS_WRITE
	textureDesc.MiscFlags = 0;

	hr = Global::g_device->CreateTexture2D(&textureDesc, nullptr, texture.ReleaseAndGetAddressOf());
	if (FAILED(hr))
	{
		Release();
		return false;
	}

	hr = Global::g_device->CreateShaderResourceView(texture.Get(), nullptr, textureSRV.ReleaseAndGetAddressOf());
	if (FAILED(hr))
	{
		Release();
		return false;
	}

	hr = Global::g_device->CreateRenderTargetView(texture.Get(), nullptr, renderTargetView.GetAddressOf());
	if (FAILED(hr))
	{
		Release();
		return false;
	}

	hr = UpdateDepthStencilView(targetWidth, targetHeight);
	if (FAILED(hr))
	{
		Release();
		return false;
	}

	return true;
}

HRESULT RenderTarget::UpdateDepthStencilView(UINT width, UINT height)
{
	HRESULT hr;
	if (width == 0 || height == 0 || !Global::g_device)
		return E_INVALIDARG;
	depthStencilView.Reset();
	depthStencilviewSRV.Reset();

	viewport.SetWidth(width);
	viewport.SetHeight(height);

	ComPtr<ID3D11Texture2D> pDSTexture = nullptr;
	D3D11_TEXTURE2D_DESC depthStencilDesc;
	ZeroMemory(&depthStencilDesc, sizeof(depthStencilDesc));
	depthStencilDesc.Width = width;
	depthStencilDesc.Height = height;
	depthStencilDesc.MipLevels = 1;
	depthStencilDesc.ArraySize = 1;
	depthStencilDesc.Format = DXGI_FORMAT_R24G8_TYPELESS;
	depthStencilDesc.SampleDesc.Count = 1; // multisampling setting
	depthStencilDesc.SampleDesc.Quality = 0; // vendor-specific flag
	depthStencilDesc.Usage = D3D11_USAGE_DEFAULT; // D3D11_USAGE_DEFAULT
	depthStencilDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE; // D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE
	depthStencilDesc.CPUAccessFlags = 0; // D3D11_CPU_ACCESS_WRITE
	depthStencilDesc.MiscFlags = 0;

	hr = Global::g_device->CreateTexture2D(&depthStencilDesc, nullptr, pDSTexture.ReleaseAndGetAddressOf());
	if (FAILED(hr))
	{
		return hr;
	}

	D3D11_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc;
	D3D11_SHADER_RESOURCE_VIEW_DESC SRVDesc;

	ZeroMemory(&depthStencilViewDesc, sizeof(depthStencilViewDesc));
	ZeroMemory(&SRVDesc, sizeof(SRVDesc));

	depthStencilViewDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	depthStencilViewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
	hr = Global::g_device->CreateDepthStencilView(pDSTexture.Get(), &depthStencilViewDesc, depthStencilView.ReleaseAndGetAddressOf());
	if (FAILED(hr))
	{
		return hr;
	}

	SRVDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	SRVDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	SRVDesc.Texture2D.MipLevels = 1;
	hr = Global::g_device->CreateShaderResourceView(pDSTexture.Get(), &SRVDesc, depthStencilviewSRV.ReleaseAndGetAddressOf());
	if (FAILED(hr))
	{
		return hr;
	}

	return hr;
}

void RenderTarget::Set(float topLeftX, float topLeftY, float width, float height, float mindepth, float maxdepth)
{
	viewport.SetViewport(width, height, topLeftX, topLeftY, mindepth, maxdepth);

	projectionMat = Matrix::CreatePerspectiveOffCenter(topLeftX, topLeftX + width, topLeftY, topLeftY + height, 0.1f, 1000.0f);
}

bool RenderTarget::Begin()
{
	if (!Global::g_immediateContext || !renderTargetView || !depthStencilView)
		return false;
	// store old render target
	numViewports = 1;
	Global::g_immediateContext->RSGetViewports(&numViewports, oldViewport);
	Global::g_immediateContext->OMGetRenderTargets(1, oldRenderTarget.GetAddressOf(), oldDepthStencilviewSRV.GetAddressOf());

	// set render target
	ComPtr<ID3D11RenderTargetView> pRTV = nullptr;
	ComPtr<ID3D11DepthStencilView> pDSV = nullptr;
	Global::g_immediateContext->OMSetRenderTargets(1, pRTV.GetAddressOf(), pDSV.Get());

	ComPtr<ID3D11ShaderResourceView> ppSRVNULL[2] = { NULL, NULL };
	Global::g_immediateContext->PSSetShaderResources(3, 2, ppSRVNULL->GetAddressOf());


	float clearColor[4] = { 1, 1, 1, 1 };
	Global::g_immediateContext->ClearRenderTargetView(renderTargetView.Get(), clearColor);
	Global::g_immediateContext->ClearDepthStencilView(depthStencilView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

	Global::g_immediateContext->OMSetRenderTargets(1, renderTargetView.GetAddressOf(), depthStencilView.Get());

	viewport.RSSetViewport();
	return true;
}

void RenderTarget::Release()
{
	depthStencilView.Reset();
	depthStencilviewSRV.Reset();
	renderTargetView.Reset();
	texture.Reset();
	textureSRV.Reset();
	oldRenderTarget.Reset();
	oldDepthStencilviewSRV.Reset();
	numViewports = 0;
	projectionMat = Matrix::Identity;
}

void RenderTarget::End()
{
	if (!Global::g_immediateContext || numViewports == 0)
		return;
	ComPtr<ID3D11RenderTargetView> pRTV = nullptr;
	ComPtr<ID3D11DepthStencilView> pDSV = nullptr;
	Global::g_immediateContext->OMSetRenderTargets(1, pRTV.GetAddressOf(), pDSV.Get());

	ComPtr<ID3D11ShaderResourceView> ppSRVNULL[2] = { NULL, NULL };
	Global::g_immediateContext->PSSetShaderResources(3, 2, ppSRVNULL->GetAddressOf());

	Global::g_immediateContext->RSSetViewports(numViewports, oldViewport);
	Global::g_immediateContext->OMSetRenderTargets(1, oldRenderTarget.GetAddressOf(), oldDepthStencilviewSRV.Get());

	oldRenderTarget.Reset();
	oldDepthStencilviewSRV.Reset();
	numViewports = 0;
}

RenderTarget::RenderTarget()
{
	renderTargetView = nullptr;
	depthStencilView = nullptr;
	depthStencilviewSRV = nullptr;
	texture = nullptr;
	textureSRV = nullptr;
}

RenderTarget::~RenderTarget()
{
	Release();
}
