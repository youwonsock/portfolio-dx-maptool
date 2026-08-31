#include "pch.h"
#include "Splatting.h"

#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"

namespace
{
constexpr int SplatLayerCount = 4;
constexpr int EraseSelection = SplatLayerCount;
constexpr std::array<const char*, SplatLayerCount> SplatChannelLabels{"R", "G", "B", "A"};
constexpr std::array<size_t, SplatLayerCount> SplatChannelOffsets{0u, 1u, 2u, 3u};

std::optional<std::filesystem::path> ResolveTexture(const std::string& assetId)
{
	if (assetId.empty())
		return std::nullopt;
	if (const auto path = dx::AssetLocator::Instance().Resolve(assetId))
		return *path;
	const auto candidate = dx::AssetLocator::Instance().Root() / std::filesystem::path(assetId);
	std::error_code error;
	if (std::filesystem::is_regular_file(candidate, error))
		return candidate;
	return std::nullopt;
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

std::filesystem::path ResolveLegacyAlphaPath(const std::filesystem::path& descriptorPath,
	const std::string& storedPath)
{
	const std::filesystem::path raw = Utils::StringToWString(storedPath);
	std::error_code error;
	if (raw.is_absolute() && std::filesystem::exists(raw, error))
		return raw;
	error.clear();
	if (std::filesystem::exists(raw, error))
		return raw;

	error.clear();
	const auto relativeToDescriptor = descriptorPath.parent_path() / raw;
	if (std::filesystem::exists(relativeToDescriptor, error))
		return relativeToDescriptor;

	const auto assetRoot = dx::AssetLocator::Instance().Root();
	if (!assetRoot.empty())
	{
		auto component = raw.begin();
		for (; component != raw.end() && *component != L"Res"; ++component)
		{
		}
		if (component != raw.end())
		{
			++component;
			std::filesystem::path suffix;
			for (; component != raw.end(); ++component)
				suffix /= *component;
			const auto normalized = (assetRoot / suffix).lexically_normal();
			const auto normalizedRoot = assetRoot.lexically_normal();
			auto pathIt = normalized.begin();
			auto rootIt = normalizedRoot.begin();
			const auto rootEnd = normalizedRoot.end();
			for (; rootIt != rootEnd && pathIt != normalized.end(); ++rootIt, ++pathIt)
				if (*rootIt != *pathIt) break;
			if (rootIt == rootEnd && std::filesystem::exists(normalized, error))
				return normalized;
		}
	}

	return relativeToDescriptor;
}
}

bool Splatting::TillingTexture(Vector3 centerPos, float brushSize,
	std::vector<PNCTVertex>& vertexList, std::vector<UINT>& updateIdxList)
{
	if (brushSize <= 0.0f)
		return false;
	if (splatRgba.size() != vertexList.size() * 4u)
		return false;
	const auto previousRgba = splatRgba;
	std::vector<std::pair<UINT, Vector4>> previousColors;
	previousColors.reserve(updateIdxList.size());
	for (const UINT index : updateIdxList)
		if (index < vertexList.size())
			previousColors.emplace_back(index, vertexList[index].color);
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
	if (!UploadAlpha())
	{
		splatRgba = previousRgba;
		for (const auto& [index, color] : previousColors)
			vertexList[index].color = color;
		return false;
	}
	return true;
}

bool Splatting::SetVertexByTexture(std::vector<PNCTVertex>& vertexList)
{
	if (splatRgba.size() != vertexList.size() * 4u)
		return false;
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
	return true;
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
				std::array<std::string, SplatLayerCount> candidateIds = textureAssetIds;
				candidateIds[static_cast<size_t>(tillingTexNum)] =
					error ? selected.generic_string() : relative.generic_string();
				LayerArray replacements{};
				// Build and bind the complete replacement set before changing either
				// the IDs or the live Texture objects.  If binding fails, restore the
				// previous effect resources and leave the editor state untouched.
				if (BuildLayerTextures(candidateIds, replacements) &&
					BindLayerSRVs(replacements, alphaTexture))
				{
					const LayerArray oldLayers{texture1, texture2, texture3, texture4};
					for (size_t index = 0; index < replacements.size(); ++index)
					{
						retiredLayerTextures[index] = oldLayers[index];
						if (index == 0) texture1 = std::move(replacements[index]);
						else if (index == 1) texture2 = std::move(replacements[index]);
						else if (index == 2) texture3 = std::move(replacements[index]);
						else texture4 = std::move(replacements[index]);
					}
					textureAssetIds = std::move(candidateIds);
				}
				else
				{
					SetSRV();
				}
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
	Release();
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
	if (!LoadLayerTextures())
	{
		Release();
		return false;
	}
	if (!alphaTexture->Init2D(colNum, rowNum))
	{
		Release();
		return false;
	}
	if (!UploadAlpha() || !SetSRV())
	{
		Release();
		return false;
	}
	return true;
}

bool Splatting::Init(std::wstring filePath, int newRowNum, int newColNum, bool legacyBgraPreview)
{
	if (newRowNum <= 0 || newColNum <= 0 || newRowNum != newColNum)
		return false;
	Release();
	shader = ResourceManager::GetInstance().Get<Shader>(L"MapToolShader");
	if (!shader)
		return false;
	texture1 = std::make_shared<Texture>();
	texture2 = std::make_shared<Texture>();
	texture3 = std::make_shared<Texture>();
	texture4 = std::make_shared<Texture>();
	alphaTexture = std::make_shared<Texture>();
	rowNum = newRowNum;
	colNum = newColNum;
	if (!Load(filePath, legacyBgraPreview))
	{
		Release();
		return false;
	}
	if (!SetSRV())
	{
		Release();
		return false;
	}
	return true;
}

bool Splatting::SetRgba(const std::vector<BYTE>& rgba)
{
	if (rgba.size() != static_cast<size_t>(rowNum) * colNum * 4u)
		return false;
	const auto previous = splatRgba;
	splatRgba = rgba;
	if (UploadAlpha())
		return true;
	splatRgba = previous;
	return false;
}

void Splatting::Save(std::wstring filePath, std::wstring alphaTexturePath)
{
	dx::BinaryWriter writer(filePath);
	for (const auto& id : textureAssetIds)
		if (!writer.WriteString(id)) return;
	if (!writer.WriteString(Utils::WStringToString(alphaTexturePath))) return;
	if (!writer.Flush()) return;
	SaveAlphaTexture(alphaTexturePath);
}

bool Splatting::Load(std::wstring filePath, bool legacyBgraPreview)
{
	std::string alphaPath;
	std::array<std::string, SplatLayerCount> candidateIds = textureAssetIds;
	dx::BinaryReader reader(filePath, 8ull * 1024ull * 1024ull);
	bool descriptorLoaded = reader.IsOpen();
	if (descriptorLoaded)
	{
		for (auto& id : candidateIds)
			descriptorLoaded = descriptorLoaded && reader.ReadString(id, 32u * 1024u);
		descriptorLoaded = descriptorLoaded && reader.ReadString(alphaPath, 32u * 1024u);
	}
	if (!descriptorLoaded || alphaPath.empty())
		return false;

	LayerArray replacements{};
	if (!BuildLayerTextures(candidateIds, replacements))
		return false;
	const std::filesystem::path path = ResolveLegacyAlphaPath(filePath, alphaPath);
	auto replacementAlpha = std::make_shared<Texture>();
	if (!replacementAlpha->Load(path.wstring()))
		return false;
	std::vector<BYTE> replacementRgba;
	replacementAlpha->GetTextureRGBAData(replacementRgba);
	if (replacementRgba.size() != static_cast<size_t>(rowNum) * colNum * 4u)
		return false;
	if (legacyBgraPreview)
	{
		for (size_t index = 0; index < replacementRgba.size(); index += 4u)
			std::swap(replacementRgba[index + 0u], replacementRgba[index + 2u]);
	}
	if (!BindLayerSRVs(replacements, replacementAlpha))
	{
		SetSRV();
		return false;
	}

	const LayerArray oldLayers{texture1, texture2, texture3, texture4};
	for (size_t index = 0; index < replacements.size(); ++index)
	{
		retiredLayerTextures[index] = oldLayers[index];
		if (index == 0) texture1 = std::move(replacements[index]);
		else if (index == 1) texture2 = std::move(replacements[index]);
		else if (index == 2) texture3 = std::move(replacements[index]);
		else texture4 = std::move(replacements[index]);
	}
	textureAssetIds = std::move(candidateIds);
	alphaTexture = std::move(replacementAlpha);
	splatRgba = std::move(replacementRgba);
	return true;
}

void Splatting::Release()
{
	ClearTextureSRVs();
	shader.reset();
	alphaTexture.reset();
	texture1.reset();
	texture2.reset();
	texture3.reset();
	texture4.reset();
	retiredLayerTextures.fill(nullptr);
	splatRgba.clear();
	rowNum = 0;
	colNum = 0;
	textureAssetIds.fill(std::string{});
}

bool Splatting::LoadLayerTextures()
{
	if (!shader)
		return false;
	LayerArray replacements{};
	if (!BuildLayerTextures(textureAssetIds, replacements))
		return false;

	const LayerArray current{texture1, texture2, texture3, texture4};
	for (size_t index = 0; index < replacements.size(); ++index)
	{
		if (!replacements[index] || replacements[index] == current[index])
			continue;
		retiredLayerTextures[index] = current[index];
		if (index == 0) texture1 = std::move(replacements[index]);
		else if (index == 1) texture2 = std::move(replacements[index]);
		else if (index == 2) texture3 = std::move(replacements[index]);
		else texture4 = std::move(replacements[index]);
	}
	return true;
}

bool Splatting::BuildLayerTextures(const std::array<std::string, 4>& ids,
	LayerArray& replacements) const
{
	if (!shader)
		return false;
	for (size_t index = 0; index < replacements.size(); ++index)
	{
		auto replacement = std::make_shared<Texture>();
		const auto path = ResolveTexture(ids[index]);
		if (!path || !replacement->Load(path->wstring()))
		{
			const std::wstring message = L"Missing splat asset [" +
				Utils::StringToWString(ids[index]) + L"]\n";
			OutputDebugStringW(message.c_str());
			return false;
		}
		replacements[index] = std::move(replacement);
	}
	return true;
}

bool Splatting::BindLayerSRVs(const LayerArray& layers,
	const std::shared_ptr<Texture>& alphaTexture) const
{
	if (!shader || !alphaTexture || !alphaTexture->GetShaderResourceView())
		return false;
	auto alphaView = shader->GetSRV("MapAlphaTexture");
	auto layer1 = shader->GetSRV("Texture1");
	auto layer2 = shader->GetSRV("Texture2");
	auto layer3 = shader->GetSRV("Texture3");
	auto layer4 = shader->GetSRV("Texture4");
	if (!alphaView || !layer1 || !layer2 || !layer3 || !layer4)
		return false;
	for (const auto& layer : layers)
		if (!layer || !layer->GetShaderResourceView())
			return false;
	return SUCCEEDED(alphaView->SetResource(alphaTexture->GetShaderResourceView().Get())) &&
		SUCCEEDED(layer1->SetResource(layers[0]->GetShaderResourceView().Get())) &&
		SUCCEEDED(layer2->SetResource(layers[1]->GetShaderResourceView().Get())) &&
		SUCCEEDED(layer3->SetResource(layers[2]->GetShaderResourceView().Get())) &&
		SUCCEEDED(layer4->SetResource(layers[3]->GetShaderResourceView().Get()));
}

bool Splatting::UploadAlpha()
{
	if (alphaTexture && splatRgba.size() == static_cast<size_t>(rowNum) * colNum * 4u)
		return alphaTexture->UpdateTexture(splatRgba);
	return false;
}

bool Splatting::SetSRV()
{
	return BindLayerSRVs(LayerArray{texture1, texture2, texture3, texture4}, alphaTexture);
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
	if (auto srv = shader->GetSRV("MapAlphaTexture")) srv->SetResource(nullptr);
	if (auto srv = shader->GetSRV("Texture1")) srv->SetResource(nullptr);
	if (auto srv = shader->GetSRV("Texture2")) srv->SetResource(nullptr);
	if (auto srv = shader->GetSRV("Texture3")) srv->SetResource(nullptr);
	if (auto srv = shader->GetSRV("Texture4")) srv->SetResource(nullptr);
}
