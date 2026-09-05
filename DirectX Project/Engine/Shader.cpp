#include "pch.h"
#include "Shader.h"

#include "DXCore/AssetLocator.h"
#include "ShaderManager.h"
#include "ConstantBuffer.h"

Shader::Shader() : ResourceBase(ResourceType::Shader)
{
}

Shader::Shader(std::wstring requestedFile) : ResourceBase(ResourceType::Shader)
{
	std::filesystem::path requested(requestedFile);
	if (!requested.is_absolute())
		requested = dx::AssetLocator::Instance().Root() / L"Shader" / requested;
	file = requested.lexically_normal().wstring();
}

Shader::~Shader()
{
	Release();
}

void Shader::PassData::Draw(UINT vertexCount, UINT startVertexLocation)
{
	if (!pass || !Global::g_immediateContext)
		return;
	BeginDraw();
	Global::g_immediateContext->Draw(vertexCount, startVertexLocation);
	EndDraw();
}

void Shader::PassData::DrawIndexed(UINT indexCount, UINT startIndexLocation, INT baseVertexLocation)
{
	if (!pass || !Global::g_immediateContext)
		return;
	BeginDraw();
	Global::g_immediateContext->DrawIndexed(indexCount, startIndexLocation, baseVertexLocation);
	EndDraw();
}

void Shader::PassData::DrawInstanced(UINT vertexCountPerInstance, UINT instanceCount,
	UINT startVertexLocation, UINT startInstanceLocation)
{
	if (!pass || !Global::g_immediateContext)
		return;
	BeginDraw();
	Global::g_immediateContext->DrawInstanced(
		vertexCountPerInstance, instanceCount, startVertexLocation, startInstanceLocation);
	EndDraw();
}

void Shader::PassData::DrawIndexedInstanced(UINT indexCountPerInstance, UINT instanceCount,
	UINT startIndexLocation, INT baseVertexLocation, UINT startInstanceLocation)
{
	if (!pass || !Global::g_immediateContext)
		return;
	BeginDraw();
	Global::g_immediateContext->DrawIndexedInstanced(
		indexCountPerInstance, instanceCount, startIndexLocation,
		baseVertexLocation, startInstanceLocation);
	EndDraw();
}

void Shader::PassData::BeginDraw()
{
	if (!pass || !Global::g_immediateContext)
		return;

	pass->ComputeStateBlockMask(&stateblockMask);
	Global::g_immediateContext->IASetInputLayout(inputLayout.Get());
	pass->Apply(0, Global::g_immediateContext.Get());
}

void Shader::PassData::EndDraw()
{
	if (!Global::g_immediateContext)
		return;

	if (stateblockMask.RSRasterizerState == 1 && stateBlock)
		Global::g_immediateContext->RSSetState(stateBlock->RSRasterizerState.Get());

	if (stateblockMask.OMDepthStencilState == 1 && stateBlock)
		Global::g_immediateContext->OMSetDepthStencilState(
			stateBlock->OMDepthStencilState.Get(), stateBlock->OMStencilRef);

	if (stateblockMask.OMBlendState == 1 && stateBlock)
		Global::g_immediateContext->OMSetBlendState(
			stateBlock->OMBlendState.Get(), stateBlock->OMBlendFactor, stateBlock->OMSampleMask);

	Global::g_immediateContext->HSSetShader(nullptr, nullptr, 0);
	Global::g_immediateContext->DSSetShader(nullptr, nullptr, 0);
	Global::g_immediateContext->GSSetShader(nullptr, nullptr, 0);
}

void Shader::PassData::Dispatch(UINT x, UINT y, UINT z)
{
	if (!pass || !Global::g_immediateContext)
		return;

	pass->Apply(0, Global::g_immediateContext.Get());
	Global::g_immediateContext->Dispatch(x, y, z);

	ID3D11ShaderResourceView* nullResource[1] = { nullptr };
	Global::g_immediateContext->CSSetShaderResources(0, 1, nullResource);

	ID3D11UnorderedAccessView* nullUav[1] = { nullptr };
	Global::g_immediateContext->CSSetUnorderedAccessViews(0, 1, nullUav, nullptr);
	Global::g_immediateContext->CSSetShader(nullptr, nullptr, 0);
}

