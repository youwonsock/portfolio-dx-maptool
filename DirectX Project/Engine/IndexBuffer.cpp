#include "pch.h"
#include "IndexBuffer.h"

bool IndexBuffer::Init(const std::vector<UINT>& indices)
{
	Release();
	if (!Global::g_device || indices.empty())
		return false;
	stride = sizeof(UINT);
	if (indices.size() > (std::numeric_limits<UINT>::max)())
		return false;
	indexCount = static_cast<UINT>(indices.size());

	D3D11_BUFFER_DESC indexBufferDesc;
	ZeroMemory(&indexBufferDesc, sizeof(indexBufferDesc));

	indexBufferDesc.Usage = D3D11_USAGE_DEFAULT;
	indexBufferDesc.ByteWidth = sizeof(unsigned int) * indexCount;
	indexBufferDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
	indexBufferDesc.CPUAccessFlags = 0;

	D3D11_SUBRESOURCE_DATA indexData;
	ZeroMemory(&indexData, sizeof(indexData));
	indexData.pSysMem = indices.data();

	HRESULT hr = Global::g_device->CreateBuffer(&indexBufferDesc, &indexData, indexBuffer.ReleaseAndGetAddressOf());
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}
	return true;
}

void IndexBuffer::PushData()
{
	if (!Global::g_immediateContext || !indexBuffer)
		return;
	Global::g_immediateContext->IASetIndexBuffer(indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
}

IndexBuffer::IndexBuffer()
{
}

IndexBuffer::~IndexBuffer()
{
	Release();
}

void IndexBuffer::Release()
{
	indexBuffer.Reset();
	stride = 0;
	offset = 0;
	indexCount = 0;
}
