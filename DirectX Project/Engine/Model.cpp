#include "pch.h"
#include "Model.h"

#include "DXCore/BinaryIO.h"
#include "Figure.h"
#include "Material.h"
#include "ModelAnimation.h"
#include "ModelMesh.h"
#include "ResourceHeader.h"
#include "PipeLineHeaders.h"
#include "Texture.h"

#include "tinyxml2.h"

#include <filesystem>

namespace
{
constexpr UINT MaximumBones = MAX_MODEL_TRANSFORMS;
constexpr UINT MaximumMeshes = 65'536;
constexpr UINT MaximumVerticesPerMesh = 100'000'000;
constexpr UINT MaximumIndicesPerMesh = 300'000'000;
constexpr UINT MaximumFrames = MAX_MODEL_KEYFRAMES;

void ReportModelError(const std::filesystem::path& path, const std::string& message)
{
	const std::wstring output = L"Model asset error [" + path.wstring() + L"]: " +
		Utils::StringToWString(message) + L"\n";
	OutputDebugStringW(output.c_str());
}

std::wstring ElementText(tinyxml2::XMLElement* parent, const char* name)
{
	if (!parent)
		return {};
	if (auto* element = parent->FirstChildElement(name); element && element->GetText())
		return Utils::StringToWString(element->GetText());
	return {};
}

void ReadColor(tinyxml2::XMLElement* parent, const char* name, Color& color)
{
	if (auto* element = parent ? parent->FirstChildElement(name) : nullptr)
	{
		color.x = element->FloatAttribute("R", color.x);
		color.y = element->FloatAttribute("G", color.y);
		color.z = element->FloatAttribute("B", color.z);
		color.w = element->FloatAttribute("A", color.w);
	}
}

bool IsAssetDescriptorPath(const std::filesystem::path& path)
{
	const auto filename = path.filename().wstring();
	return filename.size() >= 10 && filename.ends_with(L".asset.xml");
}
}

Model::Model() : ResourceBase(ResourceType::Model)
{
}

Model::~Model() = default;

void Model::BindCacheInfo()
{
	for (const auto& mesh : meshes)
	{
		mesh->material = GetMaterialByName(mesh->materialName);
		if (!mesh->material)
		{
			auto fallback = std::make_shared<Material>();
			fallback->SetName(mesh->materialName.empty() ? L"DefaultMaterial" : mesh->materialName);
			materials.push_back(fallback);
			mesh->material = fallback;
		}
		mesh->bone = mesh->boneIndex >= 0 && static_cast<std::size_t>(mesh->boneIndex) < bones.size()
			? bones[mesh->boneIndex] : nullptr;
	}

	root = nullptr;
	for (const auto& bone : bones)
	{
		bone->children.clear();
		if (bone->parentIndex >= 0 && static_cast<std::size_t>(bone->parentIndex) < bones.size())
		{
			bone->parent = bones[bone->parentIndex];
			bone->parent->children.push_back(bone);
		}
		else
		{
			bone->parent = nullptr;
			if (!root)
				root = bone;
		}
	}
}

std::optional<dx::ModelAssetManifest> Model::ParseAssetDescriptor(const std::filesystem::path& descriptorPath)
{
	return dx::LoadModelAssetManifest(descriptorPath);
}

bool Model::ReadMaterial(const std::filesystem::path& filename)
{
	tinyxml2::XMLDocument document;
	if (document.LoadFile(filename.string().c_str()) != tinyxml2::XML_SUCCESS)
	{
		ReportModelError(filename, "material XML could not be read");
		return false;
	}
	auto* rootElement = document.FirstChildElement("Materials");
	if (!rootElement)
		return false;

	for (auto* materialNode = rootElement->FirstChildElement("Material"); materialNode;
		materialNode = materialNode->NextSiblingElement("Material"))
	{
		auto material = std::make_shared<Material>();
		material->SetName(ElementText(materialNode, "Name"));
		const auto parentPath = filename.parent_path();
		auto loadTexture = [&](const char* elementName) -> std::shared_ptr<Texture>
		{
			const auto value = ElementText(materialNode, elementName);
			if (value.empty())
				return nullptr;
			const auto texturePath = parentPath / value;
			if (!std::filesystem::is_regular_file(texturePath))
				return nullptr;
			return ResourceManager::GetInstance().Load<Texture>(value, texturePath.wstring(), false);
		};
		material->SetDiffuseMap(loadTexture("DiffuseFile"));
		material->SetSpecularMap(loadTexture("SpecularFile"));
		material->SetNormalMap(loadTexture("NormalFile"));

		auto& description = material->GetMaterialDesc();
		ReadColor(materialNode, "Ambient", description.ambient);
		ReadColor(materialNode, "Diffuse", description.diffuse);
		ReadColor(materialNode, "Specular", description.specular);
		ReadColor(materialNode, "Emissive", description.emissive);
		materials.push_back(std::move(material));
	}
	return true;
}

