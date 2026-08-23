#include "pch.h"
#include "Splatting.h"

#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"

namespace
{
constexpr const char* CheckerboardAssetId = "TEX_Checkerboard";
constexpr int SplatLayerCount = 4;
constexpr int EraseSelection = SplatLayerCount;
constexpr std::array<const char*, SplatLayerCount> SplatChannelLabels{"R", "G", "B", "A"};
constexpr std::array<size_t, SplatLayerCount> SplatChannelOffsets{0u, 1u, 2u, 3u};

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
		if (tillingTexNum >= 0 && tillingTexNum < SplatLayerCount)
		{
			std::array<float*, SplatLayerCount> channels{
				&color.x, &color.y, &color.z, &color.w};
			float& channel = *channels[static_cast<size_t>(tillingTexNum)];
			channel = std::clamp(channel + amount, 0.0f, 255.0f);
		}
		else if (tillingTexNum == EraseSelection)
		{
			color = Vector4::Zero;
		}
	}

	splatRgba.resize(vertexList.size() * 4u);
	for (size_t index = 0; index < vertexList.size(); ++index)
	{
		const std::array<float, SplatLayerCount> channels{
			vertexList[index].color.x, vertexList[index].color.y,
			vertexList[index].color.z, vertexList[index].color.w};
		for (size_t channel = 0; channel < SplatLayerCount; ++channel)
			splatRgba[index * 4u + SplatChannelOffsets[channel]] =
				static_cast<BYTE>(channels[channel]);
	}
	UploadAlpha();
}

void Splatting::SetVertexByTexture(std::vector<PNCTVertex>& vertexList)
{
	if (splatRgba.size() != vertexList.size() * 4u)
		splatRgba.assign(vertexList.size() * 4u, 0u);
	for (size_t index = 0; index < vertexList.size(); ++index)
	{
		const std::array<BYTE, SplatLayerCount> channels{
			splatRgba[index * 4u + SplatChannelOffsets[0u]],
			splatRgba[index * 4u + SplatChannelOffsets[1u]],
			splatRgba[index * 4u + SplatChannelOffsets[2u]],
			splatRgba[index * 4u + SplatChannelOffsets[3u]]};
		vertexList[index].color.x = channels[0u];
		vertexList[index].color.y = channels[1u];
		vertexList[index].color.z = channels[2u];
		vertexList[index].color.w = channels[3u];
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
	for (int index = 0; index < SplatLayerCount; ++index)
	{
		const std::string label = std::to_string(index + 1) + " (" + SplatChannelLabels[index] + ")";
		ImGui::RadioButton(label.c_str(), &tillingTexNum, index);
		ImGui::SameLine();
	}
	ImGui::RadioButton("Erase", &tillingTexNum, EraseSelection);
	ImGui::Dummy(ImVec2(0.0f, 10.0f));

	const std::array textures{texture1, texture2, texture3, texture4};
	if (ImGui::BeginTable("SplattingLayerPreview", SplatLayerCount,
		ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings))
	{
		for (size_t index = 0; index < textures.size(); ++index)
		{
			ImGui::TableNextColumn();
			ImGui::Text("T%zu / %s", index + 1u, SplatChannelLabels[index]);
			ImGui::Text("Priority %zu", index + 1u);
			if (textures[index])
				ImGui::Image(textures[index]->GetShaderResourceView().Get(), ImVec2(50, 50));
		}
		ImGui::EndTable();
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
		if (ImGuiFileDialog::Instance()->IsOk() && tillingTexNum >= 0 && tillingTexNum < SplatLayerCount)
		{
			const std::string selectedFileName = ImGuiFileDialog::Instance()->GetFilePathName();
			if (!selectedFileName.empty())
			{
				const std::filesystem::path selected(selectedFileName);
				std::error_code error;
				auto relative = std::filesystem::relative(selected, dx::AssetLocator::Instance().Root(), error);
				textureAssetIds[tillingTexNum] = error ? selected.generic_string() : relative.generic_string();

				// The effect may still hold the previous SRVs while the Texture objects are reloaded.
				// Clear them first so a replacement cannot leave a dangling resource bound to the pass.
				ClearTextureSRVs();
				LoadLayerTextures();
				SetSRV();
			}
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

void Splatting::Init(std::wstring filePath, int newRowNum, int newColNum, bool legacyBgraPreview)
{
	shader = ResourceManager::GetInstance().Get<Shader>(L"MapToolShader");
	texture1 = std::make_shared<Texture>();
	texture2 = std::make_shared<Texture>();
	texture3 = std::make_shared<Texture>();
	texture4 = std::make_shared<Texture>();
	alphaTexture = std::make_shared<Texture>();
	rowNum = newRowNum;
	colNum = newColNum;
	Load(filePath, legacyBgraPreview);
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

void Splatting::Load(std::wstring filePath, bool legacyBgraPreview)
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
			{
				if (legacyBgraPreview)
				{
					for (size_t index = 0; index < splatRgba.size(); index += 4u)
						std::swap(splatRgba[index + 0u], splatRgba[index + 2u]);
				}
				return;
			}
		}
	}
	alphaTexture->CreateTexture(colNum, rowNum);
	splatRgba.assign(static_cast<size_t>(rowNum) * colNum * 4u, 0u);
}

void Splatting::LoadLayerTextures()
{
	const std::array<std::shared_ptr<Texture>*, 4> destinations{
		&texture1, &texture2, &texture3, &texture4};
	const auto checkerboard = dx::AssetLocator::Instance().Resolve("TEX_Checkerboard");
	const auto fallback = checkerboard.value_or(
		dx::AssetLocator::Instance().Root() / L"Textures" / L"Default.png");
	std::array<std::shared_ptr<Texture>, 4> replacements{};

	// Load into independent objects first.  The ImGui draw list may already
	// contain the old preview SRVs for this frame; mutating those Texture
	// objects in place could release a resource while the list still uses it.
	for (size_t index = 0; index < replacements.size(); ++index)
	{
		auto replacement = std::make_shared<Texture>();
		const auto path = ResolveTexture(textureAssetIds[index]);
		if (!replacement->Load(path.wstring()))
		{
			const std::wstring message = L"Missing splat asset [" +
				Utils::StringToWString(textureAssetIds[index]) + L"] at " + path.wstring() +
				L"; using checkerboard fallback\n";
			OutputDebugStringW(message.c_str());
			textureAssetIds[index] = CheckerboardAssetId;
			if (!replacement->Load(fallback.wstring()))
			{
				// Keep the old layer if both the requested asset and fallback are
				// unavailable.  A failed replacement must never blank a live layer.
				replacement = *destinations[index];
			}
		}
		replacements[index] = std::move(replacement);
	}

	for (size_t index = 0; index < destinations.size(); ++index)
	{
		auto& destination = *destinations[index];
		if (!replacements[index] || replacements[index] == destination)
			continue;

		retiredLayerTextures[index] = std::move(destination);
		destination = std::move(replacements[index]);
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

void Splatting::ClearTextureSRVs()
{
	if (Global::g_immediateContext)
	{
		std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> nullResources{};
		Global::g_immediateContext->PSSetShaderResources(
			0, static_cast<UINT>(nullResources.size()), nullResources.data());
		Global::g_immediateContext->Flush();
	}

	if (!shader)
		return;
	shader->GetSRV("Texture1")->SetResource(nullptr);
	shader->GetSRV("Texture2")->SetResource(nullptr);
	shader->GetSRV("Texture3")->SetResource(nullptr);
	shader->GetSRV("Texture4")->SetResource(nullptr);
}