std::wstring Shader::GetFile()
{
	return file; 
}

ComPtr<ID3DX11Effect> Shader::Effect()
{
	return shaderDesc.effect; 
}

bool Shader::InitEffect()
{
	if (!Global::g_immediateContext || !Global::g_device || file.empty())
		return false;
	techniques.clear();
	initialStateBlock = std::make_shared<StateBlock>();
	Global::g_immediateContext->RSGetState(initialStateBlock->RSRasterizerState.GetAddressOf());
	Global::g_immediateContext->OMGetBlendState(initialStateBlock->OMBlendState.GetAddressOf(), initialStateBlock->OMBlendFactor, &initialStateBlock->OMSampleMask);
	Global::g_immediateContext->OMGetDepthStencilState(initialStateBlock->OMDepthStencilState.GetAddressOf(), &initialStateBlock->OMStencilRef);
	const auto loaded = ShaderManager::GetInstance().GetEffect(file);
	if (!loaded)
		return false;
	shaderDesc = *loaded;
	if (!shaderDesc.effect || !shaderDesc.blob)
		return false;

	if (FAILED(shaderDesc.effect->GetDesc(&effectDesc)))
		return false;
	for (UINT t = 0; t < effectDesc.Techniques; t++)
	{
		TechniqueData technique;
		technique.technique = shaderDesc.effect->GetTechniqueByIndex(t);
		if (!technique.technique || FAILED(technique.technique->GetDesc(&technique.desc)))
			return false;
		technique.name = Utils::StringToWString(technique.desc.Name);

		for (UINT p = 0; p < technique.desc.Passes; p++)
		{
			PassData pass;
			pass.pass = technique.technique->GetPassByIndex(p);
			if (!pass.pass || FAILED(pass.pass->GetDesc(&pass.desc)) ||
				FAILED(pass.pass->GetVertexShaderDesc(&pass.passVsDesc)) ||
				!pass.passVsDesc.pShaderVariable)
				return false;
			pass.name = Utils::StringToWString(pass.desc.Name);
			if (FAILED(pass.passVsDesc.pShaderVariable->GetShaderDesc(pass.passVsDesc.ShaderIndex, &pass.effectVsDesc)))
				return false;

			for (UINT s = 0; s < pass.effectVsDesc.NumInputSignatureEntries; s++)
			{
				D3D11_SIGNATURE_PARAMETER_DESC desc;

				HRESULT hr = pass.passVsDesc.pShaderVariable->GetInputSignatureElementDesc(pass.passVsDesc.ShaderIndex, s, &desc);
				
				if (FAILED(hr))
					return false;

				pass.signatureDescs.push_back(desc);
			}

			pass.inputLayout = CreateInputLayout(shaderDesc.blob, &pass.effectVsDesc, pass.signatureDescs);
			if (!pass.inputLayout && !pass.signatureDescs.empty())
				return false;
			pass.stateBlock = initialStateBlock;

			technique.passes.push_back(pass);
		}

		techniques.push_back(technique);
	}

	for (UINT i = 0; i < effectDesc.ConstantBuffers; i++)
	{
		ID3DX11EffectConstantBuffer* iBuffer;
		iBuffer = shaderDesc.effect->GetConstantBufferByIndex(i);

		D3DX11_EFFECT_VARIABLE_DESC vDesc;
		iBuffer->GetDesc(&vDesc);
	}

	for (UINT i = 0; i < effectDesc.GlobalVariables; i++)
	{
		ID3DX11EffectVariable* effectVariable;
		effectVariable = shaderDesc.effect->GetVariableByIndex(i);

		D3DX11_EFFECT_VARIABLE_DESC vDesc;
		effectVariable->GetDesc(&vDesc);
	}

	auto initGlobal = [&]() -> bool
	{
		globalEffectBuffer = GetConstantBuffer("GlobalBuffer");
		if (!globalEffectBuffer || !globalEffectBuffer->IsValid()) { globalEffectBuffer.Reset(); return true; }
		globalBuffer = std::make_shared<ConstantBuffer<GlobalDesc>>(Global::g_device, Global::g_immediateContext);
		return globalBuffer->Init();
	};
	auto initTransform = [&]() -> bool
	{
		transformEffectBuffer = GetConstantBuffer("TransformBuffer");
		if (!transformEffectBuffer || !transformEffectBuffer->IsValid()) { transformEffectBuffer.Reset(); return true; }
		transformBuffer = std::make_shared<ConstantBuffer<TransformDesc>>(Global::g_device, Global::g_immediateContext);
		return transformBuffer->Init();
	};
	auto initLight = [&]() -> bool
	{
		lightEffectBuffer = GetConstantBuffer("LightBuffer");
		if (!lightEffectBuffer || !lightEffectBuffer->IsValid()) { lightEffectBuffer.Reset(); return true; }
		lightBuffer = std::make_shared<ConstantBuffer<LightDesc>>(Global::g_device, Global::g_immediateContext);
		return lightBuffer->Init();
	};
	auto initMaterial = [&]() -> bool
	{
		materialEffectBuffer = GetConstantBuffer("MaterialBuffer");
		if (!materialEffectBuffer || !materialEffectBuffer->IsValid()) { materialEffectBuffer.Reset(); return true; }
		materialBuffer = std::make_shared<ConstantBuffer<MaterialDesc>>(Global::g_device, Global::g_immediateContext);
		return materialBuffer->Init();
	};
	auto initBone = [&]() -> bool
	{
		boneEffectBuffer = GetConstantBuffer("BoneBuffer");
		if (!boneEffectBuffer || !boneEffectBuffer->IsValid()) { boneEffectBuffer.Reset(); return true; }
		boneBuffer = std::make_shared<ConstantBuffer<BoneDesc>>(Global::g_device, Global::g_immediateContext);
		return boneBuffer->Init();
	};
	auto initKeyframe = [&]() -> bool
	{
		keyframeEffectBuffer = GetConstantBuffer("KeyframeBuffer");
		if (!keyframeEffectBuffer || !keyframeEffectBuffer->IsValid()) { keyframeEffectBuffer.Reset(); return true; }
		keyframeBuffer = std::make_shared<ConstantBuffer<KeyframeDesc>>(Global::g_device, Global::g_immediateContext);
		return keyframeBuffer->Init();
	};
	auto initInstancedKeyframe = [&]() -> bool
	{
		instancedKeyframeEffectBuffer = GetConstantBuffer("InstancedKeyframeBuffer");
		if (!instancedKeyframeEffectBuffer || !instancedKeyframeEffectBuffer->IsValid()) { instancedKeyframeEffectBuffer.Reset(); return true; }
		instancedKeyframeBuffer = std::make_shared<ConstantBuffer<InstancedKeyFrameDesc>>(Global::g_device, Global::g_immediateContext);
		return instancedKeyframeBuffer->Init();
	};
	auto initShadow = [&]() -> bool
	{
		shadowEffectBuffer = GetConstantBuffer("ShadowBuffer");
		if (!shadowEffectBuffer || !shadowEffectBuffer->IsValid()) { shadowEffectBuffer.Reset(); return true; }
		shadowBuffer = std::make_shared<ConstantBuffer<ShadowDesc>>(Global::g_device, Global::g_immediateContext);
		return shadowBuffer->Init();
	};
	if (!initGlobal() || !initTransform() || !initLight() || !initMaterial() ||
		!initBone() || !initKeyframe() || !initInstancedKeyframe() || !initShadow())
	{
		Release();
		return false;
	}
	return true;
}

