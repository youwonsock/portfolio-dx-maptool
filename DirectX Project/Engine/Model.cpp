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

bool ReadColor(tinyxml2::XMLElement* parent, const char* name, Color& color)
{
	if (auto* element = parent ? parent->FirstChildElement(name) : nullptr)
	{
		float values[4] = {color.x, color.y, color.z, color.w};
		const char* attributes[4] = {"R", "G", "B", "A"};
		for (int index = 0; index < 4; ++index)
		{
			if (element->Attribute(attributes[index]))
			{
				if (element->QueryFloatAttribute(attributes[index], &values[index]) != tinyxml2::XML_SUCCESS ||
					!std::isfinite(values[index]))
					return false;
			}
		}
		color = Color(values[0], values[1], values[2], values[3]);
	}
	return true;
}

bool IsAssetDescriptorPath(const std::filesystem::path& path)
{
	const auto filename = path.filename().wstring();
	return filename.size() >= 10 && filename.ends_with(L".asset.xml");
}

bool IsFinite(const Matrix& value)
{
	const float* elements = reinterpret_cast<const float*>(&value);
	for (int index = 0; index < 16; ++index)
		if (!std::isfinite(elements[index]))
			return false;
	return true;
}

bool IsFinite(const Vector2& value)
{
	return std::isfinite(value.x) && std::isfinite(value.y);
}

bool IsFinite(const Vector3& value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool IsFinite(const Vector4& value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) &&
		std::isfinite(value.z) && std::isfinite(value.w);
}
}

Model::Model() : ResourceBase(ResourceType::Model)
{
}

Model::~Model() = default;

