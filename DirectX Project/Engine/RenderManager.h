#pragma once

#include "Singleton.hpp"
#include "Struct.h"

class Shader;

// Compatibility facade for the original sample applications. Constant-buffer
// ownership now lives in Shader, so this class only forwards the legacy calls.
class RenderManager : public Singleton<RenderManager>
{
private:
	friend class Singleton<RenderManager>;
	RenderManager() = default;

public:
	void Init(const std::shared_ptr<Shader>& shader);
	void Update();
	void SetShader(const std::shared_ptr<Shader>& shader);

	void PushGlobalData(const Matrix& view, const Matrix& projection);
	void PushTransformData(const TransformDesc& desc);
	void PushLightData(const LightDesc& desc);
	void PushMaterialData(const MaterialDesc& desc);
	void PushBoneData(const BoneDesc& desc);
	void PushKeyframeData(const KeyframeDesc& desc);
	void PushInstancedKeyFrameData(const InstancedKeyFrameDesc& desc);
	void PushTweenData(const TweenDesc& desc);
	void PushInstancedTweenData(const InstancedTweenDesc& desc);

private:
	std::shared_ptr<Shader> shader;
};
