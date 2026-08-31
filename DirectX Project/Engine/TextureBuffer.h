#pragma once

class TextureBuffer
{
private:
	ComPtr<ID3D11Texture2D> input;
	ComPtr<ID3D11ShaderResourceView> srv;
	ComPtr<ID3D11Texture2D> output;
	ComPtr<ID3D11UnorderedAccessView> uav;

	UINT width = 0;
	UINT height = 0;
	UINT arraySize = 0;
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	ComPtr<ID3D11ShaderResourceView> outputSRV;

	bool InitInput(ComPtr<ID3D11Texture2D> src);
	bool InitSRV();
	bool InitOutput();
	bool InitUAV();
	bool InitResult();

public:
	TextureBuffer() = default;
	~TextureBuffer();

	bool Init(ComPtr<ID3D11Texture2D> src);
	void Release();

	UINT GetWidth() const { return width; }
	UINT GetHeight() const { return height; }
	UINT GetArraySize() const { return arraySize; }
	ComPtr<ID3D11ShaderResourceView> GetShaderResourceView() const { return srv; }
	ComPtr<ID3D11UnorderedAccessView> GetUnorderedAccessView() const { return uav; }
	ComPtr<ID3D11ShaderResourceView> GetOutputSRV() const { return outputSRV; }
	ComPtr<ID3D11Texture2D> GetOutput() const { return output; }
};
