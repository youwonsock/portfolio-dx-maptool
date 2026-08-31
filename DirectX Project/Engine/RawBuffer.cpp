#include "pch.h"
#include "RawBuffer.h"

bool RawBuffer::InitInput()
{
	if (!Global::g_device || inputByte == 0 || inputByte % 4u != 0)
		return false;
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = inputByte;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	D3D11_SUBRESOURCE_DATA subResource{};
	subResource.pSysMem = inputData;
	return SUCCEEDED(Global::g_device->CreateBuffer(&desc,
		inputData ? &subResource : nullptr, input.ReleaseAndGetAddressOf()));
}

bool RawBuffer::InitSRV()
{
	if (!input || inputByte == 0)
		return false;
	D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
	desc.Format = DXGI_FORMAT_R32_TYPELESS;
	desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	desc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
	desc.BufferEx.NumElements = inputByte / 4u;
	return SUCCEEDED(Global::g_device->CreateShaderResourceView(input.Get(), &desc,
		inputSRV.ReleaseAndGetAddressOf()));
}

bool RawBuffer::InitOutput()
{
	if (!Global::g_device || outputByte == 0 || outputByte % 4u != 0)
		return false;
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = outputByte;
	desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
	return SUCCEEDED(Global::g_device->CreateBuffer(&desc, nullptr,
		output.ReleaseAndGetAddressOf()));
}

bool RawBuffer::InitUAV()
{
	if (!output)
		return false;
	D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
	desc.Format = DXGI_FORMAT_R32_TYPELESS;
	desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	desc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
	desc.Buffer.NumElements = outputByte / 4u;
	return SUCCEEDED(Global::g_device->CreateUnorderedAccessView(output.Get(), &desc,
		outputUAV.ReleaseAndGetAddressOf()));
}

bool RawBuffer::InitResult()
{
	if (!Global::g_device || outputByte == 0)
		return false;
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = outputByte;
	desc.Usage = D3D11_USAGE_STAGING;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	return SUCCEEDED(Global::g_device->CreateBuffer(&desc, nullptr,
		result.ReleaseAndGetAddressOf()));
}

bool RawBuffer::Init(void* newInputData, UINT newInputByte, UINT newOutputByte)
{
	Release();
	inputData = newInputData;
	inputByte = newInputByte;
	outputByte = newOutputByte;
	if (!InitInput() || !InitSRV() || !InitOutput() || !InitUAV() || !InitResult())
	{
		Release();
		return false;
	}
	return true;
}

void RawBuffer::Release()
{
	result.Reset();
	outputUAV.Reset();
	output.Reset();
	inputSRV.Reset();
	input.Reset();
	inputData = nullptr;
	inputByte = outputByte = 0;
}

bool RawBuffer::CopyToInput(void* data)
{
	if (!data || !input || !Global::g_immediateContext)
		return false;
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(Global::g_immediateContext->Map(input.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return false;
	std::memcpy(mapped.pData, data, inputByte);
	Global::g_immediateContext->Unmap(input.Get(), 0);
	return true;
}

bool RawBuffer::CopuFromOutput(void* data)
{
	if (!data || !result || !output || !Global::g_immediateContext)
		return false;
	Global::g_immediateContext->CopyResource(result.Get(), output.Get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(Global::g_immediateContext->Map(result.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	std::memcpy(data, mapped.pData, outputByte);
	Global::g_immediateContext->Unmap(result.Get(), 0);
	return true;
}

RawBuffer::~RawBuffer()
{
	Release();
}
