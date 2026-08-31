#include "AssetPipeline.h"

#include "DXCore/BinaryIO.h"
#include "DXCore/ModelAssetManifest.h"

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <numeric>
#include <sstream>
#include <string_view>
#include <optional>
#include <unordered_map>
#include <utility>

namespace dx::assets
{
namespace
{
constexpr unsigned int CommonImportFlags = static_cast<unsigned int>(
    aiProcess_MakeLeftHanded |
    aiProcess_FlipWindingOrder |
    aiProcess_FlipUVs |
    aiProcess_Triangulate |
    aiProcess_JoinIdenticalVertices |
    aiProcess_CalcTangentSpace |
    aiProcess_ValidateDataStructure |
    aiProcess_GenBoundingBoxes);

constexpr unsigned int StaticImportFlags = CommonImportFlags | aiProcess_OptimizeMeshes;

constexpr float OutputFrameRate = 30.0f;
constexpr std::size_t MaximumRuntimeBones = 250;
constexpr std::uint32_t MaximumRuntimeFrames = 500;

bool HasSkinningOrAnimation(const aiScene& scene)
{
    if (scene.mNumAnimations > 0)
        return true;
    for (unsigned int index = 0; index < scene.mNumMeshes; ++index)
        if (scene.mMeshes[index] && scene.mMeshes[index]->mNumBones > 0)
            return true;
    return false;
}

struct Float2 { float x = 0; float y = 0; };
struct Float3 { float x = 0; float y = 0; float z = 0; };
struct Float4 { float x = 0; float y = 0; float z = 0; float w = 0; };

struct RuntimeVertex
{
    Float3 position;
    Float3 normal;
    Float2 uv;
    Float3 tangent;
    Float4 blendIndices;
    Float4 blendWeights;
};
static_assert(sizeof(RuntimeVertex) == 76);

struct RuntimeKey
{
    float time = 0;
    Float3 scale{1, 1, 1};
    Float4 rotation{0, 0, 0, 1};
    Float3 translation;
};
static_assert(sizeof(RuntimeKey) == 44);

struct RuntimeBone
{
    std::string name;
    std::int32_t index = -1;
    std::int32_t parent = -1;
    std::array<float, 16> transform{};
    std::array<float, 16> bindLocal{};
    const aiNode* sourceNode = nullptr;
};

struct RuntimeMesh
{
    std::string name;
    std::int32_t boneIndex = -1;
    std::string materialName;
    std::vector<RuntimeVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct RuntimeMaterial
{
    std::string name;
    std::string diffuseFile;
    std::string specularFile;
    std::string normalFile;
    std::array<float, 4> ambient{0, 0, 0, 1};
    std::array<float, 4> diffuse{1, 1, 1, 1};
    std::array<float, 4> specular{0, 0, 0, 1};
    std::array<float, 4> emissive{0, 0, 0, 1};
};

struct RuntimeClip
{
    ImportedClipSummary summary;
    std::vector<std::pair<std::string, std::vector<RuntimeKey>>> tracks;
};

struct ImportedModel
{
    std::vector<RuntimeBone> bones;
    std::vector<RuntimeMesh> meshes;
    std::vector<RuntimeMaterial> materials;
    std::unordered_map<std::string, std::int32_t> boneByName;
    Float3 boundsMin{(std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)()};
    Float3 boundsMax{(std::numeric_limits<float>::lowest)(), (std::numeric_limits<float>::lowest)(), (std::numeric_limits<float>::lowest)()};
    Float2 uvMin{(std::numeric_limits<float>::max)(), (std::numeric_limits<float>::max)()};
    Float2 uvMax{(std::numeric_limits<float>::lowest)(), (std::numeric_limits<float>::lowest)()};
    float minimumNormalLength = (std::numeric_limits<float>::max)();
    float minimumTangentLength = (std::numeric_limits<float>::max)();
    float minimumWindingDot = (std::numeric_limits<float>::max)();
    bool preferBindPoseForMissingChannels = false;
};

AssetImportResult Failure(AssetImportError error, std::string message)
{
    AssetImportResult result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

std::string PathUtf8(const std::filesystem::path& path)
{
    const auto value = path.u8string();
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}

bool IsSafeIdentifier(const std::string& value)
{
    if (value.empty() || value.size() > 128)
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) || character == '_' || character == '-' || character == '.';
    });
}

std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

std::string SanitizeIdentifier(std::string value, std::string fallback)
{
    std::string result;
    result.reserve(value.size());
    for (const unsigned char character : value)
        if (std::isalnum(character) || character == '_' || character == '-' || character == '.')
            result.push_back(static_cast<char>(character));

    if (result.empty() || result == "." || result == "..")
        result = std::move(fallback);
    if (result.size() > 128)
        result.resize(128);
    return result;
}

std::string UniqueIdentifier(std::string candidate, const std::vector<std::string>& existing)
{
    candidate = SanitizeIdentifier(std::move(candidate), "Animation");
    const auto isUsed = [&existing](const std::string& value) {
        const auto lowered = LowerAscii(value);
        return std::any_of(existing.begin(), existing.end(), [&lowered](const std::string& item) {
            return LowerAscii(item) == lowered;
        });
    };
    if (!isUsed(candidate))
        return candidate;

    for (std::uint32_t suffix = 2; suffix < 10'000; ++suffix)
    {
        const std::string suffixText = "_" + std::to_string(suffix);
        const std::size_t baseLength = 128 > suffixText.size() ? 128 - suffixText.size() : 1;
        std::string unique = candidate.substr(0, (std::min)(candidate.size(), baseLength)) + suffixText;
        if (!isUsed(unique))
            return unique;
    }
    return candidate.substr(0, 128);
}

std::string XmlEscape(const std::string& value)
{
    std::string result;
    result.reserve(value.size());
    for (const char character : value)
    {
        switch (character)
        {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '\"': result += "&quot;"; break;
        case '\'': result += "&apos;"; break;
        default: result += character; break;
        }
    }
    return result;
}

std::array<float, 16> ToRuntimeMatrix(const aiMatrix4x4& matrix)
{
    return {
        matrix.a1, matrix.b1, matrix.c1, matrix.d1,
        matrix.a2, matrix.b2, matrix.c2, matrix.d2,
        matrix.a3, matrix.b3, matrix.c3, matrix.d3,
        matrix.a4, matrix.b4, matrix.c4, matrix.d4};
}

aiMatrix4x4 FromRuntimeMatrix(const std::array<float, 16>& matrix)
{
    aiMatrix4x4 result;
    result.a1 = matrix[0]; result.b1 = matrix[1]; result.c1 = matrix[2]; result.d1 = matrix[3];
    result.a2 = matrix[4]; result.b2 = matrix[5]; result.c2 = matrix[6]; result.d2 = matrix[7];
    result.a3 = matrix[8]; result.b3 = matrix[9]; result.c3 = matrix[10]; result.d3 = matrix[11];
    result.a4 = matrix[12]; result.b4 = matrix[13]; result.c4 = matrix[14]; result.d4 = matrix[15];
    return result;
}

std::array<float, 16> MultiplyRuntimeMatrices(const std::array<float, 16>& left,
                                              const std::array<float, 16>& right)
{
    std::array<float, 16> output{};
    for (std::size_t row = 0; row < 4; ++row)
        for (std::size_t column = 0; column < 4; ++column)
            for (std::size_t k = 0; k < 4; ++k)
                output[row * 4 + column] += left[row * 4 + k] * right[k * 4 + column];
    return output;
}

void CollectBones(const aiNode* node, std::int32_t parent, ImportedModel& model,
                  const std::array<float, 16>& parentTransform)
{
    RuntimeBone bone;
    bone.name = node->mName.C_Str();
    bone.index = static_cast<std::int32_t>(model.bones.size());
    bone.parent = parent;
    bone.sourceNode = node;
    bone.bindLocal = ToRuntimeMatrix(node->mTransformation);
    bone.transform = MultiplyRuntimeMatrices(ToRuntimeMatrix(node->mTransformation), parentTransform);
    model.boneByName[bone.name] = bone.index;
    model.bones.push_back(bone);

    for (unsigned int i = 0; i < node->mNumChildren; ++i)
        CollectBones(node->mChildren[i], bone.index, model, bone.transform);
}

bool ReadRuntimeSkeleton(const std::filesystem::path& meshPath, ImportedModel& model,
                         std::string& error)
{
    dx::BinaryReader reader(meshPath);
    if (!reader.IsOpen())
    {
        error = "runtime mesh could not be opened: " + meshPath.string();
        return false;
    }

    std::uint32_t boneCount = 0;
    if (!reader.Read(boneCount) || boneCount == 0 || boneCount > MaximumRuntimeBones)
    {
        error = "runtime mesh contains an invalid bone count";
        return false;
    }

    model.bones.reserve(boneCount);
    for (std::uint32_t index = 0; index < boneCount; ++index)
    {
        RuntimeBone bone;
        std::string name;
        if (!reader.Read(bone.index) || !reader.ReadString(name, 32u * 1024u) ||
            !reader.Read(bone.parent) || !reader.Read(bone.transform))
        {
            error = "runtime mesh contains an invalid bone record";
            return false;
        }
        if (bone.index != static_cast<std::int32_t>(index) || name.empty() ||
            bone.parent < -1 || bone.parent >= static_cast<std::int32_t>(boneCount))
        {
            error = "runtime mesh bone indices are invalid";
            return false;
        }
        bone.name = std::move(name);
        if (!model.boneByName.emplace(bone.name, bone.index).second)
        {
            error = "runtime mesh contains duplicate bone names: " + bone.name;
            return false;
        }
        model.bones.push_back(std::move(bone));
    }

    for (auto& bone : model.bones)
    {
        if (bone.parent < 0)
        {
            bone.bindLocal = bone.transform;
            continue;
        }

        aiMatrix4x4 global = FromRuntimeMatrix(bone.transform);
        aiMatrix4x4 inverseParent = FromRuntimeMatrix(model.bones[bone.parent].transform);
        inverseParent.Inverse();
        // Runtime globals are local * parent. After converting back to
        // Assimp's column-style matrices, that product is parent * local.
        bone.bindLocal = ToRuntimeMatrix(inverseParent * global);
    }
    model.preferBindPoseForMissingChannels = true;
    return true;
}

bool IsAssimpFbxHelperNode(const std::string& name)
{
    return name.find("_$AssimpFbx$_") != std::string::npos;
}

bool ValidateAnimationSkeleton(const ImportedModel& target, const aiScene& scene,
                               std::uint32_t animationIndex, std::string& error)
{
    if (!scene.mRootNode || animationIndex >= scene.mNumAnimations ||
        !scene.mAnimations[animationIndex])
    {
        error = "selected FBX animation index is invalid";
        return false;
    }

    ImportedModel source;
    const auto identity = std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0,
                                                 0, 0, 1, 0, 0, 0, 0, 1};
    CollectBones(scene.mRootNode, -1, source, identity);
    if (source.boneByName.size() != source.bones.size())
    {
        error = "animation FBX contains duplicate hierarchy node names";
        return false;
    }

    const auto effectiveTargetParent = [&target, &source](const RuntimeBone& targetBone)
    {
        auto parent = targetBone.parent;
        while (parent >= 0)
        {
            const auto& parentBone = target.bones[parent];
            if (source.boneByName.contains(parentBone.name))
                return parentBone.name;
            parent = parentBone.parent;
        }
        return std::string{};
    };
    const auto effectiveSourceParent = [&target, &source](const RuntimeBone& sourceBone)
    {
        auto parent = sourceBone.parent;
        while (parent >= 0)
        {
            const auto& parentBone = source.bones[parent];
            if (target.boneByName.contains(parentBone.name))
                return parentBone.name;
            parent = parentBone.parent;
        }
        return std::string{};
    };

    bool matchedTargetBone = false;
    for (const auto& targetBone : target.bones)
    {
        const auto sourceIndex = source.boneByName.find(targetBone.name);
        if (sourceIndex == source.boneByName.end())
            continue;
		matchedTargetBone = true;

        const auto& sourceBone = source.bones[sourceIndex->second];
        const std::string targetParent = effectiveTargetParent(targetBone);
        const std::string sourceParent = effectiveSourceParent(sourceBone);
        if (targetParent != sourceParent)
        {
            error = "animation FBX parent hierarchy does not match at bone: " + targetBone.name;
            return false;
        }
    }
    if (!matchedTargetBone)
    {
        error = "animation FBX does not contain any target skeleton bones";
        return false;
    }

    for (const auto& sourceBone : source.bones)
    {
        if (!target.boneByName.contains(sourceBone.name) && !IsAssimpFbxHelperNode(sourceBone.name))
        {
            error = "animation FBX contains a source-only non-helper hierarchy node: " + sourceBone.name;
            return false;
        }
    }

    return true;
}

void ExpandBounds(ImportedModel& model, const aiVector3D& point)
{
    model.boundsMin.x = (std::min)(model.boundsMin.x, point.x);
    model.boundsMin.y = (std::min)(model.boundsMin.y, point.y);
    model.boundsMin.z = (std::min)(model.boundsMin.z, point.z);
    model.boundsMax.x = (std::max)(model.boundsMax.x, point.x);
    model.boundsMax.y = (std::max)(model.boundsMax.y, point.y);
    model.boundsMax.z = (std::max)(model.boundsMax.z, point.z);
}

float Length(const aiVector3D& value)
{
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}

bool BuildWeights(const aiMesh& source, RuntimeMesh& destination, const ImportedModel& model,
                  std::uint32_t& maximumInfluences, std::vector<std::string>& diagnostics,
                  std::string& error)
{
    using Influence = std::pair<std::int32_t, float>;
    std::vector<std::vector<Influence>> influences(source.mNumVertices);
    for (unsigned int boneIndex = 0; boneIndex < source.mNumBones; ++boneIndex)
    {
        const auto* sourceBone = source.mBones[boneIndex];
        const auto found = model.boneByName.find(sourceBone->mName.C_Str());
        if (found == model.boneByName.end())
        {
            error = "skin references a bone that is absent from the node hierarchy: " + std::string(sourceBone->mName.C_Str());
            return false;
        }
        for (unsigned int weightIndex = 0; weightIndex < sourceBone->mNumWeights; ++weightIndex)
        {
            const auto& weight = sourceBone->mWeights[weightIndex];
            if (weight.mVertexId >= influences.size())
            {
                error = "skin contains an out-of-range vertex weight";
                return false;
            }
            if (std::isfinite(weight.mWeight) && weight.mWeight > 0.0f)
                influences[weight.mVertexId].emplace_back(found->second, weight.mWeight);
        }
    }

    bool truncated = false;
    for (std::size_t vertexIndex = 0; vertexIndex < influences.size(); ++vertexIndex)
    {
        auto& vertexInfluences = influences[vertexIndex];
        std::sort(vertexInfluences.begin(), vertexInfluences.end(),
                  [](const Influence& left, const Influence& right) { return left.second > right.second; });
        maximumInfluences = (std::max)(maximumInfluences,
            static_cast<std::uint32_t>((std::min<std::size_t>)(vertexInfluences.size(), 4)));
        if (vertexInfluences.size() > 4)
        {
            vertexInfluences.resize(4);
            truncated = true;
        }
        const float total = std::accumulate(vertexInfluences.begin(), vertexInfluences.end(), 0.0f,
            [](float sum, const Influence& influence) { return sum + influence.second; });
        if (!vertexInfluences.empty() && total <= 0.0f)
        {
            error = "skin weights cannot be normalized";
            return false;
        }

        float* indices[] = {&destination.vertices[vertexIndex].blendIndices.x,
                            &destination.vertices[vertexIndex].blendIndices.y,
                            &destination.vertices[vertexIndex].blendIndices.z,
                            &destination.vertices[vertexIndex].blendIndices.w};
        float* weights[] = {&destination.vertices[vertexIndex].blendWeights.x,
                            &destination.vertices[vertexIndex].blendWeights.y,
                            &destination.vertices[vertexIndex].blendWeights.z,
                            &destination.vertices[vertexIndex].blendWeights.w};
        for (std::size_t influenceIndex = 0; influenceIndex < vertexInfluences.size(); ++influenceIndex)
        {
            *indices[influenceIndex] = static_cast<float>(vertexInfluences[influenceIndex].first);
            *weights[influenceIndex] = vertexInfluences[influenceIndex].second / total;
        }
    }
    if (truncated)
        diagnostics.emplace_back("vertices with more than four influences were reduced to the strongest four and renormalized");
    return true;
}

bool CollectMeshes(const aiScene& scene, const aiNode* node, const aiMatrix4x4& parentTransform,
                   bool bakeNodeTransforms, ImportedModel& model, std::uint32_t& maximumInfluences,
                   std::vector<std::string>& diagnostics, std::string& error)
{
    const aiMatrix4x4 globalTransform = parentTransform * node->mTransformation;
    aiMatrix3x3 normalTransform(globalTransform);
    normalTransform.Inverse().Transpose();
    const aiMatrix3x3 tangentTransform(globalTransform);
    const auto nodeBone = model.boneByName.find(node->mName.C_Str());
    if (nodeBone == model.boneByName.end())
    {
        error = "mesh node was not registered in the hierarchy";
        return false;
    }

    for (unsigned int nodeMeshIndex = 0; nodeMeshIndex < node->mNumMeshes; ++nodeMeshIndex)
    {
        const auto sceneMeshIndex = node->mMeshes[nodeMeshIndex];
        if (sceneMeshIndex >= scene.mNumMeshes || !scene.mMeshes[sceneMeshIndex])
        {
            error = "node references an invalid mesh index";
            return false;
        }
        const auto& source = *scene.mMeshes[sceneMeshIndex];
        if (source.mNumVertices == 0 || !source.mVertices || !source.HasNormals() ||
            !source.HasTextureCoords(0) || !source.HasTangentsAndBitangents())
        {
            error = "mesh must provide vertices, UV0, normals, and tangent data";
            return false;
        }
        if (source.mMaterialIndex >= scene.mNumMaterials)
        {
            error = "mesh references an invalid material";
            return false;
        }

        RuntimeMesh mesh;
        mesh.name = source.mName.length > 0 ? source.mName.C_Str() : node->mName.C_Str();
        if (node->mNumMeshes > 1)
            mesh.name += "_" + std::to_string(nodeMeshIndex);
        mesh.boneIndex = nodeBone->second;
        mesh.materialName = scene.mMaterials[source.mMaterialIndex]->GetName().C_Str();
        if (mesh.materialName.empty()) mesh.materialName = "Material_" + std::to_string(source.mMaterialIndex);
        mesh.vertices.resize(source.mNumVertices);

        for (unsigned int vertexIndex = 0; vertexIndex < source.mNumVertices; ++vertexIndex)
        {
            auto& vertex = mesh.vertices[vertexIndex];
            aiVector3D position = source.mVertices[vertexIndex];
            aiVector3D normal = source.mNormals[vertexIndex];
            const auto& uv = source.mTextureCoords[0][vertexIndex];
            aiVector3D tangent = source.mTangents[vertexIndex];
            if (bakeNodeTransforms)
            {
                position *= globalTransform;
                normal = normalTransform * normal;
                tangent = tangentTransform * tangent;
                normal.Normalize();
                tangent.Normalize();
            }
            ExpandBounds(model, position);
            vertex.position = {position.x, position.y, position.z};
            vertex.normal = {normal.x, normal.y, normal.z};
            vertex.uv = {uv.x, uv.y};
            vertex.tangent = {tangent.x, tangent.y, tangent.z};
            model.uvMin.x = (std::min)(model.uvMin.x, uv.x);
            model.uvMin.y = (std::min)(model.uvMin.y, uv.y);
            model.uvMax.x = (std::max)(model.uvMax.x, uv.x);
            model.uvMax.y = (std::max)(model.uvMax.y, uv.y);
            model.minimumNormalLength = (std::min)(model.minimumNormalLength, Length(normal));
            model.minimumTangentLength = (std::min)(model.minimumTangentLength, Length(tangent));
        }

        for (unsigned int faceIndex = 0; faceIndex < source.mNumFaces; ++faceIndex)
        {
            const auto& face = source.mFaces[faceIndex];
            if (face.mNumIndices != 3)
            {
                error = "triangulation produced a non-triangle face";
                return false;
            }
            for (unsigned int index = 0; index < 3; ++index)
            {
                if (face.mIndices[index] >= source.mNumVertices)
                {
                    error = "mesh contains an out-of-range index";
                    return false;
                }
                mesh.indices.push_back(face.mIndices[index]);
            }
            const auto& pointA = mesh.vertices[face.mIndices[0]].position;
            const auto& pointB = mesh.vertices[face.mIndices[1]].position;
            const auto& pointC = mesh.vertices[face.mIndices[2]].position;
            const aiVector3D edgeA(pointB.x - pointA.x, pointB.y - pointA.y, pointB.z - pointA.z);
            const aiVector3D edgeB(pointC.x - pointA.x, pointC.y - pointA.y, pointC.z - pointA.z);
            const auto geometricNormal = edgeA ^ edgeB;
            const auto& runtimeNormal = mesh.vertices[face.mIndices[0]].normal;
            model.minimumWindingDot = (std::min)(model.minimumWindingDot,
                geometricNormal.x * runtimeNormal.x + geometricNormal.y * runtimeNormal.y +
                geometricNormal.z * runtimeNormal.z);
        }

        if (!BuildWeights(source, mesh, model, maximumInfluences, diagnostics, error))
            return false;
        model.meshes.push_back(std::move(mesh));
    }

    for (unsigned int child = 0; child < node->mNumChildren; ++child)
        if (!CollectMeshes(scene, node->mChildren[child], globalTransform, bakeNodeTransforms, model,
                           maximumInfluences, diagnostics, error)) return false;
    return true;
}

std::array<float, 4> MaterialColor(const aiMaterial& material, const char* key,
                                   unsigned int type, unsigned int index,
                                   std::array<float, 4> fallback)
{
    aiColor4D color;
    if (aiGetMaterialColor(&material, key, type, index, &color) == AI_SUCCESS)
        return {color.r, color.g, color.b, color.a};
    return fallback;
}

std::string TextureTypeName(aiTextureType type)
{
    switch (type)
    {
    case aiTextureType_DIFFUSE: return "diffuse";
    // FBX files exported by Unreal and other PBR tools commonly use the
    // explicit BaseColor slot.  The runtime material model exposes this as
    // its diffuse/albedo input, so keep the generated filename compatible
    // with the legacy diffuse slot.
    case aiTextureType_BASE_COLOR: return "diffuse";
    case aiTextureType_SPECULAR: return "specular";
    case aiTextureType_NORMALS: return "normal";
    case aiTextureType_HEIGHT: return "height";
    default: return "texture";
    }
}

std::string TextureSlotKey(std::uint32_t materialIndex, aiTextureType type)
{
    return std::to_string(materialIndex) + ":" + std::to_string(static_cast<unsigned int>(type));
}

bool ReadTextureReference(const aiMaterial& material, aiTextureType type, std::string& stored)
{
    aiString textureName;
    if (material.GetTexture(type, 0, &textureName) != AI_SUCCESS || textureName.length == 0)
        return false;
    stored = textureName.C_Str();
    return !stored.empty();
}

bool ReadDiffuseTextureReference(const aiMaterial& material, aiTextureType& type,
                                std::string& stored)
{
    type = aiTextureType_DIFFUSE;
    if (ReadTextureReference(material, type, stored))
        return true;

    type = aiTextureType_BASE_COLOR;
    return ReadTextureReference(material, type, stored);
}

std::string NormalizeTextureReference(std::string value)
{
    std::replace(value.begin(), value.end(), '\\', '/');
    while (value.starts_with("./"))
        value.erase(0, 2);
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

bool EmbeddedTextureMatches(const std::string& reference, const aiTexture& texture)
{
    const auto normalizedReference = NormalizeTextureReference(reference);
    const auto normalizedFilename = NormalizeTextureReference(texture.mFilename.C_Str());
    if (normalizedReference.empty() || normalizedFilename.empty())
        return false;
    if (normalizedReference == normalizedFilename)
        return true;

    const auto referenceSlash = normalizedReference.find_last_of('/');
    const auto filenameSlash = normalizedFilename.find_last_of('/');
    const auto referenceName = referenceSlash == std::string::npos
        ? normalizedReference : normalizedReference.substr(referenceSlash + 1);
    const auto filenameName = filenameSlash == std::string::npos
        ? normalizedFilename : normalizedFilename.substr(filenameSlash + 1);
    return !referenceName.empty() && referenceName == filenameName;
}

std::filesystem::path ResolveExternalTexturePath(const std::string& stored,
                                                 const std::filesystem::path& meshFile)
{
    std::filesystem::path source = std::filesystem::path(stored);
    if (source.is_relative())
        source = meshFile.parent_path() / source;

    std::error_code error;
    if (std::filesystem::is_regular_file(source, error))
        return source;

    source = meshFile.parent_path() / std::filesystem::path(stored).filename();
    error.clear();
    return std::filesystem::is_regular_file(source, error) ? source : std::filesystem::path{};
}

bool ParseEmbeddedTextureIndex(const std::string& stored, std::uint32_t& index)
{
    if (stored.size() < 2 || stored.front() != '*')
        return false;
    const auto* begin = stored.data() + 1;
    const auto* end = stored.data() + stored.size();
    const auto parsed = std::from_chars(begin, end, index);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::string EmbeddedTextureExtension(const aiTexture& texture)
{
    std::string hint = LowerAscii(texture.achFormatHint);
    if (hint.empty())
        return {};
    if (hint.front() == '.')
        hint.erase(hint.begin());

    if (hint == "jpeg")
        hint = "jpg";
    static constexpr std::array<std::string_view, 9> supported{
        "png", "jpg", "tga", "bmp", "dds", "tif", "tiff", "webp", "ktx"};
    if (std::find(supported.begin(), supported.end(), hint) == supported.end())
        return {};
    return "." + hint;
}

bool WriteEmbeddedTexture(const aiTexture& texture, const std::filesystem::path& output,
                          std::string& error)
{
    if (texture.mHeight != 0 || texture.mWidth == 0 || !texture.pcData)
    {
        error = "embedded texture is uncompressed or empty; only compressed image bytes are supported";
        return false;
    }

    BinaryWriter writer(output);
    if (!writer.IsOpen() || !writer.WriteBytes(texture.pcData, texture.mWidth) || !writer.Flush())
    {
        error = writer.Result().message;
        return false;
    }
    return true;
}

using EmbeddedTextureFallbacks = std::unordered_map<std::string, std::uint32_t>;

EmbeddedTextureFallbacks BuildEmbeddedTextureFallbacks(
    const aiScene& scene, const std::filesystem::path& meshFile,
    std::vector<std::string>& diagnostics)
{
    struct UnresolvedSlot
    {
        std::string key;
        std::string stored;
    };
    std::vector<UnresolvedSlot> unresolved;

    for (unsigned int materialIndex = 0; materialIndex < scene.mNumMaterials; ++materialIndex)
    {
        const auto* material = scene.mMaterials[materialIndex];
        if (!material)
            continue;

        const std::array<aiTextureType, 4> primaryTypes{
            aiTextureType_DIFFUSE, aiTextureType_BASE_COLOR,
            aiTextureType_SPECULAR, aiTextureType_NORMALS};
        for (const auto type : primaryTypes)
        {
            std::string stored;
            if (!ReadTextureReference(*material, type, stored))
                continue;
            if (!stored.empty() && stored.front() == '*')
                continue;
            if (!ResolveExternalTexturePath(stored, meshFile).empty())
                continue;
            unresolved.push_back({TextureSlotKey(materialIndex, type), std::move(stored)});
        }

        std::string normalReference;
        const bool hasNormalReference = ReadTextureReference(*material, aiTextureType_NORMALS, normalReference);
        if (!hasNormalReference)
        {
            std::string stored;
            if (ReadTextureReference(*material, aiTextureType_HEIGHT, stored) &&
                (stored.empty() || stored.front() != '*') &&
                ResolveExternalTexturePath(stored, meshFile).empty())
            {
                unresolved.push_back({TextureSlotKey(materialIndex, aiTextureType_HEIGHT), std::move(stored)});
            }
        }
    }

    EmbeddedTextureFallbacks fallbacks;
    std::vector<UnresolvedSlot> orderFallbacks;
    orderFallbacks.reserve(unresolved.size());
    for (const auto& slot : unresolved)
    {
        std::uint32_t matchingIndex = 0;
        std::size_t matchingCount = 0;
        for (unsigned int textureIndex = 0; textureIndex < scene.mNumTextures; ++textureIndex)
        {
            const auto* texture = scene.mTextures[textureIndex];
            if (texture && EmbeddedTextureMatches(slot.stored, *texture))
            {
                matchingIndex = textureIndex;
                ++matchingCount;
            }
        }
        if (matchingCount == 1)
            fallbacks.emplace(slot.key, matchingIndex);
        else
            orderFallbacks.push_back(slot);
    }

    if (orderFallbacks.empty())
    {
        if (!fallbacks.empty())
            diagnostics.emplace_back(
                "resolved " + std::to_string(fallbacks.size()) +
                " unresolved material texture slots by embedded filename");
        return fallbacks;
    }
    if (scene.mNumTextures != orderFallbacks.size())
    {
        diagnostics.emplace_back(
            "embedded texture fallback was not assigned: " + std::to_string(orderFallbacks.size()) +
            " unresolved material slots but the FBX contains " + std::to_string(scene.mNumTextures) +
            " embedded textures");
        return fallbacks;
    }

    for (std::size_t index = 0; index < orderFallbacks.size(); ++index)
        fallbacks.emplace(orderFallbacks[index].key, static_cast<std::uint32_t>(index));
    diagnostics.emplace_back(
        "resolved " + std::to_string(orderFallbacks.size()) +
        " unresolved material texture slots from embedded FBX textures by material slot order");
    return fallbacks;
}

std::string CopyTexture(const aiScene& scene, const aiMaterial& material, aiTextureType type,
                        std::uint32_t materialIndex, const std::filesystem::path& meshFile,
                        const std::filesystem::path& staging,
                        const EmbeddedTextureFallbacks& fallbacks,
                        std::unordered_map<std::uint32_t, std::string>& embeddedOutputs,
                        std::vector<std::string>& diagnostics)
{
    std::string stored;
    if (!ReadTextureReference(material, type, stored))
        return {};

    std::uint32_t embeddedIndex = 0;
    bool hasEmbeddedIndex = false;
    if (!stored.empty() && stored.front() == '*')
    {
        hasEmbeddedIndex = ParseEmbeddedTextureIndex(stored, embeddedIndex);
        if (!hasEmbeddedIndex)
        {
            diagnostics.emplace_back("invalid embedded texture reference: " + stored);
            return {};
        }
    }
    else
    {
        const auto source = ResolveExternalTexturePath(stored, meshFile);
        if (!source.empty())
        {
            std::error_code error;
            const auto filename = std::to_string(materialIndex) + "_" + source.filename().string();
            std::filesystem::copy_file(source, staging / filename,
                                       std::filesystem::copy_options::overwrite_existing, error);
            if (error)
            {
                diagnostics.emplace_back("failed to copy texture " + stored + ": " + error.message());
                return {};
            }
            return filename;
        }

        const auto fallback = fallbacks.find(TextureSlotKey(materialIndex, type));
        if (fallback == fallbacks.end())
        {
            diagnostics.emplace_back("referenced texture was not found and no unambiguous embedded fallback exists: " + stored);
            return {};
        }
        embeddedIndex = fallback->second;
        hasEmbeddedIndex = true;
    }

    if (!hasEmbeddedIndex || embeddedIndex >= scene.mNumTextures || !scene.mTextures[embeddedIndex])
    {
        diagnostics.emplace_back("embedded texture index is out of range: " + stored);
        return {};
    }
    if (const auto found = embeddedOutputs.find(embeddedIndex); found != embeddedOutputs.end())
        return found->second;

    const auto& texture = *scene.mTextures[embeddedIndex];
    const auto extension = EmbeddedTextureExtension(texture);
    if (extension.empty())
    {
        diagnostics.emplace_back("embedded texture " + stored +
                                 " has an unsupported or missing format hint");
        return {};
    }

    const auto filename = std::to_string(materialIndex) + "_" + TextureTypeName(type) + extension;
    std::string writeError;
    if (!WriteEmbeddedTexture(texture, staging / filename, writeError))
    {
        diagnostics.emplace_back("failed to extract embedded texture " + stored + ": " + writeError);
        return {};
    }
    embeddedOutputs.emplace(embeddedIndex, filename);
    return filename;
}

bool CollectMaterials(const aiScene& scene, const std::filesystem::path& meshFile,
                      const std::filesystem::path& staging, ImportedModel& model,
                      std::vector<std::string>& diagnostics, std::string& error)
{
    const auto fallbacks = BuildEmbeddedTextureFallbacks(scene, meshFile, diagnostics);
    std::unordered_map<std::uint32_t, std::string> embeddedOutputs;
    model.materials.reserve(scene.mNumMaterials);
    for (unsigned int index = 0; index < scene.mNumMaterials; ++index)
    {
        if (!scene.mMaterials[index])
        {
            error = "imported scene contains a null material at index " + std::to_string(index);
            return false;
        }
        const auto& source = *scene.mMaterials[index];
        RuntimeMaterial material;
        material.name = source.GetName().C_Str();
        if (material.name.empty()) material.name = "Material_" + std::to_string(index);
        material.ambient = MaterialColor(source, AI_MATKEY_COLOR_AMBIENT, {0, 0, 0, 1});
        material.diffuse = MaterialColor(source, AI_MATKEY_COLOR_DIFFUSE, {1, 1, 1, 1});
        material.specular = MaterialColor(source, AI_MATKEY_COLOR_SPECULAR, {0, 0, 0, 1});
        material.emissive = MaterialColor(source, AI_MATKEY_COLOR_EMISSIVE, {0, 0, 0, 1});
        aiTextureType diffuseType = aiTextureType_DIFFUSE;
        std::string diffuseReference;
        if (!ReadDiffuseTextureReference(source, diffuseType, diffuseReference))
        {
            error = "material '" + material.name + "' does not declare a diffuse texture";
            return false;
        }
        material.diffuseFile = CopyTexture(scene, source, diffuseType, index, meshFile,
                                           staging, fallbacks, embeddedOutputs, diagnostics);
        if (material.diffuseFile.empty())
        {
            error = "material '" + material.name + "' diffuse texture could not be resolved";
            return false;
        }
        material.specularFile = CopyTexture(scene, source, aiTextureType_SPECULAR, index, meshFile,
                                            staging, fallbacks, embeddedOutputs, diagnostics);
        material.normalFile = CopyTexture(scene, source, aiTextureType_NORMALS, index, meshFile,
                                          staging, fallbacks, embeddedOutputs, diagnostics);
        if (material.normalFile.empty())
            material.normalFile = CopyTexture(scene, source, aiTextureType_HEIGHT, index, meshFile,
                                              staging, fallbacks, embeddedOutputs, diagnostics);
        model.materials.push_back(std::move(material));
    }
    return true;
}

aiVector3D SampleVector(const aiVectorKey* keys, unsigned int count, double time, const aiVector3D& fallback)
{
    if (!keys || count == 0) return fallback;
    if (count == 1 || time <= keys[0].mTime) return keys[0].mValue;
    if (time >= keys[count - 1].mTime) return keys[count - 1].mValue;
    unsigned int upper = 1;
    while (upper < count && keys[upper].mTime < time) ++upper;
    const auto lower = upper - 1;
    const double span = keys[upper].mTime - keys[lower].mTime;
    const float factor = span > 0.0 ? static_cast<float>((time - keys[lower].mTime) / span) : 0.0f;
    return keys[lower].mValue + (keys[upper].mValue - keys[lower].mValue) * factor;
}

aiQuaternion SampleQuaternion(const aiQuatKey* keys, unsigned int count, double time, const aiQuaternion& fallback)
{
    if (!keys || count == 0) return fallback;
    if (count == 1 || time <= keys[0].mTime) return keys[0].mValue;
    if (time >= keys[count - 1].mTime) return keys[count - 1].mValue;
    unsigned int upper = 1;
    while (upper < count && keys[upper].mTime < time) ++upper;
    const auto lower = upper - 1;
    const double span = keys[upper].mTime - keys[lower].mTime;
    const float factor = span > 0.0 ? static_cast<float>((time - keys[lower].mTime) / span) : 0.0f;
    aiQuaternion result;
    aiQuaternion::Interpolate(result, keys[lower].mValue, keys[upper].mValue, factor);
    result.Normalize();
    return result;
}

aiMatrix4x4 SampleLocalTransform(const RuntimeBone& bone, const aiNodeAnim* channel,
                                 double time)
{
    const aiMatrix4x4 bindTransform = bone.sourceNode
        ? bone.sourceNode->mTransformation : FromRuntimeMatrix(bone.bindLocal);
    aiVector3D bindScale;
    aiQuaternion bindRotation;
    aiVector3D bindTranslation;
    bindTransform.Decompose(bindScale, bindRotation, bindTranslation);
    if (!channel)
        return bindTransform;

    const auto scale = SampleVector(channel->mScalingKeys, channel->mNumScalingKeys, time, bindScale);
    const auto rotation = SampleQuaternion(channel->mRotationKeys, channel->mNumRotationKeys, time, bindRotation);
    const auto translation = SampleVector(channel->mPositionKeys, channel->mNumPositionKeys, time, bindTranslation);
    return aiMatrix4x4(scale, rotation, translation);
}

void EvaluateSourcePose(const ImportedModel& source,
                        const std::unordered_map<std::string, const aiNodeAnim*>& channels,
                        double time, std::vector<std::array<float, 16>>& globals)
{
    const std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0,
                                         0, 0, 1, 0, 0, 0, 0, 1};
    globals.resize(source.bones.size());
    for (std::size_t index = 0; index < source.bones.size(); ++index)
    {
        const auto& bone = source.bones[index];
        const auto channel = channels.find(bone.name);
        const auto local = ToRuntimeMatrix(SampleLocalTransform(
            bone, channel == channels.end() ? nullptr : channel->second, time));
        const auto& parent = bone.parent >= 0 ? globals[bone.parent] : identity;
        globals[index] = MultiplyRuntimeMatrices(local, parent);
    }
}

bool TryInvertRuntimeMatrix(const std::array<float, 16>& input,
                            std::array<float, 16>& output)
{
    for (const auto value : input)
        if (!std::isfinite(value))
            return false;

    aiMatrix4x4 matrix = FromRuntimeMatrix(input);
    const float determinant = matrix.Determinant();
    if (!std::isfinite(determinant) || std::abs(determinant) <= 1.0e-8f)
        return false;
    matrix.Inverse();
    output = ToRuntimeMatrix(matrix);
    for (const auto value : output)
        if (!std::isfinite(value))
            return false;
    return true;
}

bool MakeRuntimeKey(const std::array<float, 16>& local, float time, RuntimeKey& key)
{
    aiVector3D scale;
    aiQuaternion rotation;
    aiVector3D translation;
    FromRuntimeMatrix(local).Decompose(scale, rotation, translation);
    rotation.Normalize();
    const float values[] = {scale.x, scale.y, scale.z, rotation.x, rotation.y,
                            rotation.z, rotation.w, translation.x, translation.y,
                            translation.z};
    for (const auto value : values)
        if (!std::isfinite(value))
            return false;
    key = {time,
           {scale.x, scale.y, scale.z},
           {rotation.x, rotation.y, rotation.z, rotation.w},
           {translation.x, translation.y, translation.z}};
    return true;
}

bool ImportClip(const AnimationClipRequest& request, const ImportedModel& model,
                RuntimeClip& output, std::vector<std::string>& diagnostics,
                std::string& error)
{
    Assimp::Importer importer;
    const auto* scene = importer.ReadFile(PathUtf8(request.sourceFile), CommonImportFlags);
    if (!scene || !scene->mRootNode || scene->mNumAnimations == 0 ||
        request.sourceAnimationIndex >= scene->mNumAnimations ||
        !scene->mAnimations[request.sourceAnimationIndex])
    {
        error = "animation import failed for " + request.name + ": " + importer.GetErrorString();
        return false;
    }
    const auto& animation = *scene->mAnimations[request.sourceAnimationIndex];
    const double ticksPerSecond = animation.mTicksPerSecond > 0.0 ? animation.mTicksPerSecond : OutputFrameRate;
    const double sourceDurationSeconds = animation.mDuration / ticksPerSecond;
    const auto frameCount = (std::max)(1u, static_cast<std::uint32_t>(std::llround(sourceDurationSeconds * OutputFrameRate)) + 1u);
    if (frameCount > MaximumRuntimeFrames)
    {
        error = "animation exceeds the runtime limit of " + std::to_string(MaximumRuntimeFrames) + " frames: " + request.name;
        return false;
    }

    ImportedModel sourceModel;
    const std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0,
                                         0, 0, 1, 0, 0, 0, 0, 1};
    CollectBones(scene->mRootNode, -1, sourceModel, identity);
    if (sourceModel.boneByName.size() != sourceModel.bones.size())
    {
        error = "animation FBX contains duplicate hierarchy node names: " + request.name;
        return false;
    }

    std::unordered_map<std::string, const aiNodeAnim*> channels;
    for (unsigned int channelIndex = 0; channelIndex < animation.mNumChannels; ++channelIndex)
    {
        const auto* channel = animation.mChannels[channelIndex];
        if (!channel)
            continue;
        const std::string channelName = channel->mNodeName.C_Str();
        if (!sourceModel.boneByName.contains(channelName))
        {
            error = "animation channel references a node absent from the source hierarchy: " + channelName;
            return false;
        }
        if (!channels.emplace(channelName, channel).second)
        {
            error = "animation contains duplicate channels for node: " + channelName;
            return false;
        }
    }

    output.summary = {request.name, frameCount, OutputFrameRate,
                      static_cast<float>(frameCount - 1u) / OutputFrameRate};
    output.tracks.reserve(model.bones.size());
    for (const auto& bone : model.bones)
    {
        auto& track = output.tracks.emplace_back();
        track.first = bone.name;
        track.second.reserve(frameCount);
    }

    std::vector<std::array<float, 16>> sourcePose;
    std::vector<std::array<float, 16>> targetPose(model.bones.size(), identity);
    for (std::uint32_t frame = 0; frame < frameCount; ++frame)
    {
        const float timeSeconds = static_cast<float>(frame) / OutputFrameRate;
        const double timeTicks = (std::min)(animation.mDuration,
                                            static_cast<double>(timeSeconds) * ticksPerSecond);
        EvaluateSourcePose(sourceModel, channels, timeTicks, sourcePose);

        for (std::size_t targetIndex = 0; targetIndex < model.bones.size(); ++targetIndex)
        {
            const auto& targetBone = model.bones[targetIndex];
            const auto parentGlobal = targetBone.parent >= 0
                ? targetPose[targetBone.parent] : identity;

            std::array<float, 16> targetLocal;
            const auto sourceFound = sourceModel.boneByName.find(targetBone.name);
            if (sourceFound != sourceModel.boneByName.end())
            {
                const auto sourceIndex = static_cast<std::size_t>(sourceFound->second);
                std::array<float, 16> inverseSourceBind;
                if (!TryInvertRuntimeMatrix(sourceModel.bones[sourceIndex].transform, inverseSourceBind))
                {
                    error = "source bind transform is not invertible at node: " + targetBone.name;
                    return false;
                }
                const auto sourceDelta = MultiplyRuntimeMatrices(
                    inverseSourceBind, sourcePose[sourceIndex]);
                const auto targetAnimatedGlobal = MultiplyRuntimeMatrices(
                    targetBone.transform, sourceDelta);
                std::array<float, 16> inverseParent;
                if (!TryInvertRuntimeMatrix(parentGlobal, inverseParent))
                {
                    error = "target animated parent transform is not invertible at node: " + targetBone.name;
                    return false;
                }
                targetLocal = MultiplyRuntimeMatrices(targetAnimatedGlobal, inverseParent);
                targetPose[targetIndex] = targetAnimatedGlobal;
            }
            else
            {
                // Mesh/helper nodes that exist only in the target model keep
                // their bind-pose local transform while animated parents move.
                if (frame == 0)
                    diagnostics.emplace_back("animation " + request.name +
                                             " keeps target-only node in bind pose: " + targetBone.name);
                targetLocal = targetBone.bindLocal;
                targetPose[targetIndex] = MultiplyRuntimeMatrices(targetLocal, parentGlobal);
            }

            RuntimeKey key;
            if (!MakeRuntimeKey(targetLocal, timeSeconds, key))
            {
                error = "animation produced a non-finite transform at node: " + targetBone.name;
                return false;
            }
            output.tracks[targetIndex].second.push_back(key);
        }
    }
    return true;
}

std::vector<AnimationClipRequest> BuildEmbeddedClipRequests(
    const AssetImportRequest& request, const aiScene& scene)
{
    std::vector<AnimationClipRequest> requests = request.clips;
    if (!request.importEmbeddedAnimations)
        return requests;

    std::vector<std::string> existingNames;
    existingNames.reserve(requests.size() + scene.mNumAnimations);
    for (const auto& clip : requests)
        existingNames.push_back(clip.name);

    for (unsigned int index = 0; index < scene.mNumAnimations; ++index)
    {
        const auto* animation = scene.mAnimations[index];
        if (!animation)
            continue;
        std::string sourceName = animation->mName.C_Str();
        const auto fallback = request.assetId + "_Anim_" + std::to_string(index + 1);
        const auto defaultName = scene.mNumAnimations == 1
            ? PathUtf8(request.meshFile.stem())
            : sourceName;
        const auto name = UniqueIdentifier(SanitizeIdentifier(
            defaultName.empty() ? "Anim_" + std::to_string(index + 1) : defaultName,
            fallback), existingNames);
        requests.push_back({name, request.meshFile, index});
        existingNames.push_back(requests.back().name);
    }
    return requests;
}

bool WriteMesh(const std::filesystem::path& path, const ImportedModel& model, std::string& error)
{
    BinaryWriter writer(path);
    if (!writer.IsOpen()) { error = writer.Result().message; return false; }
    if (!writer.Write(static_cast<std::uint32_t>(model.bones.size()))) return false;
    for (const auto& bone : model.bones)
    {
        if (!writer.Write(bone.index) || !writer.WriteString(bone.name) || !writer.Write(bone.parent) ||
            !writer.WriteBytes(bone.transform.data(), bone.transform.size() * sizeof(float))) return false;
    }
    if (!writer.Write(model.boundsMin) || !writer.Write(model.boundsMax) ||
        !writer.Write(static_cast<std::uint32_t>(model.meshes.size()))) return false;
    for (const auto& mesh : model.meshes)
    {
        if (!writer.WriteString(mesh.name) || !writer.Write(mesh.boneIndex) ||
            !writer.WriteString(mesh.materialName) ||
            !writer.Write(static_cast<std::uint32_t>(mesh.vertices.size())) ||
            !writer.WriteVector(mesh.vertices) ||
            !writer.Write(static_cast<std::uint32_t>(mesh.indices.size())) ||
            !writer.WriteVector(mesh.indices)) return false;
    }
    if (!writer.Flush()) { error = writer.Result().message; return false; }
    return true;
}

bool WriteClip(const std::filesystem::path& path, const RuntimeClip& clip, std::string& error)
{
    BinaryWriter writer(path);
    if (!writer.IsOpen()) { error = writer.Result().message; return false; }
    if (!writer.WriteString(clip.summary.name) || !writer.Write(clip.summary.durationSeconds) ||
        !writer.Write(clip.summary.frameRate) || !writer.Write(clip.summary.frameCount) ||
        !writer.Write(static_cast<std::uint32_t>(clip.tracks.size()))) return false;
    for (const auto& [boneName, keys] : clip.tracks)
    {
        if (!writer.WriteString(boneName) || !writer.Write(static_cast<std::uint32_t>(keys.size())) ||
            !writer.WriteVector(keys)) return false;
    }
    if (!writer.Flush()) { error = writer.Result().message; return false; }
    return true;
}

bool WriteText(const std::filesystem::path& path, const std::string& text, std::string& error)
{
    BinaryWriter writer(path);
    if (!writer.IsOpen() || !writer.WriteBytes(text.data(), text.size()) || !writer.Flush())
    {
        error = writer.Result().message;
        return false;
    }
    return true;
}

std::string ColorElement(const char* name, const std::array<float, 4>& color)
{
    std::ostringstream output;
    output << "      <" << name << " R=\"" << color[0] << "\" G=\"" << color[1]
           << "\" B=\"" << color[2] << "\" A=\"" << color[3] << "\"/>\n";
    return output.str();
}

bool WriteMaterials(const std::filesystem::path& path, const ImportedModel& model, std::string& error)
{
    std::ostringstream xml;
    xml << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<Materials>\n";
    for (const auto& material : model.materials)
    {
        xml << "  <Material>\n"
            << "    <Name>" << XmlEscape(material.name) << "</Name>\n"
            << "    <DiffuseFile>" << XmlEscape(material.diffuseFile) << "</DiffuseFile>\n"
            << "    <SpecularFile>" << XmlEscape(material.specularFile) << "</SpecularFile>\n"
            << "    <NormalFile>" << XmlEscape(material.normalFile) << "</NormalFile>\n";
        xml << ColorElement("Ambient", material.ambient)
            << ColorElement("Diffuse", material.diffuse)
            << ColorElement("Specular", material.specular)
            << ColorElement("Emissive", material.emissive)
            << "  </Material>\n";
    }
    xml << "</Materials>\n";
    return WriteText(path, xml.str(), error);
}

bool VerifyMaterialOutputs(const std::filesystem::path& staging,
                           const std::filesystem::path& materialManifest,
                           const ImportedModel& model, std::string& error)
{
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(materialManifest, filesystemError))
    {
        error = "staged material manifest is missing: " + materialManifest.string();
        return false;
    }

