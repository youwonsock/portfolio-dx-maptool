#pragma once

#include "DXCore/ModelAssetManifest.h"

#include <wrl/client.h>

struct ModelBone;
struct ModelMesh;
struct ModelAnimation;
struct Cube;
class Material;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;

class Model : public std::enable_shared_from_this<Model>, public ResourceBase
{
private:
	std::shared_ptr<ModelBone> root = nullptr;
	std::vector<std::shared_ptr<Material>> materials;
	std::vector<std::shared_ptr<ModelBone>> bones;
	std::vector<std::shared_ptr<ModelMesh>> meshes;
	std::vector<std::shared_ptr<ModelAnimation>> animations;

	std::shared_ptr<Cube> defaultBoundingBox = nullptr;
	Microsoft::WRL::ComPtr<ID3D11Texture2D> animationTexture;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> animationTextureSRV;
private:
	bool BindCacheInfo();
	bool CreateAnimationTexture();

public:
	Model();
	~Model();

	bool HasAnimation() { return (animations.size() > 0); };

	bool ReadMaterial(const std::filesystem::path& filename);
	bool ReadModel(const std::filesystem::path& filename);
	bool ReadAnimation(const std::filesystem::path& filename, const std::wstring& clipName = L"");
	bool ReadAsset(const dx::ModelAssetManifest& manifest);
	static std::optional<dx::ModelAssetManifest> ParseAssetDescriptor(const std::filesystem::path& descriptorPath);

	UINT GetMaterialCount() { return static_cast<UINT>(materials.size()); }
	std::vector<std::shared_ptr<Material>>& GetMaterials() { return materials; }
	std::shared_ptr<Material> GetMaterialByIndex(UINT index) { return index < materials.size() ? materials[index] : nullptr; }
	std::shared_ptr<Material> GetMaterialByName(const std::wstring& name);

	UINT GetMeshCount() { return static_cast<UINT>(meshes.size()); }
	std::vector<std::shared_ptr<ModelMesh>>& GetMeshes() { return meshes; }
	std::shared_ptr<ModelMesh> GetMeshByIndex(UINT index) { return index < meshes.size() ? meshes[index] : nullptr; }
	std::shared_ptr<ModelMesh> GetMeshByName(const std::wstring& name);

	UINT GetBoneCount() { return static_cast<UINT>(bones.size()); }
	std::vector<std::shared_ptr<ModelBone>>& GetBones() { return bones; }
	std::shared_ptr<ModelBone> GetBoneByIndex(UINT index) { return index < bones.size() ? bones[index] : nullptr; }
	std::shared_ptr<ModelBone> GetBoneByName(const std::wstring& name);

	UINT GetAnimationCount() { return static_cast<UINT>(animations.size()); }
	std::vector<std::shared_ptr<ModelAnimation>>& GetAnimations() { return animations; }
	std::shared_ptr<ModelAnimation> GetAnimationByIndex(UINT index) { return index < animations.size() ? animations[index] : nullptr; }
	std::shared_ptr<ModelAnimation> GetAnimationByName(const std::wstring& name);
	ID3D11ShaderResourceView* GetAnimationTransformSRV();

	std::shared_ptr<Cube> GetBoundingBox();

	// ResourceBase override
	virtual bool Load(const std::wstring& path) override;
	// Legacy scene files may still reference the pre-manifest <model>.mesh
	// bundle. Keep that path explicit so normal model loads never silently
	// fall back to it.
	bool LoadLegacy(const std::wstring& path);
};