ComPtr<ID3D11InputLayout> Shader::CreateInputLayout(ComPtr<ID3DBlob> fxBlob, D3DX11_EFFECT_SHADER_DESC* effectVsDesc, std::vector<D3D11_SIGNATURE_PARAMETER_DESC>& params)
{
	if (!fxBlob || !effectVsDesc || !effectVsDesc->pBytecode || effectVsDesc->BytecodeLength == 0 || !Global::g_device)
		return nullptr;

	std::vector<D3D11_INPUT_ELEMENT_DESC> inputLayoutDesc;

	for (D3D11_SIGNATURE_PARAMETER_DESC& paramDesc : params)
	{
		D3D11_INPUT_ELEMENT_DESC elementDesc{};
		elementDesc.SemanticName = paramDesc.SemanticName;
		elementDesc.SemanticIndex = paramDesc.SemanticIndex;
		elementDesc.InputSlot = 0;
		elementDesc.AlignedByteOffset = D3D11_APPEND_ALIGNED_ELEMENT;
		elementDesc.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
		elementDesc.InstanceDataStepRate = 0;

		if (paramDesc.Mask == 1)
		{
			if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_UINT32)
				elementDesc.Format = DXGI_FORMAT_R32_UINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_SINT32)
				elementDesc.Format = DXGI_FORMAT_R32_SINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32)
				elementDesc.Format = DXGI_FORMAT_R32_FLOAT;
		}
		else if (paramDesc.Mask <= 3)
		{
			if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_UINT32)
				elementDesc.Format = DXGI_FORMAT_R32G32_UINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_SINT32)
				elementDesc.Format = DXGI_FORMAT_R32G32_SINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32)
				elementDesc.Format = DXGI_FORMAT_R32G32_FLOAT;
		}
		else if (paramDesc.Mask <= 7)
		{
			if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_UINT32)
				elementDesc.Format = DXGI_FORMAT_R32G32B32_UINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_SINT32)
				elementDesc.Format = DXGI_FORMAT_R32G32B32_SINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32)
				elementDesc.Format = DXGI_FORMAT_R32G32B32_FLOAT;
		}
		else if (paramDesc.Mask <= 15)
		{
			if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_UINT32)
				elementDesc.Format = DXGI_FORMAT_R32G32B32A32_UINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_SINT32)
				elementDesc.Format = DXGI_FORMAT_R32G32B32A32_SINT;
			else if (paramDesc.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32)
				elementDesc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
		}

		std::string name = paramDesc.SemanticName;
		std::transform(name.begin(), name.end(), name.begin(), ::toupper);

		if (name == "POSITION")
		{
			elementDesc.Format = DXGI_FORMAT_R32G32B32_FLOAT;
		}

		if (Utils::StartsWith(name, "INST") == true)
		{
			elementDesc.InputSlot = 1;
			elementDesc.AlignedByteOffset = D3D11_APPEND_ALIGNED_ELEMENT;
			elementDesc.InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA;
			elementDesc.InstanceDataStepRate = 1;
		}

		if (Utils::StartsWith(name, "SV_") == false)
			inputLayoutDesc.push_back(elementDesc);
	}

	const void* code = effectVsDesc->pBytecode;
	const UINT codeSize = effectVsDesc->BytecodeLength;
	if (inputLayoutDesc.size() > 0)
	{
		ComPtr<ID3D11InputLayout> inputLayout;

		HRESULT hr = Global::g_device->CreateInputLayout
		(
			&inputLayoutDesc[0]
			, inputLayoutDesc.size()
			, code
			, codeSize
			, inputLayout.GetAddressOf()
		);

		if (FAILED(hr))
		{
			Utils::ShowErrorMessage(hr);
			return nullptr;
		}

		return inputLayout;
	}

	return nullptr;
}