    for (const auto& material : model.materials)
    {
        if (material.diffuseFile.empty())
        {
            error = "material '" + material.name + "' has no diffuse texture";
            return false;
        }
        const std::string files[] = {material.diffuseFile, material.specularFile, material.normalFile};
        for (const auto& file : files)
        {
            if (file.empty())
                continue;
            const auto relative = std::filesystem::path(file);
            if (relative.is_absolute() || relative == "." || relative == ".." ||
                relative.lexically_normal().string().starts_with(".."))
            {
                error = "staged material references a path outside the asset folder: " + file;
                return false;
            }
            const auto texturePath = (staging / relative).lexically_normal();
            if (!std::filesystem::is_regular_file(texturePath, filesystemError))
            {
                error = "staged material texture is missing: " + texturePath.string();
                return false;
            }
        }
    }
    return true;
}

bool CommitStaging(const std::filesystem::path& staging, const std::filesystem::path& target,
                   const std::filesystem::path& backup, std::string& error)
{
    std::error_code filesystemError;
    std::filesystem::remove_all(backup, filesystemError);
    filesystemError.clear();
    const bool hadTarget = std::filesystem::exists(target, filesystemError) && !filesystemError;
    if (hadTarget)
    {
        std::filesystem::rename(target, backup, filesystemError);
        if (filesystemError) { error = "unable to preserve previous asset: " + filesystemError.message(); return false; }
    }

    std::filesystem::rename(staging, target, filesystemError);
    if (filesystemError)
    {
        error = "unable to commit imported asset: " + filesystemError.message();
        if (hadTarget)
        {
            std::error_code restoreError;
            std::filesystem::rename(backup, target, restoreError);
        }
        return false;
    }
    if (hadTarget)
        std::filesystem::remove_all(backup, filesystemError);
    return true;
}
} // namespace

