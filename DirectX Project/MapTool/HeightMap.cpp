#include "pch.h"
#include "HeightMap.h"

#include <bit>
#include <limits>

bool HeightMap::CheckSquare(int n)
{
	return n > 0 && std::has_single_bit(static_cast<unsigned int>(n));
}

int HeightMap::ResizeMap(int n)
{
	if (n <= 3)
		return 3;
	unsigned int cells = static_cast<unsigned int>(n - 1);
	unsigned int power = 1;
	while ((power << 1u) <= cells)
		power <<= 1u;
	return static_cast<int>(power + 1u);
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
	if (newRowNum != newColNum || !CheckSquare(static_cast<int>(newRowNum - 1u)) ||
		worldHeights.size() != expected ||
		std::any_of(worldHeights.begin(), worldHeights.end(), [](float value) { return !std::isfinite(value); }))
		return false;

	rowNum = newRowNum;
	colNum = newColNum;
	heightList = worldHeights;
	if (!heightMapTexture)
		heightMapTexture = std::make_shared<Texture>();
	heightMapTexture->CreateTexture(static_cast<int>(colNum), static_cast<int>(rowNum));
	return true;
}

bool HeightMap::Init(UINT& requestedRowNum, UINT& requestedColNum, float scale,
	const std::wstring& heightMapTexturePath, const std::vector<float>* embeddedWorldHeights)
{
	if (!heightMapTexture)
		heightMapTexture = std::make_shared<Texture>();
	importHeightScale = std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;

	if (embeddedWorldHeights)
	{
		if (!SetWorldHeights(requestedRowNum, requestedColNum, *embeddedWorldHeights))
			return false;
		requestedRowNum = rowNum;
		requestedColNum = colNum;
		return true;
	}

	if (!heightMapTexturePath.empty() && heightMapTexture->Load(heightMapTexturePath))
	{
		const auto info = heightMapTexture->GetInfo();
		const auto metadata = info->GetMetadata();
		const auto* image = info->GetImage(0, 0, 0);
		if (image && image->pixels && image->rowPitch >= metadata.width * 4u)
		{
			UINT target = static_cast<UINT>((std::min)(metadata.width, metadata.height));
			if (metadata.width != metadata.height || !CheckSquare(static_cast<int>(target - 1u)))
				target = static_cast<UINT>(ResizeMap(static_cast<int>(target)));
			rowNum = colNum = target;
			heightList.resize(static_cast<size_t>(target) * target);

			for (UINT row = 0; row < target; ++row)
			{
				const size_t sourceRow = static_cast<size_t>(row) * (metadata.height - 1u) / (target - 1u);
				const BYTE* source = image->pixels + sourceRow * image->rowPitch;
				for (UINT col = 0; col < target; ++col)
				{
					const size_t sourceCol = static_cast<size_t>(col) * (metadata.width - 1u) / (target - 1u);
					heightList[static_cast<size_t>(row) * target + col] =
						static_cast<float>(source[sourceCol * 4u]) * importHeightScale;
				}
			}
			requestedRowNum = requestedColNum = target;
			return true;
		}
	}

	if (requestedRowNum != requestedColNum || !CheckSquare(static_cast<int>(requestedRowNum - 1u)))
	{
		const auto dimension = static_cast<UINT>(ResizeMap(static_cast<int>((std::min)(requestedRowNum, requestedColNum))));
		requestedRowNum = requestedColNum = dimension;
	}
	rowNum = requestedRowNum;
	colNum = requestedColNum;
	heightMapTexture->CreateTexture(static_cast<int>(colNum), static_cast<int>(rowNum));
	heightList.assign(static_cast<size_t>(rowNum) * colNum, 0.0f);
	return true;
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
