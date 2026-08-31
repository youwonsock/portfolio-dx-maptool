#pragma once

class StructuredBuffer
{
private:
	void* inputData = nullptr;
	UINT inputStride = 0;
	UINT inputCount = 0;
	UINT outputStride = 0;
	UINT outputCount = 0;

	ComPtr<ID3D11Buffer> input;
	ComPtr<ID3D11ShaderResourceView> inputSRV;
	ComPtr<ID3D11Buffer> output;
	ComPtr<ID3D11UnorderedAccessView> outputUAV;
	ComPtr<ID3D11Buffer> result;

	bool InitInput();
	bool InitSRV();
	bool InitOutput();
	bool InitUAV();
	bool InitResult();

public:
	StructuredBuffer() = default;
	~StructuredBuffer();

	bool Init(void* inputData, UINT inputStride, UINT inputCount,
		UINT outputStride = 0, UINT outputCount = 0);
	void Release();
	bool CopyToInput(void* data);
	bool CopuFromOutput(void* data);

	ComPtr<ID3D11ShaderResourceView> GetInputSRV() const { return inputSRV; }
	ComPtr<ID3D11UnorderedAccessView> GetOutputUAV() const { return outputUAV; }
	UINT GetInputByteWidth() const { return inputStride * inputCount; }
	UINT GetOutputByteWidth() const { return outputStride * outputCount; }
};