std::string MakeSafeIdentifier(std::string value, std::string fallback)
{
    return SanitizeIdentifier(std::move(value), std::move(fallback));
}

AssetImportResult AssetPipeline::Import(const AssetImportRequest& request) const
{
    if (!IsSafeIdentifier(request.assetId) || request.meshFile.empty() || request.outputRoot.empty())
        return Failure(AssetImportError::InvalidRequest, "asset ID, mesh path, and output root are required");
    for (const auto& clip : request.clips)
        if (!IsSafeIdentifier(clip.name) || clip.sourceFile.empty())
            return Failure(AssetImportError::InvalidRequest, "clip names must be stable identifiers and include a source file");

    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(request.meshFile, filesystemError))
        return Failure(AssetImportError::SourceNotFound, "mesh source was not found: " + request.meshFile.string());
    for (const auto& clip : request.clips)
        if (!std::filesystem::is_regular_file(clip.sourceFile, filesystemError))
            return Failure(AssetImportError::SourceNotFound, "animation source was not found: " + clip.sourceFile.string());

    const auto outputRoot = std::filesystem::absolute(request.outputRoot, filesystemError);
    if (filesystemError)
        return Failure(AssetImportError::InvalidRequest, "unable to resolve output root: " + filesystemError.message());
    const auto stagingParent = outputRoot / ".assetpipeline";
    const auto staging = stagingParent / request.assetId;
    const auto backup = stagingParent / (request.assetId + ".backup");
    const auto target = outputRoot / "Models" / request.assetId;
    std::filesystem::remove_all(staging, filesystemError);
    filesystemError.clear();
    std::filesystem::create_directories(staging, filesystemError);
    if (filesystemError)
        return Failure(AssetImportError::WriteFailure, "unable to create staging directory: " + filesystemError.message());

    AssetImportResult result;
    auto cleanupFailure = [&](AssetImportError error, std::string message) {
        std::error_code cleanupError;
        std::filesystem::remove_all(staging, cleanupError);
        result.error = error;
        result.message = std::move(message);
        return result;
    };

    Assimp::Importer meshImporter;
    const auto meshPath = PathUtf8(request.meshFile);
    const auto* scene = meshImporter.ReadFile(meshPath, CommonImportFlags);
    if (!scene || !scene->mRootNode || scene->mNumMeshes == 0)
        return cleanupFailure(AssetImportError::AssimpFailure,
                              "mesh import failed: " + std::string(meshImporter.GetErrorString()));

    const auto clipRequests = BuildEmbeddedClipRequests(request, *scene);

    // Static-only optimization is selected from scene content, not merely from
    // the absence of separately supplied clips. A skinned mesh without clips
    // must retain its original node hierarchy too.
    const bool preserveHierarchy = !clipRequests.empty() || HasSkinningOrAnimation(*scene);
    if (!preserveHierarchy)
    {
        scene = meshImporter.ReadFile(meshPath, StaticImportFlags);
        if (!scene || !scene->mRootNode || scene->mNumMeshes == 0)
            return cleanupFailure(AssetImportError::AssimpFailure,
                                  "optimized static mesh import failed: " +
                                  std::string(meshImporter.GetErrorString()));
    }

    ImportedModel model;
    const std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    CollectBones(scene->mRootNode, -1, model, identity);
    if (model.bones.size() > MaximumRuntimeBones)
        return cleanupFailure(AssetImportError::ValidationFailure,
            "node/bone hierarchy exceeds the runtime limit of " + std::to_string(MaximumRuntimeBones));
    std::string failureMessage;
    std::uint32_t maximumInfluences = 0;
    // Runtime vertices live in model space for both static and skinned assets.
    // Baking the mesh-node transform here preserves FBX axis conversion and
    // makes inverse-bind * animated-global skinning operate on that same space.
    if (!CollectMeshes(*scene, scene->mRootNode, aiMatrix4x4(), true, model,
                       maximumInfluences, result.diagnostics, failureMessage))
        return cleanupFailure(AssetImportError::ValidationFailure, failureMessage);
    if (model.meshes.empty() || model.bones.empty() || !std::isfinite(model.boundsMin.x))
        return cleanupFailure(AssetImportError::ValidationFailure, "import produced no usable hierarchy or meshes");
    if (!CollectMaterials(*scene, request.meshFile, staging, model,
                          result.diagnostics, failureMessage))
        return cleanupFailure(AssetImportError::ValidationFailure, failureMessage);

    std::vector<RuntimeClip> clips;
    clips.reserve(clipRequests.size());
    for (const auto& clipRequest : clipRequests)
    {
        RuntimeClip clip;
        if (!ImportClip(clipRequest, model, clip, result.diagnostics, failureMessage))
            return cleanupFailure(AssetImportError::ValidationFailure, failureMessage);
        clips.push_back(std::move(clip));
    }

    const auto meshOutput = staging / (request.assetId + ".mesh");
    const auto materialOutput = staging / (request.assetId + ".materials.xml");
    const auto descriptorOutput = staging / (request.assetId + ".asset.xml");
    if (!WriteMesh(meshOutput, model, failureMessage) ||
        !WriteMaterials(materialOutput, model, failureMessage))
        return cleanupFailure(AssetImportError::WriteFailure, failureMessage);
    for (const auto& clip : clips)
        if (!WriteClip(staging / (request.assetId + "_" + clip.summary.name + ".anim"), clip, failureMessage))
            return cleanupFailure(AssetImportError::WriteFailure, failureMessage);
    dx::ModelAssetManifest manifest;
    manifest.assetId = request.assetId;
    manifest.descriptorPath = descriptorOutput;
    manifest.meshPath = meshOutput;
    manifest.materialPath = materialOutput;
    manifest.legacyAliases = request.legacyAliases;
    for (const auto& clip : clips)
        manifest.animations.push_back({clip.summary.name,
            staging / (request.assetId + "_" + clip.summary.name + ".anim")});
    if (!dx::SaveModelAssetManifest(descriptorOutput, manifest, failureMessage))
        return cleanupFailure(AssetImportError::WriteFailure, failureMessage);
    if (!VerifyMaterialOutputs(staging, materialOutput, model, failureMessage))
        return cleanupFailure(AssetImportError::ValidationFailure, failureMessage);

    std::filesystem::create_directories(target.parent_path(), filesystemError);
    if (filesystemError || !CommitStaging(staging, target, backup, failureMessage))
        return cleanupFailure(AssetImportError::CommitFailure,
                              failureMessage.empty() ? filesystemError.message() : failureMessage);

    result.summary.meshCount = static_cast<std::uint32_t>(model.meshes.size());
    result.summary.boneCount = static_cast<std::uint32_t>(model.bones.size());
    result.summary.maximumInfluences = maximumInfluences;
    result.summary.boundsMin = {model.boundsMin.x, model.boundsMin.y, model.boundsMin.z};
    result.summary.boundsMax = {model.boundsMax.x, model.boundsMax.y, model.boundsMax.z};
    result.summary.uvMin = {model.uvMin.x, model.uvMin.y};
    result.summary.uvMax = {model.uvMax.x, model.uvMax.y};
    result.summary.minimumNormalLength = model.minimumNormalLength;
    result.summary.minimumTangentLength = model.minimumTangentLength;
    result.summary.minimumWindingDot = model.minimumWindingDot;
    for (const auto& bone : model.bones)
    {
        result.summary.boneNames.push_back(bone.name);
        result.summary.boneParents.push_back(bone.parent);
    }
    for (const auto& mesh : model.meshes)
    {
        result.summary.vertexCount += static_cast<std::uint32_t>(mesh.vertices.size());
        result.summary.triangleCount += static_cast<std::uint32_t>(mesh.indices.size() / 3u);
    }
    for (const auto& clip : clips)
        result.summary.clips.push_back(clip.summary);

    result.outputs.push_back(target / (request.assetId + ".mesh"));
    result.outputs.push_back(target / (request.assetId + ".materials.xml"));
    result.outputs.push_back(target / (request.assetId + ".asset.xml"));
    for (const auto& animation : manifest.animations)
        result.outputs.push_back(target / animation.path.filename());
    return result;
}