bool Model::BindCacheInfo()
{
	for (const auto& mesh : meshes)
	{
		mesh->material = GetMaterialByName(mesh->materialName);
		if (!mesh->material)
		{
			ReportModelError(path, "mesh material binding is missing");
			return false;
		}
		if (mesh->boneIndex < 0 || static_cast<std::size_t>(mesh->boneIndex) >= bones.size())
		{
			ReportModelError(path, "mesh bone binding is invalid");
			return false;
		}
		mesh->bone = bones[mesh->boneIndex];
	}

	root = nullptr;
	for (const auto& bone : bones)
	{
		if (!bone)
			return false;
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
	// Reject parent cycles before any animation palette is generated.  A
	// malformed hierarchy with one otherwise valid root would otherwise be
	// accepted and produce order-dependent transforms at render time.
	for (std::size_t index = 0; index < bones.size(); ++index)
	{
		std::vector<bool> visited(bones.size(), false);
		int current = static_cast<int>(index);
		while (current >= 0)
		{
			if (static_cast<std::size_t>(current) >= bones.size() || visited[current])
				return false;
			visited[current] = true;
			current = bones[static_cast<std::size_t>(current)]->parentIndex;
		}
	}
	return root != nullptr;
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
		const auto materialName = ElementText(materialNode, "Name");
		if (materialName.empty() || std::any_of(materials.begin(), materials.end(),
			[&materialName](const auto& existing) {
				return existing && existing->GetName() == materialName;
			}))
			return false;
		material->SetName(materialName);
		const auto parentPath = filename.parent_path();
		auto loadTexture = [&](const char* elementName, bool required,
			bool& success) -> std::shared_ptr<Texture>
		{
			auto* element = materialNode->FirstChildElement(elementName);
			if (!element)
			{
				if (required) success = false;
				return nullptr;
			}
			const auto value = element->GetText() ? Utils::StringToWString(element->GetText()) : std::wstring{};
			if (value.empty())
			{
				// Specular and normal maps are optional.  The asset pipeline
				// writes an empty element for an omitted optional slot, which is
				// equivalent to leaving that element out of the material XML.
				if (required)
					success = false;
				return nullptr;
			}
			const auto texturePath = parentPath / value;
			if (!std::filesystem::is_regular_file(texturePath))
			{
				success = false;
				return nullptr;
			}
			auto texture = ResourceManager::GetInstance().Load<Texture>(value, texturePath.wstring(), false);
			if (!texture)
				success = false;
			return texture;
		};
		bool texturesValid = true;
		material->SetDiffuseMap(loadTexture("DiffuseFile", true, texturesValid));
		material->SetSpecularMap(loadTexture("SpecularFile", false, texturesValid));
		material->SetNormalMap(loadTexture("NormalFile", false, texturesValid));
		if (!texturesValid)
			return false;

		auto& description = material->GetMaterialDesc();
		if (!ReadColor(materialNode, "Ambient", description.ambient) ||
			!ReadColor(materialNode, "Diffuse", description.diffuse) ||
			!ReadColor(materialNode, "Specular", description.specular) ||
			!ReadColor(materialNode, "Emissive", description.emissive))
			return false;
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
	std::vector<bool> usedBoneIndices(boneCount, false);
	for (UINT index = 0; index < boneCount; ++index)
	{
		auto bone = std::make_shared<ModelBone>();
		std::string boneName;
		if (!reader.Read(bone->index) || !reader.ReadString(boneName, 32u * 1024u) ||
			!reader.Read(bone->parentIndex) || !reader.Read(bone->transform) ||
			!IsFinite(bone->transform))
		{
			ReportModelError(filename, reader.Result().message);
			return false;
		}
		if (bone->index != static_cast<int>(index) || boneName.empty() ||
			bone->index < 0 || static_cast<UINT>(bone->index) >= boneCount ||
			bone->parentIndex < -1 || bone->parentIndex >= static_cast<int>(boneCount))
		{
			ReportModelError(filename, "bone hierarchy contains an invalid index");
			return false;
		}
		if (usedBoneIndices[static_cast<size_t>(bone->index)])
		{
			ReportModelError(filename, "bone hierarchy contains a duplicate index");
			return false;
		}
		usedBoneIndices[static_cast<size_t>(bone->index)] = true;
		bone->name = Utils::StringToWString(boneName);
		bones.push_back(std::move(bone));
	}

	Vector3 minimum;
	Vector3 maximum;
	if (!reader.Read(minimum) || !reader.Read(maximum))
		return false;
	if (!IsFinite(minimum) || !IsFinite(maximum) || minimum.x > maximum.x ||
		minimum.y > maximum.y || minimum.z > maximum.z)
	{
		ReportModelError(filename, "model bounds are invalid");
		return false;
	}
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
		if (!reader.ReadString(meshName, 32u * 1024u) || meshName.empty() ||
			!reader.Read(mesh->boneIndex) ||
			!reader.ReadString(materialName, 32u * 1024u) || !reader.Read(vertexCount) ||
			materialName.empty() || vertexCount == 0 || vertexCount > MaximumVerticesPerMesh)
		{
			ReportModelError(filename, "invalid mesh header");
			return false;
		}
		std::vector<ModelVertexType> vertices;
		if (!reader.ReadVector(vertices, vertexCount, MaximumVerticesPerMesh) ||
			std::any_of(vertices.begin(), vertices.end(), [](const ModelVertexType& vertex)
			{
				return !IsFinite(vertex.position) || !IsFinite(vertex.normal) ||
					!IsFinite(vertex.uv) || !IsFinite(vertex.tangent) ||
					!IsFinite(vertex.blendIndices) || !IsFinite(vertex.blendWeights);
			}) ||
			!reader.Read(indexCount) ||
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
		if (!mesh->InitBuffers())
			return false;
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
	if (!reader.ReadString(animationName, 32u * 1024u) || animationName.empty() ||
		!reader.Read(animation->duration) ||
		!reader.Read(animation->frameRate) || !reader.Read(animation->frameCount) ||
		!std::isfinite(animation->duration) || animation->duration < 0.0f ||
		!std::isfinite(animation->frameRate) || animation->frameRate <= 0.0f ||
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
		if (boneName.empty())
			return false;
		keyframe->boneName = Utils::StringToWString(boneName);
		if (animation->keyframes.contains(keyframe->boneName))
			return false;
		if (!reader.ReadVector(keyframe->transforms, frameCount, MaximumFrames))
			return false;
		for (const auto& transform : keyframe->transforms)
		{
			if (!std::isfinite(transform.time) || !IsFinite(transform.scale) ||
				!IsFinite(transform.translation) ||
				!std::isfinite(transform.rotation.x) || !std::isfinite(transform.rotation.y) ||
				!std::isfinite(transform.rotation.z) || !std::isfinite(transform.rotation.w))
				return false;
		}
		animation->keyframes[keyframe->boneName] = std::move(keyframe);
	}
	animations.push_back(std::move(animation));
	return true;
}

bool Model::ReadAsset(const dx::ModelAssetManifest& manifest)
{
	if (!ReadModel(manifest.meshPath))
		return false;
	if (!manifest.materialPath.empty() && !ReadMaterial(manifest.materialPath))
		return false;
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
	if (!BindCacheInfo())
		return false;
	if (!animations.empty() && !CreateAnimationTexture())
	{
		ReportModelError(path, "animation transform palette could not be created");
		return false;
	}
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
	if (matricesPerClip == 0 || animations.size() > (std::numeric_limits<std::size_t>::max)() / matricesPerClip)
		return false;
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
		animationTextureSRV.Reset();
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
	if (requestedPath.empty())
		return false;
	materials.clear();
	bones.clear();
	meshes.clear();
	animations.clear();
	root = nullptr;
	defaultBoundingBox = nullptr;
	animationTexture.Reset();
	animationTextureSRV.Reset();

	std::filesystem::path source(requestedPath);
	if (IsAssetDescriptorPath(source))
	{
		const auto descriptor = ParseAssetDescriptor(source);
		return descriptor && ReadAsset(*descriptor);
	}

	auto descriptorPath = source;
	descriptorPath += L".asset.xml";
	if (!IsAssetDescriptorPath(source) && !std::filesystem::is_regular_file(descriptorPath))
		return false;
	const auto descriptor = ParseAssetDescriptor(IsAssetDescriptorPath(source) ? source : descriptorPath);
	return descriptor && ReadAsset(*descriptor);
}

bool Model::LoadLegacy(const std::wstring& requestedPath)
{
	if (requestedPath.empty())
		return false;
	materials.clear();
	bones.clear();
	meshes.clear();
	animations.clear();
	root = nullptr;
	defaultBoundingBox = nullptr;
	animationTexture.Reset();
	animationTextureSRV.Reset();

	const std::filesystem::path source(requestedPath);
	auto meshPath = source;
	meshPath += L".mesh";
	if (!ReadModel(meshPath))
		return false;
	auto materialPath = source;
	materialPath += L".xml";
	if (!std::filesystem::is_regular_file(materialPath) || !ReadMaterial(materialPath))
		return false;
	auto animationPath = source;
	animationPath += L".anim";
	if (std::filesystem::is_regular_file(animationPath) && !ReadAnimation(animationPath))
		return false;
	path = requestedPath;
	name = source.filename().wstring();
	if (!BindCacheInfo())
		return false;
	return animations.empty() || CreateAnimationTexture();
}
