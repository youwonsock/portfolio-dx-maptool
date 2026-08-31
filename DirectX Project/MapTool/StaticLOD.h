#pragma once

class SectionNode;

struct LODData
{
	DWORD level = 0;
	std::vector<std::vector<UINT>>	indicesList;
	std::vector<std::shared_ptr<IndexBuffer>>	indexBufferList;
};

class StaticLOD
{
public:
	DWORD cellNum = 0;
	DWORD patchLodCount = 0;

	std::vector<std::shared_ptr<LODData>> lodDataList;
private:
	void GetLodSubIndex(std::shared_ptr<SectionNode> pNode);
	void GetLodType(std::shared_ptr<SectionNode> pNode);
	float GetExpansionRatio(Vector3 center);
	bool ComputeStaticLodIndex();

	//create index data, index buffer
	bool InitIndexBuffer(std::shared_ptr<LODData>& pNode);
	DWORD GetIndexCount(DWORD data, DWORD cellNum);
public:
	bool Init(DWORD width, DWORD numDepth);
	void Prepare(const std::vector<std::shared_ptr<SectionNode>>& nodes);
	std::shared_ptr<IndexBuffer> GetLodIndexBuffer(const std::shared_ptr<SectionNode>& pNode) const;

	void Release();
};

