#include "pch.h"
#include "StructuredBuffer.h"

bool StructuredBuffer::InitInput()
{
	if (!Global::g_device || inputStride == 0 || inputCount == 0 ||
		inputStride > (std::numeric_limits<UINT>::max)() / inputCount)
		return false;
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = GetInputByteWidth();
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	desc.StructureByteStride = inputStride;
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	D3D11_SUBRESOURCE_DATA data{};
	data.pSysMem = inputData;
	return SUCCEEDED(Global::g_device->CreateBuffer(&desc,
		inputData ? &data : nullptr, input.ReleaseAndGetAddressOf()));
}

bool StructuredBuffer::InitSRV()
{
	if (!input)
		return false;
	D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
	desc.BufferEx.NumElements = inputCount;
	return SUCCEEDED(Global::g_device->CreateShaderResourceView(input.Get(), &desc,
		inputSRV.ReleaseAndGetAddressOf()));
}

bool StructuredBuffer::InitOutput()
{
	if (!Global::g_device || outputStride == 0 || outputCount == 0 ||
		outputStride > (std::numeric_limits<UINT>::max)() / outputCount)
		return false;
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = GetOutputByteWidth();
	desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
	desc.StructureByteStride = outputStride;
	return SUCCEEDED(Global::g_device->CreateBuffer(&desc, nullptr,
		output.ReleaseAndGetAddressOf()));
}

bool StructuredBuffer::InitUAV()
{
	if (!output)
		return false;
	D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
	desc.Buffer.NumElements = outputCount;
	return SUCCEEDED(Global::g_device->CreateUnorderedAccessView(output.Get(), &desc,
		outputUAV.ReleaseAndGetAddressOf()));
}

bool StructuredBuffer::InitResult()
{
	if (!Global::g_device || !output)
		return false;
	D3D11_BUFFER_DESC desc{};
	desc.ByteWidth = GetOutputByteWidth();
	desc.Usage = D3D11_USAGE_STAGING;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	return SUCCEEDED(Global::g_device->CreateBuffer(&desc, nullptr,
		result.ReleaseAndGetAddressOf()));
}

bool StructuredBuffer::Init(void* newInputData, UINT newInputStride, UINT newInputCount,
	UINT newOutputStride, UINT newOutputCount)
{
	Release();
	inputData = newInputData;
	inputStride = newInputStride;
	inputCount = newInputCount;
	outputStride = newOutputStride ? newOutputStride : newInputStride;
	outputCount = newOutputCount ? newOutputCount : newInputCount;
	if (!InitInput() || !InitSRV() || !InitOutput() || !InitUAV() || !InitResult())
	{
		Release();
		return false;
	}
	return true;
}

void StructuredBuffer::Release()
{
	result.Reset();
	outputUAV.Reset();
	output.Reset();
	inputSRV.Reset();
	input.Reset();
	inputData = nullptr;
	inputStride = inputCount = outputStride = outputCount = 0;
}

bool StructuredBuffer::CopyToInput(void* data)
{
	if (!data || !input || !Global::g_immediateContext)
		return false;
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(Global::g_immediateContext->Map(input.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return false;
	std::memcpy(mapped.pData, data, GetInputByteWidth());
	Global::g_immediateContext->Unmap(input.Get(), 0);
	return true;
}

bool StructuredBuffer::CopuFromOutput(void* data)
{
	if (!data || !result || !output || !Global::g_immediateContext)
		return false;
	Global::g_immediateContext->CopyResource(result.Get(), output.Get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(Global::g_immediateContext->Map(result.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
		return false;
	std::memcpy(data, mapped.pData, GetOutputByteWidth());
	Global::g_immediateContext->Unmap(result.Get(), 0);
	return true;
}

StructuredBuffer::~StructuredBuffer()
{
	Release();
}
