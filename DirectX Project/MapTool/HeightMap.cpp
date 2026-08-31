#include "pch.h"
#include "HeightMap.h"

#include <bit>
#include <limits>

bool HeightMap::CheckSquare(int n)
{
	return n > 0 && std::has_single_bit(static_cast<unsigned int>(n));
}

float HeightMap::GetHeightByRowCol(int row, int col)
{
	if (row < 0 || col < 0 || static_cast<UINT>(row) >= rowNum || static_cast<UINT>(col) >= colNum)
		return 0.0f;
	return heightList[static_cast<size_t>(row) * colNum + col];
}

float HeightMap::GetHeightByIdx(UINT index)
{
	return index < heightList.size() ? heightList[index] : 0.0f;
}

bool HeightMap::SetWorldHeights(UINT newRowNum, UINT newColNum, const std::vector<float>& worldHeights)
{
	const auto expected = static_cast<size_t>(newRowNum) * newColNum;
	if (newRowNum < 3u || newRowNum != newColNum || !CheckSquare(static_cast<int>(newRowNum - 1u)) ||
		worldHeights.size() != expected ||
		std::any_of(worldHeights.begin(), worldHeights.end(), [](float value) { return !std::isfinite(value); }))
		return false;

	auto replacement = std::make_shared<Texture>();
	if (!replacement->Init2D(static_cast<int>(newColNum), static_cast<int>(newRowNum)))
		return false;
	rowNum = newRowNum;
	colNum = newColNum;
	heightList = worldHeights;
	heightMapTexture = std::move(replacement);
	return true;
}

bool HeightMap::Init(UINT& requestedRowNum, UINT& requestedColNum, float scale,
	const std::wstring& heightMapTexturePath, const std::vector<float>* embeddedWorldHeights)
{
	Release();
	if (!std::isfinite(scale) || scale <= 0.0f || requestedRowNum < 3u ||
		requestedColNum < 3u || requestedRowNum != requestedColNum ||
		!CheckSquare(static_cast<int>(requestedRowNum - 1u)))
		return false;
	importHeightScale = scale;

	if (embeddedWorldHeights)
	{
		if (!SetWorldHeights(requestedRowNum, requestedColNum, *embeddedWorldHeights))
			return false;
		requestedRowNum = rowNum;
		requestedColNum = colNum;
		return true;
	}

	if (!heightMapTexturePath.empty())
	{
		auto loadedTexture = std::make_shared<Texture>();
		if (!loadedTexture->Load(heightMapTexturePath))
			return false;
		const auto info = loadedTexture->GetInfo();
		const auto metadata = info->GetMetadata();
		const auto* image = info->GetImage(0, 0, 0);
		if (!image || !image->pixels || metadata.width != metadata.height || metadata.width < 3u ||
			!CheckSquare(static_cast<int>(metadata.width - 1u)) ||
			image->rowPitch < metadata.width * 4u || metadata.height > (std::numeric_limits<UINT>::max)())
			return false;
		// The document dimensions are authoritative. Resampling or silently
		// changing them would make terrain and splat/scene records refer to
		// different grids, so a mismatched imported image is a hard failure.
		if (metadata.width != requestedColNum || metadata.height != requestedRowNum)
			return false;
		const UINT target = requestedColNum;
		rowNum = colNum = target;
		heightList.resize(static_cast<size_t>(target) * target);

		for (UINT row = 0; row < target; ++row)
		{
			const BYTE* source = image->pixels + static_cast<size_t>(row) * image->rowPitch;
			for (UINT col = 0; col < target; ++col)
				heightList[static_cast<size_t>(row) * target + col] =
					static_cast<float>(source[static_cast<size_t>(col) * 4u]) * importHeightScale;
		}
		requestedRowNum = requestedColNum = target;
		heightMapTexture = std::move(loadedTexture);
		return true;
	}

	rowNum = requestedRowNum;
	colNum = requestedColNum;
	heightMapTexture = std::make_shared<Texture>();
	if (!heightMapTexture->Init2D(static_cast<int>(colNum), static_cast<int>(rowNum)))
		return false;
	heightList.assign(static_cast<size_t>(rowNum) * colNum, 0.0f);
	return true;
}

void HeightMap::Release()
{
	heightMapTexture.reset();
	heightList.clear();
	rowNum = 0;
	colNum = 0;
	importHeightScale = 1.0f;
}

void HeightMap::ShowUI()
{
	ImGui::SliderFloat("Height delta", &changeHeight, -100.0f, 100.0f);
	for (int i = 0; i < 5; ++i)
		ImGui::Spacing();

	ImGui::Text("Height Mode");
	if (ImGui::RadioButton("Round", mode == HeightMode::Mode_Round))
		mode = HeightMode::Mode_Round;
	ImGui::SameLine();
	if (ImGui::RadioButton("Flat", mode == HeightMode::Mode_Flat))
		mode = HeightMode::Mode_Flat;
}

void HeightMap::UpdateVertexHeight(std::vector<PNCTVertex>& vertexList,
	std::vector<UINT>& updateIdxList, Vector3 centerPos, float brushSize)
{
	if (brushSize <= 0.0f)
		return;
	const float deltaTime = static_cast<float>(TimeManager::GetInstance().GetDeltaTime());
	const Vector2 center(centerPos.x, centerPos.z);
	for (const UINT index : updateIdxList)
	{
		if (index >= vertexList.size() || index >= heightList.size())
			continue;
		float falloff = 1.0f - (Vector2(vertexList[index].position.x,
			vertexList[index].position.z) - center).Length() / brushSize;
		falloff = std::clamp(falloff, 0.0f, 1.0f);
		vertexList[index].position.y += changeHeight * deltaTime *
			(mode == HeightMode::Mode_Round ? falloff : 1.0f);
		heightList[index] = vertexList[index].position.y;
	}
}

void HeightMap::SaveHeightMap(std::wstring savePath)
{
	if (!heightMapTexture || heightList.empty())
		return;
	const auto [minimum, maximum] = std::minmax_element(heightList.begin(), heightList.end());
	const float range = *maximum - *minimum;
	std::vector<BYTE> preview(static_cast<size_t>(rowNum) * colNum * 4u, 255u);
	for (size_t index = 0; index < heightList.size(); ++index)
	{
		const float normalized = range > std::numeric_limits<float>::epsilon()
			? (heightList[index] - *minimum) / range : 0.0f;
		const BYTE value = static_cast<BYTE>(std::clamp(normalized * 255.0f, 0.0f, 255.0f));
		preview[index * 4u + 0u] = value;
		preview[index * 4u + 1u] = value;
		preview[index * 4u + 2u] = value;
	}
	if (heightMapTexture->UpdateTexture(preview))
		heightMapTexture->SaveTexture(savePath);
}
