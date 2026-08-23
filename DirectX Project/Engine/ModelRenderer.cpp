#include "pch.h"
#include "ModelRenderer.h"

#include "Material.h"
#include "Model.h"
#include "ModelAnimation.h"
#include "ModelMesh.h"
#include "Shader.h"
#include "VertexBuffer.h"
#include "IndexBuffer.h"
#include "InstancingBuffer.h"
#include "GameObject.h"
#include "Transform.h"

#include <cmath>

ModelRenderer::ModelRenderer(std::shared_ptr<Shader> shader)
	: Component(ComponentType::ModelRenderer), shader(std::move(shader))
{
	keyframeDesc.speed = 1.0f;
	keyframeDesc.currentFrame = 0;
	keyframeDesc.nextFrame = 0;
	keyframeDesc.ratio = 0.0f;
	keyframeDesc.sumTime = 0.0f;
}

ModelRenderer::~ModelRenderer() = default;

void ModelRenderer::SelectDefaultAnimation(bool restart)
{
	if (!model || model->GetAnimationCount() == 0)
	{
		currentAnimationName.clear();
		keyframeDesc.animIdx = 0;
		if (restart)
		{
			keyframeDesc.currentFrame = 0;
			keyframeDesc.nextFrame = 0;
			keyframeDesc.ratio = 0.0f;
			keyframeDesc.sumTime = 0.0f;
		}
		return;
	}

	const auto first = model->GetAnimationByIndex(0);
	if (!first)
		return;
	currentAnimationName = first->name;
	keyframeDesc.animIdx = 0;
	if (restart)
	{
		keyframeDesc.currentFrame = 0;
		keyframeDesc.nextFrame = first->frameCount > 1 ? 1 : 0;
		keyframeDesc.ratio = 0.0f;
		keyframeDesc.sumTime = 0.0f;
	}
}

void ModelRenderer::SetModel(std::shared_ptr<Model> model)
{
	const std::wstring previousAnimation = currentAnimationName;
	this->model = std::move(model);
	keyframeDesc.speed = 1.0f;
	animationLoop = true;

	if (!this->model)
	{
		currentAnimationName.clear();
		return;
	}

	if (const auto ownerObject = owner.lock())
		ownerObject->GetTransform()->SetDefaultBoundingBox(this->model->GetBoundingBox());

	for (const auto& material : this->model->GetMaterials())
		if (material)
			material->SetShader(shader);

	if (!previousAnimation.empty() &&
		PlayAnimation(previousAnimation, true, 1.0f, true))
		return;
	SelectDefaultAnimation(true);
}

bool ModelRenderer::PlayAnimation(const std::wstring& clipName, bool loop,
	float speed, bool restart)
{
	if (!model || speed <= 0.0f)
		return false;

	for (UINT index = 0; index < model->GetAnimationCount(); ++index)
	{
		const auto animation = model->GetAnimationByIndex(index);
		if (!animation || animation->name != clipName)
			continue;

		const bool changed = currentAnimationName != animation->name ||
			keyframeDesc.animIdx != static_cast<int>(index);
		currentAnimationName = animation->name;
		keyframeDesc.animIdx = static_cast<int>(index);
		keyframeDesc.speed = speed;
		animationLoop = loop;
		if (restart || changed)
		{
			keyframeDesc.currentFrame = 0;
			keyframeDesc.nextFrame = animation->frameCount > 1 ? 1 : 0;
			keyframeDesc.ratio = 0.0f;
			keyframeDesc.sumTime = 0.0f;
		}
		return true;
	}
	return false;
}

InstanceID ModelRenderer::GetInstanceID() const
{
	return std::make_pair(reinterpret_cast<std::uintptr_t>(model.get()),
		reinterpret_cast<std::uintptr_t>(shader.get()));
}

