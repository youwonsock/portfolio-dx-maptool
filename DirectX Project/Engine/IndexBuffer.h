#pragma once

class IndexBuffer
{
private:
	ComPtr<ID3D11Buffer> indexBuffer;

	UINT stride = 0;
	UINT offset = 0;
	UINT indexCount = 0;
public:
	ComPtr<ID3D11Buffer> GetIndexBuffer() { return indexBuffer; }
	UINT GetStride() { return stride; }
	UINT GetOffset() { return offset; }
	UINT GetIndexCount() { return indexCount; }

public:
	bool Init(const std::vector<UINT>& indices);
	void Release();
	void PushData();

	IndexBuffer();
	~IndexBuffer();
};

