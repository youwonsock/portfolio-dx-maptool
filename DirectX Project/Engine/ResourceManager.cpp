#include "pch.h"
#include "ResourceManager.h"

#include "ResourceHeader.h"
#include "PipeLineHeaders.h"
#include "ShaderManager.h"

#include <filesystem>

std::wstring ResourceManager::ResolveResourcePath(const std::wstring& path, bool useResourcePath) const
{
	if (path.empty())
		return path;

	std::filesystem::path candidate(path);
	if (candidate.is_absolute())
		return candidate.lexically_normal().wstring();

	std::wstring normalized = path;
	std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
	// Read-only normalization for paths persisted by pre-AssetLocator builds.
	constexpr std::wstring_view prefixes[] = {L"../../Res/", L"../Res/", L"Res/"};
	for (const auto prefix : prefixes)
	{
		if (normalized.starts_with(prefix))
		{
			normalized.erase(0, prefix.size());
			useResourcePath = true;
			break;
		}
	}

	const auto& locator = dx::AssetLocator::Instance();
	if (normalized.find(L'/') == std::wstring::npos)
	{
		const std::string assetId = Utils::WStringToString(normalized);
		if (const auto resolved = locator.Resolve(assetId))
			return resolved->wstring();
	}

	const auto root = locator.Root();
	if (!root.empty() && (useResourcePath || !candidate.is_absolute()))
		return (root / normalized).lexically_normal().wstring();
	return candidate.lexically_normal().wstring();
}

bool ResourceManager::InitDefaultResources()
{
	std::shared_ptr<Mesh> mesh1 = std::make_shared<Mesh>();
	if (!mesh1->CreateCube() || !Add(L"Cube", mesh1))
		return false;

	std::shared_ptr<Mesh> mesh2 = std::make_shared<Mesh>();
	if (!mesh2->CreateRactangle() || !Add(L"Quad", mesh2))
		return false;

	std::shared_ptr<Mesh> mesh3 = std::make_shared<Mesh>();
	if (!mesh3->CreateSphere() || !Add(L"Sphere", mesh3))
		return false;
	return true;
}

bool ResourceManager::Init()
{
	Release();
	// Shader effects are device-owned.  A second engine lifetime must never
	// reuse an effect compiled against the previous D3D device.
	ShaderManager::GetInstance().Release();
	if (dx::AssetLocator::Instance().Root().empty())
		return false;
	if (!InitDefaultResources())
	{
		Release();
		return false;
	}
	return true;
}

void ResourceManager::Release()
{
	for (auto& resources : resourceMapArr)
		resources.clear();
}
