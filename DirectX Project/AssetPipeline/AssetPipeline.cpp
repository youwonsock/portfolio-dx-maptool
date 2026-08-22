#include "AssetPipeline.h"

#include "DXCore/BinaryIO.h"

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <numeric>
#include <sstream>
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
    bone.transform = MultiplyRuntimeMatrices(ToRuntimeMatrix(node->mTransformation), parentTransform);
    model.boneByName[bone.name] = bone.index;
    model.bones.push_back(bone);

    for (unsigned int i = 0; i < node->mNumChildren; ++i)
        CollectBones(node->mChildren[i], bone.index, model, bone.transform);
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

std::string CopyTexture(const aiMaterial& material, aiTextureType type, std::uint32_t materialIndex,
                        const std::filesystem::path& meshFile, const std::filesystem::path& staging,
                        std::vector<std::string>& diagnostics)
{
    aiString textureName;
    if (material.GetTexture(type, 0, &textureName) != AI_SUCCESS || textureName.length == 0)
        return {};
    const std::string stored = textureName.C_Str();
    if (!stored.empty() && stored.front() == '*')
    {
        diagnostics.emplace_back("embedded texture " + stored + " is unsupported; runtime fallback will be used");
        return {};
    }

    std::filesystem::path source = std::filesystem::path(stored);
    if (source.is_relative()) source = meshFile.parent_path() / source;
    std::error_code error;
    if (!std::filesystem::exists(source, error))
    {
        source = meshFile.parent_path() / std::filesystem::path(stored).filename();
        error.clear();
    }
    if (!std::filesystem::exists(source, error))
    {
        diagnostics.emplace_back("referenced texture was not found: " + stored);
        return {};
    }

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

void CollectMaterials(const aiScene& scene, const std::filesystem::path& meshFile,
                      const std::filesystem::path& staging, ImportedModel& model,
                      std::vector<std::string>& diagnostics)
{
    model.materials.reserve(scene.mNumMaterials);
    for (unsigned int index = 0; index < scene.mNumMaterials; ++index)
    {
        const auto& source = *scene.mMaterials[index];
        RuntimeMaterial material;
        material.name = source.GetName().C_Str();
        if (material.name.empty()) material.name = "Material_" + std::to_string(index);
        material.ambient = MaterialColor(source, AI_MATKEY_COLOR_AMBIENT, {0, 0, 0, 1});
        material.diffuse = MaterialColor(source, AI_MATKEY_COLOR_DIFFUSE, {1, 1, 1, 1});
        material.specular = MaterialColor(source, AI_MATKEY_COLOR_SPECULAR, {0, 0, 0, 1});
        material.emissive = MaterialColor(source, AI_MATKEY_COLOR_EMISSIVE, {0, 0, 0, 1});
        material.diffuseFile = CopyTexture(source, aiTextureType_DIFFUSE, index, meshFile, staging, diagnostics);
        material.specularFile = CopyTexture(source, aiTextureType_SPECULAR, index, meshFile, staging, diagnostics);
        material.normalFile = CopyTexture(source, aiTextureType_NORMALS, index, meshFile, staging, diagnostics);
        if (material.normalFile.empty())
            material.normalFile = CopyTexture(source, aiTextureType_HEIGHT, index, meshFile, staging, diagnostics);
        model.materials.push_back(std::move(material));
    }
}

const aiNode* FindNode(const aiNode* node, const std::string& name)
{
    if (!node) return nullptr;
    if (name == node->mName.C_Str()) return node;
    for (unsigned int i = 0; i < node->mNumChildren; ++i)
        if (const auto* found = FindNode(node->mChildren[i], name)) return found;
    return nullptr;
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

bool ImportClip(const AnimationClipRequest& request, const ImportedModel& model,
                RuntimeClip& output, std::vector<std::string>& diagnostics,
                std::string& error)
{
    Assimp::Importer importer;
    const auto* scene = importer.ReadFile(PathUtf8(request.sourceFile), CommonImportFlags);
    if (!scene || !scene->mRootNode || scene->mNumAnimations == 0 || !scene->mAnimations[0])
    {
        error = "animation import failed for " + request.name + ": " + importer.GetErrorString();
        return false;
    }
    const auto& animation = *scene->mAnimations[0];
    const double ticksPerSecond = animation.mTicksPerSecond > 0.0 ? animation.mTicksPerSecond : OutputFrameRate;
    const double sourceDurationSeconds = animation.mDuration / ticksPerSecond;
    const auto frameCount = (std::max)(1u, static_cast<std::uint32_t>(std::llround(sourceDurationSeconds * OutputFrameRate)) + 1u);
    if (frameCount > MaximumRuntimeFrames)
    {
        error = "animation exceeds the runtime limit of " + std::to_string(MaximumRuntimeFrames) + " frames: " + request.name;
        return false;
    }

    std::unordered_map<std::string, const aiNodeAnim*> channels;
    for (unsigned int channelIndex = 0; channelIndex < animation.mNumChannels; ++channelIndex)
        channels[animation.mChannels[channelIndex]->mNodeName.C_Str()] = animation.mChannels[channelIndex];

    output.summary = {request.name, frameCount, OutputFrameRate,
                      static_cast<float>(frameCount - 1u) / OutputFrameRate};
    output.tracks.reserve(model.bones.size());
    for (const auto& bone : model.bones)
    {
        const auto* clipNode = FindNode(scene->mRootNode, bone.name);
        aiVector3D bindScale;
        aiQuaternion bindRotation;
        aiVector3D bindTranslation;
        const auto channelFound = channels.find(bone.name);
        if (clipNode)
        {
            clipNode->mTransformation.Decompose(bindScale, bindRotation, bindTranslation);
        }
        else if (bone.sourceNode && channelFound == channels.end())
        {
            // Some FBX exporters add helper nodes to the skinned mesh scene
            // (for example Hips_$AssimpFbx$_Translation) but omit them from
            // animation-only files. Preserve their mesh bind-pose transform
            // instead of rejecting an otherwise compatible clip.
            bone.sourceNode->mTransformation.Decompose(bindScale, bindRotation, bindTranslation);
            diagnostics.emplace_back("animation " + request.name +
                                     " omits non-animated mesh helper node " + bone.name +
                                     "; mesh bind pose was used");
        }
        else
        {
            error = "animation hierarchy is missing animated mesh node: " + bone.name;
            return false;
        }

        const aiNodeAnim* channel = channelFound == channels.end() ? nullptr : channelFound->second;
        auto& track = output.tracks.emplace_back();
        track.first = bone.name;
        track.second.reserve(frameCount);
        for (std::uint32_t frame = 0; frame < frameCount; ++frame)
        {
            const double timeSeconds = static_cast<double>(frame) / OutputFrameRate;
            const double timeTicks = (std::min)(animation.mDuration, timeSeconds * ticksPerSecond);
            const auto scale = channel ? SampleVector(channel->mScalingKeys, channel->mNumScalingKeys, timeTicks, bindScale) : bindScale;
            const auto rotation = channel ? SampleQuaternion(channel->mRotationKeys, channel->mNumRotationKeys, timeTicks, bindRotation) : bindRotation;
            const auto translation = channel ? SampleVector(channel->mPositionKeys, channel->mNumPositionKeys, timeTicks, bindTranslation) : bindTranslation;
            track.second.push_back({static_cast<float>(timeSeconds),
                                    {scale.x, scale.y, scale.z},
                                    {rotation.x, rotation.y, rotation.z, rotation.w},
                                    {translation.x, translation.y, translation.z}});
        }
    }
    return true;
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

bool WriteDescriptor(const std::filesystem::path& path, const AssetImportRequest& request,
                     const std::vector<RuntimeClip>& clips, std::string& error)
{
    std::ostringstream xml;
    xml << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
        << "<ModelAsset id=\"" << XmlEscape(request.assetId) << "\" version=\"1\">\n"
        << "  <Mesh path=\"" << request.assetId << ".mesh\"/>\n"
        << "  <Materials path=\"" << request.assetId << ".materials.xml\"/>\n"
        << "  <Animations>\n";
    for (const auto& clip : clips)
        xml << "    <Clip name=\"" << XmlEscape(clip.summary.name) << "\" path=\""
            << request.assetId << "_" << XmlEscape(clip.summary.name) << ".anim\"/>\n";
    xml << "  </Animations>\n  <LegacyAliases>\n";
    for (const auto& alias : request.legacyAliases)
        xml << "    <Alias name=\"" << XmlEscape(alias) << "\"/>\n";
    xml << "  </LegacyAliases>\n</ModelAsset>\n";
    return WriteText(path, xml.str(), error);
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

    // Static-only optimization is selected from scene content, not merely from
    // the absence of separately supplied clips. A skinned mesh without clips
    // must retain its original node hierarchy too.
    const bool preserveHierarchy = !request.clips.empty() || HasSkinningOrAnimation(*scene);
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
    CollectMaterials(*scene, request.meshFile, staging, model, result.diagnostics);

    std::vector<RuntimeClip> clips;
    clips.reserve(request.clips.size());
    for (const auto& clipRequest : request.clips)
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
    if (!WriteDescriptor(descriptorOutput, request, clips, failureMessage))
        return cleanupFailure(AssetImportError::WriteFailure, failureMessage);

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
    for (const auto& clip : clips)
        result.outputs.push_back(target / (request.assetId + "_" + clip.summary.name + ".anim"));
    return result;
}
} // namespace dx::assets
