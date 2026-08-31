#pragma once

#include "Component.h"
#include "Struct.h"

class Model;
class Shader;
class Material;

class ModelRenderer : public Component
{
private:
	using Base = Component;

	std::shared_ptr<Shader>	shader;
	std::shared_ptr<Model>	model;
	UINT8					pass = 0;

	KeyframeDesc keyframeDesc;
	std::wstring currentAnimationName;
	bool animationLoop = true;

private:
	void SelectDefaultAnimation(bool restart);

public: 
	ModelRenderer(std::shared_ptr<Shader> shader);
	virtual ~ModelRenderer();
	bool Init() override;
	void Release() override;

	bool SetModel(std::shared_ptr<Model> model);
	void SetPass(UINT8 pass) { this->pass = pass; }
	bool PlayAnimation(const std::wstring& clipName, bool loop = true,
		float speed = 1.0f, bool restart = true);
	const std::wstring& GetCurrentAnimationName() const { return currentAnimationName; }

	KeyframeDesc& GetKeyFrameDesc() { return keyframeDesc; }
	InstanceID GetInstanceID() const;
	std::shared_ptr<Model>& GetModel() { return model; }
	std::shared_ptr<Shader>& GetShader() { return shader; }

	void RenderInstancing(std::shared_ptr<class InstancingBuffer>& instancingBuffer);
	void UpdateKeyframeDesc();

	virtual void Update() override;
	virtual void Render() override;
};

