#include "pch.h"
#include "RenderManager.h"

#include "Camera.h"
#include "CameraManager.h"
#include "Shader.h"

void RenderManager::Init(const std::shared_ptr<Shader>& shader)
{
	SetShader(shader);
}

void RenderManager::Update()
{
	const auto camera = CameraManager::GetInstance().GetMainCamera();
	if (shader && camera)
		shader->PushGlobalData(camera->viewMatrix, camera->projectionMatrix);
}

void RenderManager::SetShader(const std::shared_ptr<Shader>& shader)
{
	this->shader = shader;
}

void RenderManager::PushGlobalData(const Matrix& view, const Matrix& projection)
{
	if (shader) shader->PushGlobalData(view, projection);
}

void RenderManager::PushTransformData(const TransformDesc& desc)
{
	if (shader) shader->PushTransformData(desc);
}

void RenderManager::PushLightData(const LightDesc& desc)
{
	if (shader) shader->PushLightData(desc);
}

void RenderManager::PushMaterialData(const MaterialDesc& desc)
{
	if (shader) shader->PushMaterialData(desc);
}

void RenderManager::PushBoneData(const BoneDesc& desc)
{
	if (shader) shader->PushBoneData(desc);
}

void RenderManager::PushKeyframeData(const KeyframeDesc& desc)
{
	if (shader) shader->PushKeyframeData(desc);
}

void RenderManager::PushInstancedKeyFrameData(const InstancedKeyFrameDesc& desc)
{
	if (shader) shader->PushInstancedKeyFrameData(desc);
}

void RenderManager::PushTweenData(const TweenDesc& desc)
{
	if (shader) shader->PushTweenData(desc);
}

void RenderManager::PushInstancedTweenData(const InstancedTweenDesc& desc)
{
	if (shader) shader->PushInstancedTweenData(desc);
}
