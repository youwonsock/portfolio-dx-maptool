#include "pch.h"
#include "ResourceManager.h"

#include "ResourceHeader.h"
#include "PipeLineHeaders.h"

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

void ResourceManager::CreateDefaultMesh()
{
	std::shared_ptr<Mesh> mesh1 = std::make_shared<Mesh>();
	mesh1->CreateCube();
	Add(L"Cube", mesh1);

	std::shared_ptr<Mesh> mesh2 = std::make_shared<Mesh>();
	mesh2->CreateRactangle();
	Add(L"Quad", mesh2);

	std::shared_ptr<Mesh> mesh3 = std::make_shared<Mesh>();
	mesh3->CreateSphere();
	Add(L"Sphere", mesh3);


	// make default Texture;
	std::shared_ptr<Texture> texture = std::make_shared<Texture>();
	texture->Load(ResolveResourcePath(L"Textures/Default.png", true));
	Add(L"Default", texture);
}

void ResourceManager::Init()
{
	if (dx::AssetLocator::Instance().Root().empty())
	{
		wchar_t executablePath[32768]{};
		const DWORD length = GetModuleFileNameW(nullptr, executablePath, static_cast<DWORD>(std::size(executablePath)));
		if (length > 0 && length < std::size(executablePath))
			dx::AssetLocator::Instance().Initialize(std::filesystem::path(executablePath));
	}
	CreateDefaultMesh();
}

void ResourceManager::Release()
{
	for (auto& resources : resourceMapArr)
		resources.clear();
}