FbxInspectionResult AssetPipeline::InspectFbx(const std::filesystem::path& sourceFile) const
{
    FbxInspectionResult result;
    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(sourceFile, filesystemError))
    {
        result.error = AssetImportError::SourceNotFound;
        result.message = "FBX source was not found: " + sourceFile.string();
        return result;
    }

    Assimp::Importer importer;
    const auto* scene = importer.ReadFile(PathUtf8(sourceFile), CommonImportFlags);
    if (!scene || !scene->mRootNode)
    {
        result.error = AssetImportError::AssimpFailure;
        result.message = "FBX inspection failed: " + std::string(importer.GetErrorString());
        return result;
    }

    result.meshCount = scene->mNumMeshes;
    const auto sourceStem = SanitizeIdentifier(PathUtf8(sourceFile.stem()), "Animation");
    for (unsigned int index = 0; index < scene->mNumAnimations; ++index)
    {
        const auto* animation = scene->mAnimations[index];
        if (!animation)
            continue;
        FbxAnimationInfo info;
        info.sourceIndex = index;
        info.sourceName = animation->mName.C_Str();
        const std::string fallback = scene->mNumAnimations == 1
            ? sourceStem : "Anim_" + std::to_string(index + 1);
        info.suggestedClipName = SanitizeIdentifier(
            info.sourceName.empty() ? fallback : info.sourceName, fallback);
        result.animations.push_back(std::move(info));
    }
    if (result.meshCount == 0 && result.animations.empty())
    {
        result.error = AssetImportError::UnsupportedContent;
        result.message = "FBX contains neither a mesh nor an animation";
    }
    return result;
}

