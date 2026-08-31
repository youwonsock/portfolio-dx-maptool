#pragma once

#include "ResourceBase.h"
#include "Singleton.hpp"
#include "DXCore/AssetLocator.h"

class Mesh;
class Shader;
class Texture;
class Material;
class Model;

class ResourceManager : public Singleton<ResourceManager>
{
private:
	friend class Singleton<ResourceManager>;
	ResourceManager() {};

	ComPtr<ID3D11Device> device;
	using KeyObjMap = std::unordered_map<std::wstring, std::shared_ptr<ResourceBase>>;
	std::array<KeyObjMap, static_cast<size_t>(ResourceType::RecourcesCount)> resourceMapArr;

private:
	bool InitDefaultResources();
	std::wstring ResolveResourcePath(const std::wstring& path, bool useResourcePath) const;
public:
	bool Init();
	void Release();

	template <typename T>
	std::shared_ptr<T> Load(const std::wstring& key, const std::wstring& path, bool useResourcePath = true);

	template <typename T>
	std::shared_ptr<T> Reload(const std::wstring& key, const std::wstring& path, bool useResourcePath = true);

	template<typename T>
	bool Add(const std::wstring& key, std::shared_ptr<T> object);

	template<typename T>
	std::shared_ptr<T> Get(const std::wstring& key);

	template<typename T>
	ResourceType GetResourceType();
};

template<typename T>
inline std::shared_ptr<T> ResourceManager::Load(const std::wstring& key, const std::wstring& path, bool useResourcePath)
{
	if (key.empty() || path.empty())
		return nullptr;
	auto objectType = GetResourceType<T>();
	auto& resourceMap = resourceMapArr[static_cast<size_t>(objectType)];
	const std::wstring fullPath = ResolveResourcePath(path, useResourcePath);

	auto iter = resourceMap.find(key);
	if (iter != resourceMap.end())
	{
		if (!iter->second)
			return nullptr;
		if (iter->second->GetPath() == fullPath)
			return std::dynamic_pointer_cast<T>(iter->second);
	}

	std::shared_ptr<T> resource = std::make_shared<T>();

	if (!resource->Load(fullPath))
	{
		std::wstring message = L"Missing resource [" + key + L"] at " + fullPath + L"\n";
		OutputDebugStringW(message.c_str());
		return nullptr;
	}
	
	resourceMap[key] = resource;

	return resource;
}

template<typename T>
inline std::shared_ptr<T> ResourceManager::Reload(const std::wstring& key, const std::wstring& path,
	bool useResourcePath)
{
	if (key.empty() || path.empty())
		return nullptr;
	auto objectType = GetResourceType<T>();
	auto& resourceMap = resourceMapArr[static_cast<size_t>(objectType)];
	const std::wstring fullPath = ResolveResourcePath(path, useResourcePath);
	auto replacement = std::make_shared<T>();
	if (!replacement->Load(fullPath))
		return nullptr;

	resourceMap[key] = std::move(replacement);
	return std::dynamic_pointer_cast<T>(resourceMap[key]);
}

template<typename T>
inline bool ResourceManager::Add(const std::wstring& key, std::shared_ptr<T> object)
{
	if (key.empty() || !object)
		return false;
	auto resourceType = GetResourceType<T>();
	auto& resourceMap = resourceMapArr[static_cast<size_t>(resourceType)];

	auto iter = resourceMap.find(key);
	if (iter != resourceMap.end())
		return false;

	resourceMap.insert({ key, object });
	return true;
}

template<typename T>
inline std::shared_ptr<T> ResourceManager::Get(const std::wstring& key)
{
	auto resourceType = GetResourceType<T>();
	auto& keyObjMap = resourceMapArr[static_cast<size_t>(resourceType)];

	auto iter = keyObjMap.find(key);
	if (iter != keyObjMap.end())
		return std::static_pointer_cast<T>(iter->second);

	return nullptr;
}

template<typename T>
inline ResourceType ResourceManager::GetResourceType()
{
	if (std::is_same_v<T, Texture>)
		return ResourceType::Texture;
	if (std::is_same_v<T, Shader>)
		return ResourceType::Shader;
	if (std::is_same_v<T, Model>)
		return ResourceType::Model;


	if (std::is_same_v<T, Mesh>)
		return ResourceType::Mesh;
	if (std::is_same_v<T, Material>)
		return ResourceType::Material;

	static_assert(std::is_same_v<T, Texture> || std::is_same_v<T, Shader> ||
		std::is_same_v<T, Model> || std::is_same_v<T, Mesh> ||
		std::is_same_v<T, Material>, "Unsupported ResourceManager type");
	return ResourceType::Unknown;
}
