#include "pch.h"
#include "ModelRenderer.h"

#include "Material.h"
#include "Texture.h"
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

bool ModelRenderer::Init()
{
	if (!shader || !model || !shader->GetScalar("BoneIndex"))
		return false;
	const auto ownerObject = owner.lock();
	if (!ownerObject || !ownerObject->GetTransform())
		return false;
	if (!model->GetBoundingBox())
		return false;
	for (const auto& material : model->GetMaterials())
	{
		if (!material || !material->GetDiffuseMap() || !material->GetDiffuseMap()->GetShaderResourceView())
			return false;
		material->SetShader(shader);
	}
	for (const auto& mesh : model->GetMeshes())
		if (!mesh || !mesh->material || !mesh->vertexBuffer || !mesh->indexBuffer)
			return false;
	ownerObject->GetTransform()->SetDefaultBoundingBox(model->GetBoundingBox());
	return true;
}

void ModelRenderer::Release()
{
	model.reset();
	shader.reset();
	currentAnimationName.clear();
	keyframeDesc = {};
	keyframeDesc.speed = 1.0f;
	pass = 0;
}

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

bool ModelRenderer::SetModel(std::shared_ptr<Model> model)
{
	const std::wstring previousAnimation = currentAnimationName;
	if (!model)
		return false;
	// A live object may be re-bound after an animation import.  Do not hide a
	// removed, explicitly selected clip by silently switching to the first
	// available animation.
	if (!previousAnimation.empty() && !model->GetAnimationByName(previousAnimation))
		return false;
	this->model = std::move(model);
	keyframeDesc.speed = 1.0f;
	animationLoop = true;

	if (const auto ownerObject = owner.lock(); ownerObject && ownerObject->GetTransform())
		ownerObject->GetTransform()->SetDefaultBoundingBox(this->model->GetBoundingBox());

	for (const auto& material : this->model->GetMaterials())
		if (material)
			material->SetShader(shader);

	if (!previousAnimation.empty() &&
		PlayAnimation(previousAnimation, true, 1.0f, true))
		return true;
	SelectDefaultAnimation(true);
	return true;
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
	if (!model || !shader || !instancingBuffer || !Global::g_immediateContext)
		return;

	if (pass == 1 || pass == 3)
	{
		const auto transformSRV = model->GetAnimationTransformSRV();
		auto transformMap = shader->GetSRV("TransformMap");
		if (!transformSRV || !transformMap || FAILED(transformMap->SetResource(transformSRV)))
			return;
	}

	for (auto& mesh : model->GetMeshes())
	{
		if (!mesh || !mesh->material || !mesh->vertexBuffer || !mesh->indexBuffer)
			return;
		if (!mesh->material->Update())
			return;

		auto boneIndex = shader->GetScalar("BoneIndex");
		if (!boneIndex)
			return;
		boneIndex->SetInt(mesh->boneIndex);
		mesh->vertexBuffer->PushData();
		mesh->indexBuffer->PushData();
		if (!instancingBuffer->PushData())
			return;
		shader->DrawIndexedInstanced(0, pass, mesh->indexBuffer->GetIndexCount(),
			instancingBuffer->GetDataCount());
	}
}

void ModelRenderer::Render()
{
	if (!model || !shader || !GetTransform() || !Global::g_immediateContext)
		return;

	if (pass == 1 || pass == 3)
	{
		const auto transformSRV = model->GetAnimationTransformSRV();
		auto transformMap = shader->GetSRV("TransformMap");
		if (!transformSRV || !transformMap || FAILED(transformMap->SetResource(transformSRV)) ||
			!shader->PushKeyframeData(keyframeDesc))
			return;
	}

	if (!shader->PushTransformData(TransformDesc{GetTransform()->GetWorldMatrix()}))
		return;
	for (auto& mesh : model->GetMeshes())
	{
		if (!mesh || !mesh->material || !mesh->vertexBuffer || !mesh->indexBuffer)
			return;
		if (!mesh->material->Update())
			return;

		auto boneIndex = shader->GetScalar("BoneIndex");
		if (!boneIndex)
			return;
		boneIndex->SetInt(mesh->boneIndex);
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
