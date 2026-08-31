#pragma once

template<class T>
class ConstantBuffer
{
private:
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> immediateContext;
	ComPtr<ID3D11Buffer> constantBuffer;

public:
	ConstantBuffer(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> immediateContext)
	{
		this->device = device;
		this->immediateContext = immediateContext;
	}
	~ConstantBuffer()
	{
		Release();
	}

public:
	ComPtr<ID3D11Buffer> GetConstantBuffer() { return constantBuffer; }

	bool Init()
	{
		Release();
		if (!device)
			return false;
		D3D11_BUFFER_DESC desc;
		ZeroMemory(&desc, sizeof(D3D11_BUFFER_DESC));
		desc.Usage = D3D11_USAGE_DYNAMIC;
		desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		desc.ByteWidth = sizeof(T);

		HRESULT hr = device->CreateBuffer(&desc, NULL, constantBuffer.ReleaseAndGetAddressOf());

		if(FAILED(hr))
		{
			Utils::ShowErrorMessage(hr);
			return false;
		}
		return true;
	}

	bool CopyData(const T& data)
	{
		if (!immediateContext || !constantBuffer)
			return false;
		D3D11_MAPPED_SUBRESOURCE mappedResource;
		ZeroMemory(&mappedResource, sizeof(D3D11_MAPPED_SUBRESOURCE));

		const HRESULT hr = immediateContext->Map(constantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource);
		if (FAILED(hr))
			return false;
		memcpy(mappedResource.pData, &data, sizeof(T));
		immediateContext->Unmap(constantBuffer.Get(), 0);
		return true;
	}

	void Release()
	{
		constantBuffer.Reset();
	}
};

