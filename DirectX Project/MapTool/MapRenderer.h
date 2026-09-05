#pragma once

#include "Engine/Camera.h"
#include "Engine/RenderTarget.h"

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

	// Environment-mapping marker mesh.
	std::shared_ptr<Mesh> mappingMesh;

	// Shadow map resources are private to the map renderer.
	Matrix lightView = Matrix::Identity;
	Matrix lightProj = Matrix::Identity;
	Matrix textureMatrix = Matrix::Identity;
	Matrix shadowMatrix = Matrix::Identity;
	Camera shadowCamera;
	UINT shadowResolution = 2048;
	RenderTarget shadowRenderTarget;
	bool normalMappingEnabled = true;
	bool environmentMappingEnabled = true;
	bool environmentProbeVisible = true;
	float environmentProbeScale = 4.0f;
	bool shadowEnabled = true;

	bool InitShadow(const Cube& terrainBounds, const Vector3& lightDirection);
	bool UpdateShadow(const Cube& terrainBounds, const Vector3& lightDirection);
	void ReleaseShadow();
	bool InitSkybox();
	void ReleaseSkybox();
	void RenderEnvironmentProbe();
	void RenderSkybox();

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
	void SetEnvironmentProbeVisible(bool visible) { environmentProbeVisible = visible; }
	void SetEnvironmentProbeScale(float scale) { environmentProbeScale = scale; }
	void SetShadowEnabled(bool enabled);
	bool IsNormalMappingEnabled() const { return normalMappingEnabled; }
	bool IsEnvironmentMappingEnabled() const { return environmentMappingEnabled; }
	bool IsEnvironmentProbeVisible() const { return environmentProbeVisible; }
	float GetEnvironmentProbeScale() const { return environmentProbeScale; }
	bool IsShadowEnabled() const { return shadowEnabled; }

	MapRenderer();
	~MapRenderer();
};

