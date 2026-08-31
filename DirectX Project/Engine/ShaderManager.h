#pragma once

#include "Singleton.hpp"
#include "Struct.h"

class ShaderManager : public Singleton<ShaderManager>
{
private:
	friend class Singleton<ShaderManager>;

	std::unordered_map<std::wstring, ShaderDesc> shaders;
public:
	std::optional<ShaderDesc> GetEffect(const std::wstring& fileName);
	void Release() { shaders.clear(); }
};
