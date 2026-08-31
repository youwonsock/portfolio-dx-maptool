#pragma once

class RawBuffer
{
private:
	void* inputData = nullptr;
	UINT inputByte = 0;
	UINT outputByte = 0;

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
	RawBuffer() = default;
	RawBuffer(void* inputData, UINT inputByte, UINT outputByte)
		: inputData(inputData), inputByte(inputByte), outputByte(outputByte) {}
	~RawBuffer();

	bool Init(void* inputData, UINT inputByte, UINT outputByte);
	void Release();
	bool CopyToInput(void* data);
	bool CopuFromOutput(void* data);

	ComPtr<ID3D11ShaderResourceView> GetInputSRV() const { return inputSRV; }
	ComPtr<ID3D11UnorderedAccessView> GetOutputUAV() const { return outputUAV; }
};
