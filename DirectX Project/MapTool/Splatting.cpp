#include "pch.h"
#include "Splatting.h"

#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"

namespace
{
constexpr const char* CheckerboardAssetId = "TEX_Checkerboard";

std::filesystem::path ResolveTexture(const std::string& assetId)
{
	if (const auto path = dx::AssetLocator::Instance().Resolve(assetId))
		return *path;
	return dx::AssetLocator::Instance().Root() / std::filesystem::path(assetId);
}

ImVec2 SplattingFileDialogMaxSize()
{
	return ImVec2(
		static_cast<float>((std::max)(1, Global::g_windowWidth - 40)),
		static_cast<float>((std::max)(1, Global::g_windowHeight - 40)));
}

ImVec2 SplattingFileDialogMinSize()
{
	const ImVec2 maxSize = SplattingFileDialogMaxSize();
	return ImVec2((std::min)(820.0f, maxSize.x), (std::min)(520.0f, maxSize.y));
}
}

void Splatting::TillingTexture(Vector3 centerPos, float brushSize,
	std::vector<PNCTVertex>& vertexList, std::vector<UINT>& updateIdxList)
{
	if (brushSize <= 0.0f)
		return;
	const float deltaTime = static_cast<float>(TimeManager::GetInstance().GetDeltaTime());
	const Vector2 center(centerPos.x, centerPos.z);
	for (const UINT index : updateIdxList)
	{
		if (index >= vertexList.size())
			continue;
		float distance = (Vector2(vertexList[index].position.x,
			vertexList[index].position.z) - center).Length();
		const float amount = std::clamp(1.0f - distance / brushSize, 0.0f, 1.0f) * deltaTime * brushScale;
		auto& color = vertexList[index].color;
		switch (tillingTexNum)
		{
		case 0: color.x = std::clamp(color.x + amount, 0.0f, 255.0f); break;
		case 1: color.y = std::clamp(color.y + amount, 0.0f, 255.0f); break;
		case 2: color.z = std::clamp(color.z + amount, 0.0f, 255.0f); break;
		case 3: color.w = std::clamp(color.w + amount, 0.0f, 255.0f); break;
		case 4: color = Vector4::Zero; break;
		default: break;
		}
	}

	splatRgba.resize(vertexList.size() * 4u);
	for (size_t index = 0; index < vertexList.size(); ++index)
	{
		splatRgba[index * 4u + 0u] = static_cast<BYTE>(vertexList[index].color.x);
		splatRgba[index * 4u + 1u] = static_cast<BYTE>(vertexList[index].color.y);
		splatRgba[index * 4u + 2u] = static_cast<BYTE>(vertexList[index].color.z);
		splatRgba[index * 4u + 3u] = static_cast<BYTE>(vertexList[index].color.w);
	}
	UploadAlpha();
}

void Splatting::SetVertexByTexture(std::vector<PNCTVertex>& vertexList)
{
	if (splatRgba.size() != vertexList.size() * 4u)
		splatRgba.assign(vertexList.size() * 4u, 0u);
	for (size_t index = 0; index < vertexList.size(); ++index)
	{
		vertexList[index].color.x = splatRgba[index * 4u + 0u];
		vertexList[index].color.y = splatRgba[index * 4u + 1u];
		vertexList[index].color.z = splatRgba[index * 4u + 2u];
		vertexList[index].color.w = splatRgba[index * 4u + 3u];
	}
}

void Splatting::SaveAlphaTexture(std::wstring savePath)
{
	if (alphaTexture)
		alphaTexture->SaveTexture(savePath);
}

void Splatting::ShowUI()
{
	ImGui::SliderFloat("Splatting Scale", &brushScale, 500.0f, 5000.0f);
	ImGui::Dummy(ImVec2(0.0f, 10.0f));
	ImGui::Text("Tilling Texture Num");
	ImGui::RadioButton("1", &tillingTexNum, 0); ImGui::SameLine();
	ImGui::RadioButton("2", &tillingTexNum, 1); ImGui::SameLine();
	ImGui::RadioButton("3", &tillingTexNum, 2); ImGui::SameLine();
	ImGui::RadioButton("4", &tillingTexNum, 3); ImGui::SameLine();
	ImGui::RadioButton("Erase", &tillingTexNum, 4);
	ImGui::Dummy(ImVec2(0.0f, 10.0f));

	const std::array textures{texture1, texture2, texture3, texture4};
	for (size_t index = 0; index < textures.size(); ++index)
	{
		ImGui::Text("Texture%zu", index + 1u);
		if (index + 1u < textures.size()) ImGui::SameLine(static_cast<float>((index + 1u) * 90u));
	}
	for (size_t index = 0; index < textures.size(); ++index)
	{
		if (textures[index]) ImGui::Image(textures[index]->GetShaderResourceView().Get(), ImVec2(50, 50));
		if (index + 1u < textures.size()) ImGui::SameLine(static_cast<float>((index + 1u) * 90u));
	}

	if (ImGui::Button("Change selected layer texture..."))
	{
		const auto textureRoot = dx::AssetLocator::Instance().Root() / L"Textures";
		ImGuiFileDialog::Instance()->OpenDialog("SplatLayerFile", "Select layer texture",
			"Image files (*.png *.gif *.jpg *.jpeg *.dds){.png,.gif,.jpg,.jpeg,.dds}",
			textureRoot.string());
	}
	if (ImGuiFileDialog::Instance()->Display("SplatLayerFile", ImGuiWindowFlags_NoCollapse,
		SplattingFileDialogMinSize(), SplattingFileDialogMaxSize()))
	{
		if (ImGuiFileDialog::Instance()->IsOk() && tillingTexNum >= 0 && tillingTexNum < 4)
		{
			const std::filesystem::path selected(ImGuiFileDialog::Instance()->GetFilePathName());
			std::error_code error;
			auto relative = std::filesystem::relative(selected, dx::AssetLocator::Instance().Root(), error);
			textureAssetIds[tillingTexNum] = error ? selected.string() : relative.generic_string();
			LoadLayerTextures();
			SetSRV();
		}
		ImGuiFileDialog::Instance()->Close();
	}
}