void Shader::Draw(UINT technique, UINT pass, UINT vertexCount, UINT startVertexLocation)
{
	if (auto* passData = FindPass(technique, pass))
		passData->Draw(vertexCount, startVertexLocation);
}

void Shader::DrawIndexed(UINT technique, UINT pass, UINT indexCount, UINT startIndexLocation, INT baseVertexLocation)
{
	if (auto* passData = FindPass(technique, pass))
		passData->DrawIndexed(indexCount, startIndexLocation, baseVertexLocation);
}

void Shader::DrawInstanced(UINT technique, UINT pass, UINT vertexCountPerInstance, UINT instanceCount, UINT startVertexLocation, UINT startInstanceLocation)
{
	if (auto* passData = FindPass(technique, pass))
		passData->DrawInstanced(vertexCountPerInstance, instanceCount,
			startVertexLocation, startInstanceLocation);
}

void Shader::DrawIndexedInstanced(UINT technique, UINT pass, UINT indexCountPerInstance, UINT instanceCount, UINT startIndexLocation, INT baseVertexLocation, UINT startInstanceLocation)
{
	if (auto* passData = FindPass(technique, pass))
		passData->DrawIndexedInstanced(indexCountPerInstance, instanceCount,
			startIndexLocation, baseVertexLocation, startInstanceLocation);
}

