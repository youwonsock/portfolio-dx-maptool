#pragma once

class SpaceDivideTree;
class ObjectManager;

#include "DepthMapShadow.h"

class MapRenderer
{
private:
	std::shared_ptr<Shader> terrainShader;
	std::shared_ptr<Shader> objectShader;

	Matrix view;
	Matrix proj;

	LightDesc lightDesc;


	// sky box
	std::shared_ptr<Shader> skyboxShader;
	std::shared_ptr<Texture> cubemapTexture;
	ComPtr<ID3DX11EffectShaderResourceVariable> cubemapSRV;
	TransformDesc transformDesc;

	std::shared_ptr<Mesh> box;

	// 환경 매핑
	std::shared_ptr<Mesh> mappingMesh;

	// Shadow map
	DepthMapShadow depthMapShadow;
	bool normalMappingEnabled = true;
	bool environmentMappingEnabled = true;
	bool shadowEnabled = true;

public:
	void Update();
	bool Init(const Cube& terrainBounds);
	void Release();
	void Render();

	bool BeginShadow(const Cube& terrainBounds);
	bool EndShadow();
	Camera* GetShadowCamera();
	UINT GetShadowResolution() const;
	ID3D11ShaderResourceView* GetShadowMapSrv() const;
	void SetNormalMappingEnabled(bool enabled);
	void SetEnvironmentMappingEnabled(bool enabled) { environmentMappingEnabled = enabled; }
	void SetShadowEnabled(bool enabled);
	bool IsNormalMappingEnabled() const { return normalMappingEnabled; }
	bool IsEnvironmentMappingEnabled() const { return environmentMappingEnabled; }
	bool IsShadowEnabled() const { return shadowEnabled; }

	MapRenderer();
	~MapRenderer();
};

