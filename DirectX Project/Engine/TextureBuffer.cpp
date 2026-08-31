#include "pch.h"
#include "TextureBuffer.h"

bool TextureBuffer::InitInput(ComPtr<ID3D11Texture2D> src)
{
	if (!src || !Global::g_device || !Global::g_immediateContext)
		return false;
	D3D11_TEXTURE2D_DESC sourceDesc{};
	src->GetDesc(&sourceDesc);
	width = sourceDesc.Width;
	height = sourceDesc.Height;
	arraySize = sourceDesc.ArraySize;
	format = sourceDesc.Format;
	if (width == 0 || height == 0 || arraySize == 0 || format == DXGI_FORMAT_UNKNOWN)
		return false;

	D3D11_TEXTURE2D_DESC desc = sourceDesc;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	desc.CPUAccessFlags = 0;
	desc.MiscFlags &= D3D11_RESOURCE_MISC_TEXTURECUBE;
	if (FAILED(Global::g_device->CreateTexture2D(&desc, nullptr, input.ReleaseAndGetAddressOf())))
		return false;
	Global::g_immediateContext->CopyResource(input.Get(), src.Get());
	return true;
}

bool TextureBuffer::InitSRV()
{
	if (!input)
		return false;
	D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
	desc.Format = format;
	if (arraySize > 1)
	{
		desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
		desc.Texture2DArray.ArraySize = arraySize;
		desc.Texture2DArray.MipLevels = 1;
	}
	else
	{
		desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		desc.Texture2D.MipLevels = 1;
	}
	return SUCCEEDED(Global::g_device->CreateShaderResourceView(input.Get(), &desc,
		srv.ReleaseAndGetAddressOf()));
}

bool TextureBuffer::InitOutput()
{
	if (!Global::g_device || width == 0 || height == 0 || arraySize == 0)
		return false;
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = width;
	desc.Height = height;
	desc.ArraySize = arraySize;
	desc.Format = format;
	desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	return SUCCEEDED(Global::g_device->CreateTexture2D(&desc, nullptr,
		output.ReleaseAndGetAddressOf()));
}

bool TextureBuffer::InitUAV()
{
	if (!output)
		return false;
	D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
	desc.Format = DXGI_FORMAT_UNKNOWN;
	if (arraySize > 1)
	{
		desc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
		desc.Texture2DArray.ArraySize = arraySize;
	}
	else
	{
		desc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
	}
	return SUCCEEDED(Global::g_device->CreateUnorderedAccessView(output.Get(), &desc,
		uav.ReleaseAndGetAddressOf()));
}

bool TextureBuffer::InitResult()
{
	if (!output)
		return false;
	D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
	desc.Format = format;
	if (arraySize > 1)
	{
		desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
		desc.Texture2DArray.ArraySize = arraySize;
		desc.Texture2DArray.MipLevels = 1;
	}
	else
	{
		desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		desc.Texture2D.MipLevels = 1;
	}
	return SUCCEEDED(Global::g_device->CreateShaderResourceView(output.Get(), &desc,
		outputSRV.ReleaseAndGetAddressOf()));
}

bool TextureBuffer::Init(ComPtr<ID3D11Texture2D> src)
{
	Release();
	if (!InitInput(src) || !InitSRV() || !InitOutput() || !InitUAV() || !InitResult())
	{
		Release();
		return false;
	}
	return true;
}

void TextureBuffer::Release()
{
	outputSRV.Reset();
	uav.Reset();
	output.Reset();
	srv.Reset();
	input.Reset();
	width = height = arraySize = 0;
	format = DXGI_FORMAT_UNKNOWN;
}

TextureBuffer::~TextureBuffer()
{
	Release();
}