bool Model::ReadModel(const std::filesystem::path& filename)
{
	dx::BinaryReader reader(filename);
	if (!reader.IsOpen())
	{
		ReportModelError(filename, reader.Result().message);
		return false;
	}

	UINT boneCount = 0;
	if (!reader.Read(boneCount) || boneCount == 0 || boneCount > MaximumBones)
	{
		ReportModelError(filename, "invalid bone count");
		return false;
	}
	for (UINT index = 0; index < boneCount; ++index)
	{
		auto bone = std::make_shared<ModelBone>();
		std::string boneName;
		if (!reader.Read(bone->index) || !reader.ReadString(boneName, 32u * 1024u) ||
			!reader.Read(bone->parentIndex) || !reader.Read(bone->transform))
		{
			ReportModelError(filename, reader.Result().message);
			return false;
		}
		if (bone->index < 0 || static_cast<UINT>(bone->index) >= boneCount ||
			bone->parentIndex >= static_cast<int>(boneCount))
		{
			ReportModelError(filename, "bone hierarchy contains an invalid index");
			return false;
		}
		bone->name = Utils::StringToWString(boneName);
		bones.push_back(std::move(bone));
	}

	Vector3 minimum;
	Vector3 maximum;
	if (!reader.Read(minimum) || !reader.Read(maximum))
		return false;
	defaultBoundingBox = std::make_shared<Cube>();
	defaultBoundingBox->SetCube(minimum, maximum);

	UINT meshCount = 0;
	if (!reader.Read(meshCount) || meshCount == 0 || meshCount > MaximumMeshes)
	{
		ReportModelError(filename, "invalid mesh count");
		return false;
	}
	for (UINT meshIndex = 0; meshIndex < meshCount; ++meshIndex)
	{
		auto mesh = std::make_shared<ModelMesh>();
		std::string meshName;
		std::string materialName;
		UINT vertexCount = 0;
		UINT indexCount = 0;
		if (!reader.ReadString(meshName, 32u * 1024u) || !reader.Read(mesh->boneIndex) ||
			!reader.ReadString(materialName, 32u * 1024u) || !reader.Read(vertexCount) ||
			vertexCount == 0 || vertexCount > MaximumVerticesPerMesh)
		{
			ReportModelError(filename, "invalid mesh header");
			return false;
		}
		std::vector<ModelVertexType> vertices;
		if (!reader.ReadVector(vertices, vertexCount, MaximumVerticesPerMesh) || !reader.Read(indexCount) ||
			indexCount == 0 || indexCount > MaximumIndicesPerMesh || indexCount % 3 != 0)
		{
			ReportModelError(filename, "invalid vertex or index count");
			return false;
		}
		std::vector<UINT> indices;
		if (!reader.ReadVector(indices, indexCount, MaximumIndicesPerMesh) ||
			std::any_of(indices.begin(), indices.end(), [vertexCount](UINT value) { return value >= vertexCount; }))
		{
			ReportModelError(filename, "mesh index data is invalid");
			return false;
		}
		mesh->name = Utils::StringToWString(meshName);
		mesh->materialName = Utils::StringToWString(materialName);
		mesh->geometry->AddVertices(vertices);
		mesh->geometry->AddIndices(indices);
		mesh->CreateBuffers();
		meshes.push_back(std::move(mesh));
	}
	return true;
}