void Shader::Dispatch(UINT technique, UINT pass, UINT x, UINT y, UINT z)
{
	if (auto* passData = FindPass(technique, pass))
		passData->Dispatch(x, y, z);
}

Shader::PassData* Shader::FindPass(UINT technique, UINT pass) noexcept
{
	if (technique >= techniques.size() || pass >= techniques[technique].passes.size())
		return nullptr;
	return &techniques[technique].passes[pass];
}

ComPtr<ID3DX11EffectVariable> Shader::GetVariable(std::string name)
{
	if (!shaderDesc.effect)
		return nullptr;
	auto variable = shaderDesc.effect->GetVariableByName(name.c_str());
	return variable && variable->IsValid() ? variable : nullptr;
}

ComPtr<ID3DX11EffectScalarVariable> Shader::GetScalar(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsScalar() : nullptr;
}

ComPtr<ID3DX11EffectVectorVariable> Shader::GetVector(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsVector() : nullptr;
}

ComPtr<ID3DX11EffectMatrixVariable> Shader::GetMatrix(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsMatrix() : nullptr;
}

ComPtr<ID3DX11EffectStringVariable> Shader::GetString(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsString() : nullptr;
}

ComPtr<ID3DX11EffectShaderResourceVariable> Shader::GetSRV(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsShaderResource() : nullptr;
}

ComPtr<ID3DX11EffectRenderTargetViewVariable> Shader::GetRTV(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsRenderTargetView() : nullptr;
}

ComPtr<ID3DX11EffectDepthStencilViewVariable> Shader::GetDSV(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsDepthStencilView() : nullptr;
}

ComPtr<ID3DX11EffectConstantBuffer> Shader::GetConstantBuffer(std::string name)
{
	if (!shaderDesc.effect)
		return nullptr;
	auto buffer = shaderDesc.effect->GetConstantBufferByName(name.c_str());
	return buffer && buffer->IsValid() ? buffer : nullptr;
}

ComPtr<ID3DX11EffectShaderVariable> Shader::GetShader(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsShader() : nullptr;
}

ComPtr<ID3DX11EffectBlendVariable> Shader::GetBlend(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsBlend() : nullptr;
}

ComPtr<ID3DX11EffectDepthStencilVariable> Shader::GetDepthStencil(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsDepthStencil() : nullptr;
}

ComPtr<ID3DX11EffectRasterizerVariable> Shader::GetRasterizer(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsRasterizer() : nullptr;
}

ComPtr<ID3DX11EffectSamplerVariable> Shader::GetSampler(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsSampler() : nullptr;
}

ComPtr<ID3DX11EffectUnorderedAccessViewVariable> Shader::GetUAV(std::string name)
{
	auto variable = GetVariable(name);
	return variable ? variable->AsUnorderedAccessView() : nullptr;
}

