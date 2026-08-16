#pragma once

struct ModelBone;
struct ModelMesh;
struct ModelAnimation;
struct Cube;
class Material;

struct ModelAnimationAsset
{
	std::wstring name;
	std::filesystem::path path;
};

struct ModelAssetDescriptor
{
	std::wstring assetId;
	std::filesystem::path descriptorPath;
	std::filesystem::path meshPath;
	std::filesystem::path materialPath;
	std::vector<ModelAnimationAsset> animations;
	std::vector<std::wstring> legacyAliases;
};

class Model : public std::enable_shared_from_this<Model>, public ResourceBase
{
private:
	std::shared_ptr<ModelBone> root = nullptr;
	std::vector<std::shared_ptr<Material>> materials;
	std::vector<std::shared_ptr<ModelBone>> bones;
	std::vector<std::shared_ptr<ModelMesh>> meshes;
	std::vector<std::shared_ptr<ModelAnimation>> animations;

	std::shared_ptr<Cube> defaultBoundingBox = nullptr;
private:
	void BindCacheInfo();

public:
	Model();
	~Model();

	bool HasAnimation() { return (animations.size() > 0); };

	bool ReadMaterial(const std::filesystem::path& filename);
	bool ReadModel(const std::filesystem::path& filename);
	bool ReadAnimation(const std::filesystem::path& filename, const std::wstring& clipName = L"");
	bool ReadAsset(const ModelAssetDescriptor& descriptor);
	static std::optional<ModelAssetDescriptor> ParseAssetDescriptor(const std::filesystem::path& descriptorPath);

	UINT GetMaterialCount() { return static_cast<UINT>(materials.size()); }
	std::vector<std::shared_ptr<Material>>& GetMaterials() { return materials; }
	std::shared_ptr<Material> GetMaterialByIndex(UINT index) { return materials[index]; }
	std::shared_ptr<Material> GetMaterialByName(const std::wstring& name);

	UINT GetMeshCount() { return static_cast<UINT>(meshes.size()); }
	std::vector<std::shared_ptr<ModelMesh>>& GetMeshes() { return meshes; }
	std::shared_ptr<ModelMesh> GetMeshByIndex(UINT index) { return meshes[index]; }
	std::shared_ptr<ModelMesh> GetMeshByName(const std::wstring& name);

	UINT GetBoneCount() { return static_cast<UINT>(bones.size()); }
	std::vector<std::shared_ptr<ModelBone>>& GetBones() { return bones; }
	std::shared_ptr<ModelBone> GetBoneByIndex(UINT index) { return (index < 0 || index >= bones.size() ? nullptr : bones[index]); }
	std::shared_ptr<ModelBone> GetBoneByName(const std::wstring& name);

	UINT GetAnimationCount() { return animations.size(); }
	std::vector<std::shared_ptr<ModelAnimation>>& GetAnimations() { return animations; }
	std::shared_ptr<ModelAnimation> GetAnimationByIndex(UINT index) { return (index < 0 || index >= animations.size()) ? nullptr : animations[index]; }
	std::shared_ptr<ModelAnimation> GetAnimationByName(const std::wstring& name);

	std::shared_ptr<Cube> GetBoundingBox();

	// ResourceBase override
	virtual bool Load(const std::wstring& path) override;
};
