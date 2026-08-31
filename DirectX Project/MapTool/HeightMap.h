#pragma once

enum HeightMode
{
	Mode_Flat,
	Mode_Round
};

class HeightMap
{
private:
	UINT rowNum;
	UINT colNum;
	float importHeightScale = 1.0f;

	HeightMode mode = HeightMode::Mode_Round;
	float changeHeight = 10.0f;

	std::shared_ptr<Texture> heightMapTexture = nullptr;

public:
	void Release();
	std::vector<float> heightList;

private:
	// height maps must already use a power-of-two-plus-one grid
	bool CheckSquare(int n);

public:
	void ShowUI();
	void UpdateVertexHeight(std::vector<PNCTVertex>& vertexList, std::vector<UINT>& updateIdxList, Vector3 centerPos, float brushSize);
	void SaveHeightMap(std::wstring savePath);
	float GetHeightByRowCol(int row, int col);
	float GetHeightByIdx(UINT index);
	const std::vector<float>& GetWorldHeights() const { return heightList; }
	bool SetWorldHeights(UINT rowNum, UINT colNum, const std::vector<float>& worldHeights);

	bool Init(UINT& rowNum, UINT& colNum, float importHeightScale,
		const std::wstring& heightMapTexturePath,
		const std::vector<float>* embeddedWorldHeights = nullptr);
};