AssetImportResult AssetPipeline::AppendAnimation(const AnimationAppendRequest& request) const
{
    if (!IsSafeIdentifier(request.assetId) || !IsSafeIdentifier(request.clipName) ||
        request.sourceFile.empty() || request.outputRoot.empty())
        return Failure(AssetImportError::InvalidRequest,
                       "asset ID, clip name, source file, and output root are required");

    std::error_code filesystemError;
    if (!std::filesystem::is_regular_file(request.sourceFile, filesystemError))
        return Failure(AssetImportError::SourceNotFound,
                       "animation source was not found: " + request.sourceFile.string());

    const auto outputRoot = std::filesystem::absolute(request.outputRoot, filesystemError);
    if (filesystemError)
        return Failure(AssetImportError::InvalidRequest,
                       "unable to resolve output root: " + filesystemError.message());

    const auto target = outputRoot / "Models" / request.assetId;
    const auto descriptorPath = target / (request.assetId + ".asset.xml");
    if (!std::filesystem::is_directory(target, filesystemError) ||
        !std::filesystem::is_regular_file(descriptorPath, filesystemError))
        return Failure(AssetImportError::ValidationFailure,
                       "target model does not have a descriptor: " + request.assetId);

    std::string manifestError;
    const auto loadedManifest = dx::LoadModelAssetManifest(descriptorPath, &manifestError);
    if (!loadedManifest)
        return Failure(AssetImportError::ValidationFailure, manifestError);
    const auto manifest = *loadedManifest;
    if (manifest.assetId != request.assetId || !std::filesystem::is_regular_file(manifest.meshPath, filesystemError))
        return Failure(AssetImportError::ValidationFailure,
                       "target model manifest or mesh is invalid: " + request.assetId);

    int duplicateIndex = -1;
    const auto requestedName = LowerAscii(request.clipName);
    for (std::size_t index = 0; index < manifest.animations.size(); ++index)
    {
        if (LowerAscii(manifest.animations[index].name) == requestedName)
        {
            if (duplicateIndex >= 0)
                return Failure(AssetImportError::ValidationFailure,
                               "target model manifest contains duplicate animation names");
            duplicateIndex = static_cast<int>(index);
        }
    }
    if (duplicateIndex >= 0 && !request.replaceExisting)
        return Failure(AssetImportError::DuplicateClip,
                       "animation clip already exists: " + manifest.animations[duplicateIndex].name);

    Assimp::Importer importer;
    const auto* scene = importer.ReadFile(PathUtf8(request.sourceFile), CommonImportFlags);
    if (!scene || !scene->mRootNode || scene->mNumAnimations == 0 ||
        request.sourceAnimationIndex >= scene->mNumAnimations ||
        !scene->mAnimations[request.sourceAnimationIndex])
        return Failure(AssetImportError::AssimpFailure,
                       "animation FBX could not be read: " + std::string(importer.GetErrorString()));

    ImportedModel targetModel;
    std::string failureMessage;
    if (!ReadRuntimeSkeleton(manifest.meshPath, targetModel, failureMessage))
        return Failure(AssetImportError::ValidationFailure, failureMessage);
    if (!ValidateAnimationSkeleton(targetModel, *scene, request.sourceAnimationIndex, failureMessage))
        return Failure(AssetImportError::IncompatibleSkeleton, failureMessage);

    const std::string finalName = duplicateIndex >= 0
        ? manifest.animations[duplicateIndex].name : request.clipName;
    AnimationClipRequest clipRequest{finalName, request.sourceFile, request.sourceAnimationIndex};
    RuntimeClip importedClip;
    std::vector<std::string> diagnostics;
    if (!ImportClip(clipRequest, targetModel, importedClip, diagnostics, failureMessage))
        return Failure(AssetImportError::ValidationFailure, failureMessage);

    const auto stagingParent = outputRoot / ".assetpipeline";
    const auto staging = stagingParent / request.assetId;
    const auto backup = stagingParent / (request.assetId + ".backup");
    std::filesystem::remove_all(staging, filesystemError);
    filesystemError.clear();
    std::filesystem::create_directories(staging, filesystemError);
    if (filesystemError)
        return Failure(AssetImportError::WriteFailure,
                       "unable to create staging directory: " + filesystemError.message());

    AssetImportResult result;
    result.diagnostics = std::move(diagnostics);
    auto cleanupFailure = [&](AssetImportError error, std::string message) {
        std::error_code cleanupError;
        std::filesystem::remove_all(staging, cleanupError);
        result.error = error;
        result.message = std::move(message);
        return result;
    };

    std::filesystem::copy(target, staging,
        std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing,
        filesystemError);
    if (filesystemError)
        return cleanupFailure(AssetImportError::WriteFailure,
                              "unable to stage target model: " + filesystemError.message());

    auto remapToStaging = [&](const std::filesystem::path& path) {
        return (staging / path.lexically_relative(target)).lexically_normal();
    };

    dx::ModelAssetManifest stagedManifest = manifest;
    stagedManifest.descriptorPath = staging / descriptorPath.filename();
    stagedManifest.meshPath = remapToStaging(manifest.meshPath);
    if (!manifest.materialPath.empty())
        stagedManifest.materialPath = remapToStaging(manifest.materialPath);
    for (auto& animation : stagedManifest.animations)
        animation.path = remapToStaging(animation.path);

    std::filesystem::path stagedClipPath;
    if (duplicateIndex >= 0)
    {
        stagedClipPath = stagedManifest.animations[duplicateIndex].path;
        stagedManifest.animations[duplicateIndex].name = finalName;
    }
    else
    {
        stagedClipPath = staging / (request.assetId + "_" + finalName + ".anim");
        stagedManifest.animations.push_back({finalName, stagedClipPath});
    }

    if (!WriteClip(stagedClipPath, importedClip, failureMessage))
        return cleanupFailure(AssetImportError::WriteFailure, failureMessage);
    if (!dx::SaveModelAssetManifest(stagedManifest.descriptorPath, stagedManifest, failureMessage))
        return cleanupFailure(AssetImportError::WriteFailure, failureMessage);

    std::string verificationError;
    const auto verification = dx::LoadModelAssetManifest(stagedManifest.descriptorPath, &verificationError);
    if (!verification || !std::filesystem::is_regular_file(stagedClipPath, filesystemError))
        return cleanupFailure(AssetImportError::ValidationFailure,
                              verification ? "staged animation output is missing" : verificationError);

    std::filesystem::create_directories(target.parent_path(), filesystemError);
    if (filesystemError || !CommitStaging(staging, target, backup, failureMessage))
        return cleanupFailure(AssetImportError::CommitFailure,
                              failureMessage.empty() ? filesystemError.message() : failureMessage);

    result.summary.boneCount = static_cast<std::uint32_t>(targetModel.bones.size());
    result.summary.clips.push_back(importedClip.summary);
    for (const auto& bone : targetModel.bones)
    {
        result.summary.boneNames.push_back(bone.name);
        result.summary.boneParents.push_back(bone.parent);
    }
    result.outputs.push_back(target / stagedClipPath.lexically_relative(staging));
    result.outputs.push_back(target / stagedManifest.descriptorPath.filename());
    return result;
}
} // namespace dx::assets