bool Model::ReadAnimation(const std::filesystem::path& filename, const std::wstring& clipName)
{
	dx::BinaryReader reader(filename);
	if (!reader.IsOpen())
		return false;
	auto animation = std::make_shared<ModelAnimation>();
	std::string animationName;
	if (!reader.ReadString(animationName, 32u * 1024u) || !reader.Read(animation->duration) ||
		!reader.Read(animation->frameRate) || !reader.Read(animation->frameCount) ||
		animation->frameCount == 0 || animation->frameCount > MaximumFrames)
	{
		ReportModelError(filename, "invalid animation header");
		return false;
	}
	animation->name = clipName.empty() ? Utils::StringToWString(animationName) : clipName;

	UINT keyframeCount = 0;
	if (!reader.Read(keyframeCount) || keyframeCount > MaximumBones)
		return false;
	for (UINT keyframeIndex = 0; keyframeIndex < keyframeCount; ++keyframeIndex)
	{
		auto keyframe = std::make_shared<ModelKeyframe>();
		std::string boneName;
		UINT frameCount = 0;
		if (!reader.ReadString(boneName, 32u * 1024u) || !reader.Read(frameCount) ||
			frameCount != animation->frameCount)
			return false;
		keyframe->boneName = Utils::StringToWString(boneName);
		if (!reader.ReadVector(keyframe->transforms, frameCount, MaximumFrames))
			return false;
		animation->keyframes[keyframe->boneName] = std::move(keyframe);
	}
	animations.push_back(std::move(animation));
	return true;
}

bool Model::ReadAsset(const dx::ModelAssetManifest& manifest)
{
	if (!ReadModel(manifest.meshPath))
		return false;
	if (!manifest.materialPath.empty())
		ReadMaterial(manifest.materialPath);
	for (const auto& animation : manifest.animations)
	{
		if (!ReadAnimation(animation.path, Utils::StringToWString(animation.name)))
		{
			ReportModelError(animation.path, "descriptor animation could not be loaded");
			return false;
		}
	}
	name = Utils::StringToWString(manifest.assetId);
	path = manifest.descriptorPath.wstring();
	BindCacheInfo();
	return true;
}

bool Model::CreateAnimationTexture()
{
	if (animations.empty() || bones.empty() || !Global::g_device)
		return false;

	const UINT boneCount = (std::min)(static_cast<UINT>(bones.size()),
		static_cast<UINT>(MAX_MODEL_TRANSFORMS));
	UINT maximumFrameCount = 1;
	for (const auto& animation : animations)
		if (animation)
			maximumFrameCount = (std::max)(maximumFrameCount,
				(std::min)(animation->frameCount, static_cast<UINT>(MAX_MODEL_KEYFRAMES)));

	std::vector<Matrix> bindLocals(boneCount, Matrix::Identity);
	for (UINT index = 0; index < boneCount; ++index)
	{
		const auto& bone = bones[index];
		if (bone->parentIndex >= 0 && static_cast<UINT>(bone->parentIndex) < boneCount)
			bindLocals[index] = bone->transform * bones[bone->parentIndex]->transform.Invert();
		else
			bindLocals[index] = bone->transform;
	}

	const std::size_t matricesPerClip = static_cast<std::size_t>(maximumFrameCount) * boneCount;
	std::vector<Matrix> staging(matricesPerClip * animations.size(), Matrix::Identity);
	for (UINT clipIndex = 0; clipIndex < animations.size(); ++clipIndex)
	{
		const auto& animation = animations[clipIndex];
		if (!animation || animation->frameCount == 0)
			continue;

		const UINT frameCount = (std::min)(animation->frameCount,
			static_cast<UINT>(MAX_MODEL_KEYFRAMES));
		for (UINT frameIndex = 0; frameIndex < maximumFrameCount; ++frameIndex)
		{
			const UINT sourceFrame = (std::min)(frameIndex, frameCount - 1u);
			std::vector<Matrix> globalTransforms(boneCount, Matrix::Identity);
			for (UINT boneIndex = 0; boneIndex < boneCount; ++boneIndex)
			{
				const auto& bone = bones[boneIndex];
				Matrix local = bindLocals[boneIndex];
				const auto keyframe = animation->GetKeyframe(bone->name);
				if (keyframe && sourceFrame < keyframe->transforms.size())
				{
					const auto& data = keyframe->transforms[sourceFrame];
					local = Matrix::CreateScale(data.scale) *
						Matrix::CreateFromQuaternion(data.rotation) *
						Matrix::CreateTranslation(data.translation);
				}

				const Matrix parent = bone->parentIndex >= 0 &&
					static_cast<UINT>(bone->parentIndex) < boneCount
					? globalTransforms[bone->parentIndex] : Matrix::Identity;
				globalTransforms[boneIndex] = local * parent;
				staging[(static_cast<std::size_t>(clipIndex) * maximumFrameCount + frameIndex) * boneCount + boneIndex] =
					bone->transform.Invert() * globalTransforms[boneIndex];
			}
		}
	}

	D3D11_TEXTURE2D_DESC textureDesc{};
	textureDesc.Width = boneCount * 4u;
	textureDesc.Height = maximumFrameCount;
	textureDesc.ArraySize = static_cast<UINT>(animations.size());
	textureDesc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	textureDesc.Usage = D3D11_USAGE_IMMUTABLE;
	textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	textureDesc.MipLevels = 1;
	textureDesc.SampleDesc.Count = 1;

	const UINT rowPitch = boneCount * sizeof(Matrix);
	const UINT slicePitch = rowPitch * maximumFrameCount;
	std::vector<D3D11_SUBRESOURCE_DATA> subresources(animations.size());
	for (UINT clipIndex = 0; clipIndex < animations.size(); ++clipIndex)
	{
		subresources[clipIndex].pSysMem = staging.data() +
			static_cast<std::size_t>(clipIndex) * matricesPerClip;
		subresources[clipIndex].SysMemPitch = rowPitch;
		subresources[clipIndex].SysMemSlicePitch = slicePitch;
	}

	if (FAILED(Global::g_device->CreateTexture2D(&textureDesc, subresources.data(), animationTexture.GetAddressOf())))
	{
		animationTexture.Reset();
		return false;
	}

	D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
	viewDesc.Format = textureDesc.Format;
	viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
	viewDesc.Texture2DArray.MipLevels = 1;
	viewDesc.Texture2DArray.ArraySize = textureDesc.ArraySize;
	if (FAILED(Global::g_device->CreateShaderResourceView(animationTexture.Get(), &viewDesc,
		animationTextureSRV.GetAddressOf())))
	{
		animationTexture.Reset();
		animationTextureSRV.Reset();
		return false;
	}
	return true;
}

