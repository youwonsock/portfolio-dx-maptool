#pragma once
#include "Struct.h"

template <typename T>
class ConstantBuffer;

class Shader : public std::enable_shared_from_this<Shader>, public ResourceBase
{
public:
	Shader();
	Shader(std::wstring file);
	~Shader();

	std::wstring GetFile();
	ComPtr<ID3DX11Effect> Effect();

	void Draw(UINT technique, UINT pass, UINT vertexCount, UINT startVertexLocation = 0);
	void DrawIndexed(UINT technique, UINT pass, UINT indexCount, UINT startIndexLocation = 0, INT baseVertexLocation = 0);
	void DrawInstanced(UINT technique, UINT pass, UINT vertexCountPerInstance, UINT instanceCount, UINT startVertexLocation = 0, UINT startInstanceLocation = 0);
	void DrawIndexedInstanced(UINT technique, UINT pass, UINT indexCountPerInstance, UINT instanceCount, UINT startIndexLocation = 0, INT baseVertexLocation = 0, UINT startInstanceLocation = 0);

	void Dispatch(UINT technique, UINT pass, UINT x, UINT y, UINT z);

	ComPtr<ID3DX11EffectVariable> GetVariable(std::string name);
	ComPtr<ID3DX11EffectScalarVariable> GetScalar(std::string name);
	ComPtr<ID3DX11EffectVectorVariable> GetVector(std::string name);
	ComPtr<ID3DX11EffectMatrixVariable> GetMatrix(std::string name);
	ComPtr<ID3DX11EffectStringVariable> GetString(std::string name);
	ComPtr<ID3DX11EffectShaderResourceVariable> GetSRV(std::string name);
	ComPtr<ID3DX11EffectRenderTargetViewVariable> GetRTV(std::string name);
	ComPtr<ID3DX11EffectDepthStencilViewVariable> GetDSV(std::string name);
	ComPtr<ID3DX11EffectUnorderedAccessViewVariable> GetUAV(std::string name);
	ComPtr<ID3DX11EffectConstantBuffer> GetConstantBuffer(std::string name);
	ComPtr<ID3DX11EffectShaderVariable> GetShader(std::string name);
	ComPtr<ID3DX11EffectBlendVariable> GetBlend(std::string name);
	ComPtr<ID3DX11EffectDepthStencilVariable> GetDepthStencil(std::string name);
	ComPtr<ID3DX11EffectRasterizerVariable> GetRasterizer(std::string name);
	ComPtr<ID3DX11EffectSamplerVariable> GetSampler(std::string name);

	bool PushGlobalData(const Matrix& view, const Matrix& projection);
	bool PushTransformData(const TransformDesc& desc);
	bool PushLightData(const LightDesc& desc);
	bool PushMaterialData(const MaterialDesc& desc);
	bool PushBoneData(const BoneDesc& desc);
	bool PushKeyframeData(const KeyframeDesc& desc);
	bool PushInstancedKeyFrameData(const InstancedKeyFrameDesc& desc);
	bool PushShadowData(const ShadowDesc& desc);

	// resource base override
	virtual bool Load(const std::wstring& path) override;
private:
	struct StateBlock
	{
		ComPtr<ID3D11RasterizerState> RSRasterizerState;
		ComPtr<ID3D11BlendState> OMBlendState;
		FLOAT OMBlendFactor[4]{};
		UINT OMSampleMask = 0;
		ComPtr<ID3D11DepthStencilState> OMDepthStencilState;
		UINT OMStencilRef = 0;
	};

	struct PassData
	{
		std::wstring name;
		ID3DX11EffectPass* pass = nullptr;
		D3DX11_PASS_DESC desc{};

		ComPtr<ID3D11InputLayout> inputLayout;
		D3DX11_PASS_SHADER_DESC passVsDesc{};
		D3DX11_EFFECT_SHADER_DESC effectVsDesc{};
		std::vector<D3D11_SIGNATURE_PARAMETER_DESC> signatureDescs;

		D3DX11_STATE_BLOCK_MASK stateblockMask{};
		std::shared_ptr<StateBlock> stateBlock;

		void Draw(UINT vertexCount, UINT startVertexLocation = 0);
		void DrawIndexed(UINT indexCount, UINT startIndexLocation = 0, INT baseVertexLocation = 0);
		void DrawInstanced(UINT vertexCountPerInstance, UINT instanceCount,
			UINT startVertexLocation = 0, UINT startInstanceLocation = 0);
		void DrawIndexedInstanced(UINT indexCountPerInstance, UINT instanceCount,
			UINT startIndexLocation = 0, INT baseVertexLocation = 0,
			UINT startInstanceLocation = 0);

		void Dispatch(UINT x, UINT y, UINT z);

	private:
		void BeginDraw();
		void EndDraw();
	};

	struct TechniqueData
	{
		std::wstring name;
		D3DX11_TECHNIQUE_DESC desc{};
		ComPtr<ID3DX11EffectTechnique> technique;
		std::vector<PassData> passes;
	};

	bool InitEffect();
	void Release();
	PassData* FindPass(UINT technique, UINT pass) noexcept;
	ComPtr<ID3D11InputLayout> CreateInputLayout(ComPtr<ID3DBlob> fxBlob, D3DX11_EFFECT_SHADER_DESC* effectVsDesc, std::vector<D3D11_SIGNATURE_PARAMETER_DESC>& params);

private:
	std::wstring file;
	ShaderDesc shaderDesc;
	D3DX11_EFFECT_DESC effectDesc;
	std::shared_ptr<StateBlock> initialStateBlock;
	std::vector<TechniqueData> techniques;

	std::shared_ptr<ConstantBuffer<GlobalDesc>> globalBuffer						= nullptr;
	std::shared_ptr<ConstantBuffer<TransformDesc>> transformBuffer					= nullptr;
	std::shared_ptr<ConstantBuffer<LightDesc>> lightBuffer							= nullptr;
	std::shared_ptr<ConstantBuffer<MaterialDesc>> materialBuffer					= nullptr;
	std::shared_ptr<ConstantBuffer<BoneDesc>> boneBuffer							= nullptr;
	std::shared_ptr<ConstantBuffer<KeyframeDesc>> keyframeBuffer					= nullptr;
	std::shared_ptr<ConstantBuffer<InstancedKeyFrameDesc>> instancedKeyframeBuffer	= nullptr;
	std::shared_ptr<ConstantBuffer<ShadowDesc>> shadowBuffer						= nullptr;

	ComPtr<ID3DX11EffectConstantBuffer> globalEffectBuffer				= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> transformEffectBuffer			= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> lightEffectBuffer				= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> materialEffectBuffer			= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> boneEffectBuffer				= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> keyframeEffectBuffer			= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> instancedKeyframeEffectBuffer	= nullptr;
	ComPtr<ID3DX11EffectConstantBuffer> shadowEffectBuffer				= nullptr;

	TransformDesc transformDesc;
	GlobalDesc globalDesc;
	LightDesc lightDesc;
	MaterialDesc materialDesc;
	BoneDesc boneDesc;
	KeyframeDesc keyframeDesc;
	InstancedKeyFrameDesc instancedKeyframeDesc;
	ShadowDesc shadowDesc;
};