void ModelRenderer::RenderInstancing(std::shared_ptr<class InstancingBuffer>& instancingBuffer)
{
	if (!model)
		return;

	if (pass == 1 || pass == 3)
	{
		const auto transformSRV = model->GetAnimationTransformSRV();
		if (transformSRV)
			shader->GetSRV("TransformMap")->SetResource(transformSRV);
	}

	for (auto& mesh : model->GetMeshes())
	{
		if (mesh->material)
			mesh->material->Update();

		shader->GetScalar("BoneIndex")->SetInt(mesh->boneIndex);
		mesh->vertexBuffer->PushData();
		mesh->indexBuffer->PushData();
		instancingBuffer->PushData();
		shader->DrawIndexedInstanced(0, pass, mesh->indexBuffer->GetIndexCount(),
			instancingBuffer->GetDataCount());
	}
}

void ModelRenderer::Render()
{
	if (!model)
		return;

	if (pass == 1 || pass == 3)
	{
		const auto transformSRV = model->GetAnimationTransformSRV();
		if (transformSRV)
		{
			shader->PushKeyframeData(keyframeDesc);
			shader->GetSRV("TransformMap")->SetResource(transformSRV);
		}
	}

	shader->PushTransformData(TransformDesc{GetTransform()->GetWorldMatrix()});
	for (auto& mesh : model->GetMeshes())
	{
		if (mesh->material)
			mesh->material->Update();

		shader->GetScalar("BoneIndex")->SetInt(mesh->boneIndex);
		const UINT stride = mesh->vertexBuffer->GetStride();
		const UINT offset = mesh->vertexBuffer->GetOffset();
		Global::g_immediateContext->IASetVertexBuffers(0, 1,
			mesh->vertexBuffer->GetVertexBuffer().GetAddressOf(), &stride, &offset);
		Global::g_immediateContext->IASetIndexBuffer(
			mesh->indexBuffer->GetIndexBuffer().Get(), DXGI_FORMAT_R32_UINT, 0);
		shader->DrawIndexed(0, pass, mesh->indexBuffer->GetIndexCount(), 0, 0);
	}
}

void ModelRenderer::Update()
{
	UpdateKeyframeDesc();
}

void ModelRenderer::UpdateKeyframeDesc()
{
	if (!model || model->GetAnimationCount() == 0)
		return;

	if (keyframeDesc.animIdx < 0 ||
		static_cast<UINT>(keyframeDesc.animIdx) >= model->GetAnimationCount())
	{
		SelectDefaultAnimation(true);
	}

	const auto animation = model->GetAnimationByIndex(static_cast<UINT>(keyframeDesc.animIdx));
	if (!animation || animation->frameCount == 0 || animation->frameRate <= 0.0f || keyframeDesc.speed <= 0.0f)
		return;

	const float timePerFrame = 1.0f / (animation->frameRate * keyframeDesc.speed);
	const float framePosition = static_cast<float>(keyframeDesc.currentFrame) +
		(keyframeDesc.sumTime + TimeManager::GetInstance().GetDeltaTime()) / timePerFrame;
	const float lastFrame = static_cast<float>(animation->frameCount - 1u);

	if (animationLoop)
	{
		float wrappedPosition = std::fmod(framePosition, static_cast<float>(animation->frameCount));
		if (wrappedPosition < 0.0f)
			wrappedPosition += static_cast<float>(animation->frameCount);
		keyframeDesc.currentFrame = static_cast<UINT>(wrappedPosition);
		keyframeDesc.nextFrame = (keyframeDesc.currentFrame + 1u) % animation->frameCount;
		keyframeDesc.ratio = wrappedPosition - static_cast<float>(keyframeDesc.currentFrame);
		keyframeDesc.sumTime = keyframeDesc.ratio * timePerFrame;
	}
	else
	{
		const float clampedPosition = (std::min)(framePosition, lastFrame);
		keyframeDesc.currentFrame = static_cast<UINT>(clampedPosition);
		keyframeDesc.nextFrame = keyframeDesc.currentFrame;
		keyframeDesc.ratio = clampedPosition - static_cast<float>(keyframeDesc.currentFrame);
		keyframeDesc.sumTime = keyframeDesc.ratio * timePerFrame;
	}
}
