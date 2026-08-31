#include "pch.h"
#include "Material.h"

#include "Shader.h"
#include "Texture.h"

Material::Material() : Base(ResourceType::Material)
{
}

Material::~Material()
{
}

void Material::SetShader(const std::shared_ptr<Shader>& shader)
{
	this->shader = shader;
	diffuseEffectBuffer.Reset();
	normalEffectBuffer.Reset();
	specularEffectBuffer.Reset();
	if (!shader)
		return;

	diffuseEffectBuffer = shader->GetSRV("DiffuseMap");
	normalEffectBuffer = shader->GetSRV("NormalMap");
	specularEffectBuffer = shader->GetSRV("SpecularMap");
}

void Material::SetDiffuseMap(const std::shared_ptr<Texture>& diffuseMap)
{
	this->diffuseMap = diffuseMap;
}

void Material::SetNormalMap(const std::shared_ptr<Texture>& normalMap)
{
	this->normalMap = normalMap;
}

void Material::SetSpecularMap(const std::shared_ptr<Texture>& specularMap)
{
	this->specularMap = specularMap;
}

const std::shared_ptr<Shader>& Material::GetShader() const
{
	return shader;
}

const std::shared_ptr<Texture>& Material::GetDiffuseMap() const
{
	return diffuseMap;
}

const std::shared_ptr<Texture>& Material::GetNormalMap() const
{
	return normalMap;
}

const std::shared_ptr<Texture>& Material::GetSpecularMap() const
{
	return specularMap;
}

MaterialDesc& Material::GetMaterialDesc()
{
	return desc;
}

bool Material::Update()
{
	if (shader == nullptr)
		return false;

	if (!shader->PushMaterialData(desc))
		return false;

	if (diffuseEffectBuffer)
	{
		if (!diffuseMap || !diffuseMap->GetShaderResourceView() ||
			FAILED(diffuseEffectBuffer->SetResource(diffuseMap->GetShaderResourceView().Get())))
			return false;
	}

	if (normalEffectBuffer)
	{
		if (FAILED(normalEffectBuffer->SetResource(
			normalMap ? normalMap->GetShaderResourceView().Get() : nullptr)))
			return false;
	}

	// MapTool's object shader uses a flat tangent-space normal when an imported
	// FBX material omits the optional normal texture. Other shaders simply do
	// not expose this optional variable.
	const auto hasNormalMap = shader->GetVariable("HasNormalMap");
	if (hasNormalMap && hasNormalMap->IsValid())
	{
		auto scalar = hasNormalMap->AsScalar();
		if (!scalar || FAILED(scalar->SetBool(normalMap != nullptr)))
			return false;
	}

	if (specularEffectBuffer)
	{
		if (FAILED(specularEffectBuffer->SetResource(
			specularMap ? specularMap->GetShaderResourceView().Get() : nullptr)))
			return false;
	}
	return true;
}

std::shared_ptr<Material> Material::Clone() const
{
	std::shared_ptr<Material> clone = std::make_shared<Material>();

	clone->desc = desc;
	clone->shader = shader;
	clone->diffuseMap = diffuseMap;
	clone->normalMap = normalMap;
	clone->specularMap = specularMap;
	clone->diffuseEffectBuffer = diffuseEffectBuffer;
	clone->normalEffectBuffer = normalEffectBuffer;
	clone->specularEffectBuffer = specularEffectBuffer;

	return clone;
}