bool Splatting::Init(int newRowNum, int newColNum,
	const std::array<std::string, 4>& textureIds, const std::vector<BYTE>& rgba)
{
	if (newRowNum <= 0 || newColNum <= 0 || newRowNum != newColNum ||
		rgba.size() != static_cast<size_t>(newRowNum) * newColNum * 4u)
		return false;
	shader = ResourceManager::GetInstance().Get<Shader>(L"MapToolShader");
	texture1 = std::make_shared<Texture>();
	texture2 = std::make_shared<Texture>();
	texture3 = std::make_shared<Texture>();
	texture4 = std::make_shared<Texture>();
	alphaTexture = std::make_shared<Texture>();
	rowNum = newRowNum;
	colNum = newColNum;
	textureAssetIds = textureIds;
	splatRgba = rgba;
	LoadLayerTextures();
	alphaTexture->CreateTexture(colNum, rowNum);
	UploadAlpha();
	SetSRV();
	return true;
}

void Splatting::Init(std::wstring filePath, int newRowNum, int newColNum)
{
	shader = ResourceManager::GetInstance().Get<Shader>(L"MapToolShader");
	texture1 = std::make_shared<Texture>();
	texture2 = std::make_shared<Texture>();
	texture3 = std::make_shared<Texture>();
	texture4 = std::make_shared<Texture>();
	alphaTexture = std::make_shared<Texture>();
	rowNum = newRowNum;
	colNum = newColNum;
	Load(filePath);
	SetSRV();
}

bool Splatting::SetRgba(const std::vector<BYTE>& rgba)
{
	if (rgba.size() != static_cast<size_t>(rowNum) * colNum * 4u)
		return false;
	splatRgba = rgba;
	UploadAlpha();
	return true;
}

void Splatting::Save(std::wstring filePath, std::wstring alphaTexturePath)
{
	dx::BinaryWriter writer(filePath);
	for (const auto& id : textureAssetIds)
		if (!writer.WriteString(id)) return;
	writer.WriteString(Utils::WStringToString(alphaTexturePath));
	writer.Flush();
	SaveAlphaTexture(alphaTexturePath);
}

void Splatting::Load(std::wstring filePath)
{
	std::string alphaPath;
	dx::BinaryReader reader(filePath, 8ull * 1024ull * 1024ull);
	bool descriptorLoaded = reader.IsOpen();
	if (descriptorLoaded)
	{
		for (auto& id : textureAssetIds)
			descriptorLoaded = descriptorLoaded && reader.ReadString(id, 32u * 1024u);
		descriptorLoaded = descriptorLoaded && reader.ReadString(alphaPath, 32u * 1024u);
	}
	if (!descriptorLoaded)
		textureAssetIds.fill(CheckerboardAssetId);

	LoadLayerTextures();
	if (!alphaPath.empty())
	{
		std::filesystem::path path(alphaPath);
		if (!path.is_absolute()) path = dx::AssetLocator::Instance().Root() / path;
		if (alphaTexture->Load(path.wstring()))
		{
			alphaTexture->GetTextureRGBAData(splatRgba);
			if (splatRgba.size() == static_cast<size_t>(rowNum) * colNum * 4u)
				return;
		}
	}
	alphaTexture->CreateTexture(colNum, rowNum);
	splatRgba.assign(static_cast<size_t>(rowNum) * colNum * 4u, 0u);
}

void Splatting::LoadLayerTextures()
{
	const std::array textures{texture1, texture2, texture3, texture4};
	const auto checkerboard = dx::AssetLocator::Instance().Resolve("TEX_Checkerboard");
	const auto fallback = checkerboard.value_or(
		dx::AssetLocator::Instance().Root() / L"Textures" / L"Default.png");
	for (size_t index = 0; index < textures.size(); ++index)
	{
		const auto path = ResolveTexture(textureAssetIds[index]);
		if (!textures[index]->Load(path.wstring()))
		{
			const std::wstring message = L"Missing splat asset [" +
				Utils::StringToWString(textureAssetIds[index]) + L"] at " + path.wstring() +
				L"; using checkerboard fallback\n";
			OutputDebugStringW(message.c_str());
			textureAssetIds[index] = CheckerboardAssetId;
			textures[index]->Load(fallback.wstring());
		}
	}
}

void Splatting::UploadAlpha()
{
	if (alphaTexture && splatRgba.size() == static_cast<size_t>(rowNum) * colNum * 4u)
		alphaTexture->UpdateTexture(splatRgba);
}

void Splatting::SetSRV()
{
	if (!shader)
		return;
	shader->GetSRV("MapAlphaTexture")->SetResource(alphaTexture ? alphaTexture->GetShaderResourceView().Get() : nullptr);
	shader->GetSRV("Texture1")->SetResource(texture1 ? texture1->GetShaderResourceView().Get() : nullptr);
	shader->GetSRV("Texture2")->SetResource(texture2 ? texture2->GetShaderResourceView().Get() : nullptr);
	shader->GetSRV("Texture3")->SetResource(texture3 ? texture3->GetShaderResourceView().Get() : nullptr);
	shader->GetSRV("Texture4")->SetResource(texture4 ? texture4->GetShaderResourceView().Get() : nullptr);
}
