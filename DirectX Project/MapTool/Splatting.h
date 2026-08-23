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

	// ImGui's draw list can still reference the old preview SRVs for the current
	// frame, so keep the previous generation alive across a layer change.
	std::array<std::shared_ptr<Texture>, 4> retiredLayerTextures{};

	int rowNum = 0;
	int colNum = 0;
	std::array<std::string, 4> textureAssetIds{
		"TEX_Checkerboard", "TEX_Checkerboard", "TEX_Checkerboard", "TEX_Checkerboard"};
	std::vector<BYTE> splatRgba;

	float brushScale = 500.0f;
	int tillingTexNum = 0;

private:
	void ClearTextureSRVs();
	void SetSRV();
	void LoadLayerTextures();
	void UploadAlpha();

public:
	void TillingTexture(Vector3 centerPos, float brushSize, std::vector<PNCTVertex>& vertexList, std::vector<UINT>& updateIdxList);
	void SetVertexByTexture(std::vector<PNCTVertex>& vertexList);
	void SaveAlphaTexture(std::wstring savePath);
	void ShowUI();

	void Init(std::wstring filePath, int rowNum, int colNum, bool legacyBgraPreview = false);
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
	void Load(std::wstring filePath, bool legacyBgraPreview = false);
};

