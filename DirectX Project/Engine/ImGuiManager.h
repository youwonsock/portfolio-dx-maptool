#pragma once

#include "Singleton.hpp"

class ImGuiManager : public Singleton<ImGuiManager>
{
private:
	friend class Singleton<ImGuiManager>;
	ImGuiManager() {};

public:
	bool Init();
	void Update();
	void Render();

	void Release();

};

