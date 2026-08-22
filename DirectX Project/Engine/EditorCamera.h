#pragma once

#include "Camera.h"

class EditorCamera : public Camera
{
private:
	float speed = 100.0f;
	float rotationSpeed = 90.0f;
	ImGuiWindowFlags window_flags = 0;

public:
	EditorCamera() : Camera()
	{
		window_flags |= ImGuiWindowFlags_NoResize;
		window_flags |= ImGuiWindowFlags_NoMove;
		window_flags |= ImGuiWindowFlags_NoCollapse;
	}
	~EditorCamera() override = default;

	void BeginPlay() override;
	void Update() override;
	void PostUpdate() override;
};
