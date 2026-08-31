#pragma once

class VertexBuffer;

struct InstancingData
{
	Matrix world;
};

#define MAX_MESH_INSTANCE 1000

class InstancingBuffer
{
private:
	UINT instanceID = 0;
	UINT maxCount = 0;
	std::shared_ptr<VertexBuffer> instanceBuffer;
	std::vector<InstancingData> instanceDatas;

public:


private:

public:
	InstancingBuffer();
	~InstancingBuffer();
	bool Init(UINT maxCount = MAX_MESH_INSTANCE);
	void Release();

	void ClearData();
	bool AddData(const InstancingData& data);
	bool PushData();

	UINT GetDataCount() { return static_cast<UINT>(instanceDatas.size()); }
	std::shared_ptr<VertexBuffer> GetInstanceBuffer() { return instanceBuffer; }
};