bool Shader::Load(const std::wstring& path)
{
	if (path.empty())
		return false;
	Release();
	file = path;
	if (!InitEffect())
	{
		Release();
		return false;
	}
	this->path = path;
	return true;
}

void Shader::Release()
{
	if (globalBuffer) globalBuffer->Release();
	if (transformBuffer) transformBuffer->Release();
	if (lightBuffer) lightBuffer->Release();
	if (materialBuffer) materialBuffer->Release();
	if (boneBuffer) boneBuffer->Release();
	if (keyframeBuffer) keyframeBuffer->Release();
	if (instancedKeyframeBuffer) instancedKeyframeBuffer->Release();
	if (shadowBuffer) shadowBuffer->Release();
	globalBuffer.reset(); transformBuffer.reset(); lightBuffer.reset(); materialBuffer.reset();
	boneBuffer.reset(); keyframeBuffer.reset(); instancedKeyframeBuffer.reset(); shadowBuffer.reset();
	globalEffectBuffer.Reset(); transformEffectBuffer.Reset(); lightEffectBuffer.Reset();
	materialEffectBuffer.Reset(); boneEffectBuffer.Reset(); keyframeEffectBuffer.Reset();
	instancedKeyframeEffectBuffer.Reset(); shadowEffectBuffer.Reset();
	techniques.clear();
	shaderDesc = {};
	initialStateBlock.reset();
	effectDesc = {};
}

bool Shader::PushGlobalData(const Matrix& view, const Matrix& projection)
{
	if (!globalBuffer || !globalEffectBuffer)
		return false;

	globalDesc.View = view;
	globalDesc.Projection = projection;
	globalDesc.VirwProjection = view * projection;
	globalDesc.ViewInverse = view.Invert();

	if (!globalBuffer->CopyData(globalDesc))
		return false;
	return SUCCEEDED(globalEffectBuffer->SetConstantBuffer(globalBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushTransformData(const TransformDesc& desc)
{
	if (!transformBuffer || !transformEffectBuffer)
		return false;

	transformDesc = desc;

	if (!transformBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(transformEffectBuffer->SetConstantBuffer(transformBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushLightData(const LightDesc& desc)
{
	if (!lightBuffer || !lightEffectBuffer)
		return false;

	lightDesc = desc;

	if (!lightBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(lightEffectBuffer->SetConstantBuffer(lightBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushMaterialData(const MaterialDesc& desc)
{
	if (!materialBuffer || !materialEffectBuffer)
		return false;

	materialDesc = desc;

	if (!materialBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(materialEffectBuffer->SetConstantBuffer(materialBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushBoneData(const BoneDesc& desc)
{
	if (!boneBuffer || !boneEffectBuffer)
		return false;

	boneDesc = desc;

	if (!boneBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(boneEffectBuffer->SetConstantBuffer(boneBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushKeyframeData(const KeyframeDesc& desc)
{
	if (!keyframeBuffer || !keyframeEffectBuffer)
		return false;

	keyframeDesc = desc;

	if (!keyframeBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(keyframeEffectBuffer->SetConstantBuffer(keyframeBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushInstancedKeyFrameData(const InstancedKeyFrameDesc& desc)
{
	if (!instancedKeyframeBuffer || !instancedKeyframeEffectBuffer)
		return false;

	instancedKeyframeDesc = desc;

	if (!instancedKeyframeBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(instancedKeyframeEffectBuffer->SetConstantBuffer(instancedKeyframeBuffer->GetConstantBuffer().Get()));
}

bool Shader::PushShadowData(const ShadowDesc& desc)
{
	if (!shadowBuffer || !shadowEffectBuffer)
		return false;

	shadowDesc = desc;

	if (!shadowBuffer->CopyData(desc))
		return false;
	return SUCCEEDED(shadowEffectBuffer->SetConstantBuffer(shadowBuffer->GetConstantBuffer().Get()));
}

