#include "pch.h"
#include "InstancingBuffer.h"

#include "VertexBuffer.h"

InstancingBuffer::InstancingBuffer()
{
}

InstancingBuffer::~InstancingBuffer()
{
	Release();
}

bool InstancingBuffer::Init(UINT maxCount)
{
	Release();
	if (maxCount == 0)
		return false;
	this->maxCount = maxCount;
	instanceBuffer = std::make_shared<VertexBuffer>();

	std::vector<InstancingData> temp(maxCount);
	if (!instanceBuffer->Init(temp, 1, true))
	{
		Release();
		return false;
	}
	return true;
}

void InstancingBuffer::Release()
{
	if (instanceBuffer)
		instanceBuffer->Release();
	instanceBuffer.reset();
	instanceDatas.clear();
	instanceID = 0;
	maxCount = 0;
}

void InstancingBuffer::ClearData()
{
	instanceDatas.clear();
}

bool InstancingBuffer::AddData(const InstancingData& data)
{
	if (instanceDatas.size() >= maxCount)
		return false;
	instanceDatas.push_back(data);
	return true;
}

bool InstancingBuffer::PushData()
{
	const UINT dataCount = GetDataCount();
	if (dataCount == 0 || dataCount > maxCount || !instanceBuffer || !Global::g_immediateContext)
		return false;

	D3D11_MAPPED_SUBRESOURCE subResource;

	const HRESULT hr = Global::g_immediateContext->Map(instanceBuffer->GetVertexBuffer().Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &subResource);
	if (FAILED(hr))
		return false;
	{
		memcpy(subResource.pData, instanceDatas.data(), sizeof(InstancingData) * dataCount);
	}
	Global::g_immediateContext->Unmap(instanceBuffer->GetVertexBuffer().Get(), 0);

	instanceBuffer->PushData();
	return true;
}