ID3D11ShaderResourceView* Model::GetAnimationTransformSRV()
{
	if (!HasAnimation())
		return nullptr;
	if (!animationTextureAttempted)
	{
		animationTextureAttempted = true;
		if (!CreateAnimationTexture())
			ReportModelError(path, "animation transform palette could not be created");
	}
	return animationTextureSRV.Get();
}

std::shared_ptr<Material> Model::GetMaterialByName(const std::wstring& materialName)
{
	for (auto& material : materials)
		if (material->GetName() == materialName) return material;
	return nullptr;
}

std::shared_ptr<ModelMesh> Model::GetMeshByName(const std::wstring& meshName)
{
	for (auto& mesh : meshes)
		if (mesh->name == meshName) return mesh;
	return nullptr;
}

std::shared_ptr<ModelBone> Model::GetBoneByName(const std::wstring& boneName)
{
	for (auto& bone : bones)
		if (bone->name == boneName) return bone;
	return nullptr;
}

std::shared_ptr<ModelAnimation> Model::GetAnimationByName(const std::wstring& animationName)
{
	for (auto& animation : animations)
		if (animation->name == animationName) return animation;
	return nullptr;
}

std::shared_ptr<Cube> Model::GetBoundingBox()
{
	return defaultBoundingBox;
}

bool Model::Load(const std::wstring& requestedPath)
{
	materials.clear();
	bones.clear();
	meshes.clear();
	animations.clear();
	root = nullptr;
	defaultBoundingBox = nullptr;
	animationTexture.Reset();
	animationTextureSRV.Reset();
	animationTextureAttempted = false;

	std::filesystem::path source(requestedPath);
	if (IsAssetDescriptorPath(source))
	{
		const auto descriptor = ParseAssetDescriptor(source);
		return descriptor && ReadAsset(*descriptor);
	}

	auto descriptorPath = source;
	descriptorPath += L".asset.xml";
	if (std::filesystem::is_regular_file(descriptorPath))
	{
		const auto descriptor = ParseAssetDescriptor(descriptorPath);
		return descriptor && ReadAsset(*descriptor);
	}

	auto meshPath = source;
	meshPath += L".mesh";
	if (!ReadModel(meshPath))
		return false;
	auto materialPath = source;
	materialPath += L".xml";
	if (std::filesystem::is_regular_file(materialPath))
		ReadMaterial(materialPath);
	auto animationPath = source;
	animationPath += L".anim";
	if (std::filesystem::is_regular_file(animationPath))
		ReadAnimation(animationPath);
	path = requestedPath;
	name = source.filename().wstring();
	BindCacheInfo();
	return true;
}
