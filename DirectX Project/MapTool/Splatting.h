#pragma once

struct SplattingDesc
{
	std::wstring alphaTexPath = L"";

	std::wstring texture1Path = L"";
	std::wstring texture2Path = L"";
	std::wstring texture3Path = L"";
	std::wstring texture4Path = L"";

	int rowNum = 0;
	int colNum = 0;
};

class Splatting
{
private:
	std::shared_ptr<Shader> shader;

	std::shared_ptr<Texture> alphaTexture = nullptr;
	std::shared_ptr<Texture> texture1 = nullptr;
	std::shared_ptr<Texture> texture2 = nullptr;
	std::shared_ptr<Texture> texture3 = nullptr;
	std::shared_ptr<Texture> texture4 = nullptr;

	// Keep the previous generation alive until the frame that performed a layer
	// replacement has finished using the old SRVs.
	std::array<std::shared_ptr<Texture>, 4> retiredLayerTextures{};

	int rowNum = 0;
	int colNum = 0;
	std::array<std::string, 4> textureAssetIds{
		"TEX_Checkerboard", "TEX_Checkerboard", "TEX_Checkerboard", "TEX_Checkerboard"};
	std::vector<BYTE> splatRgba;

	float brushScale = 500.0f;
	int tillingTexNum = 0;

private:
	using LayerArray = std::array<std::shared_ptr<Texture>, 4>;
	void ClearTextureSRVs();
	bool BuildLayerTextures(const std::array<std::string, 4>& ids, LayerArray& replacements) const;
	bool BindLayerSRVs(const LayerArray& layers,
		const std::shared_ptr<Texture>& alpha) const;
	bool SetSRV();
	bool LoadLayerTextures();
	bool UploadAlpha();

public:
	~Splatting() { Release(); }
	bool TillingTexture(Vector3 centerPos, float brushSize, std::vector<PNCTVertex>& vertexList, std::vector<UINT>& updateIdxList);
	bool SetVertexByTexture(std::vector<PNCTVertex>& vertexList);
	void SaveAlphaTexture(std::wstring savePath);
	void ShowUI();

	bool Init(std::wstring filePath, int rowNum, int colNum, bool legacyBgraPreview = false);
	void Release();
	bool Init(int rowNum, int colNum, const std::array<std::string, 4>& textureIds,
		const std::vector<BYTE>& rgba);
	bool SetRgba(const std::vector<BYTE>& rgba);
	const std::vector<BYTE>& GetRgba() const { return splatRgba; }
	const std::array<std::string, 4>& GetTextureAssetIds() const { return textureAssetIds; }
	ID3D11ShaderResourceView* GetAlphaSrv() const
	{
		return alphaTexture ? alphaTexture->GetShaderResourceView().Get() : nullptr;
	}

	void Save(std::wstring filePath, std::wstring alphaTexturePath);
	bool Load(std::wstring filePath, bool legacyBgraPreview = false);
};

