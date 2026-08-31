#pragma once

#include "Singleton.hpp"

using Seconds = std::chrono::microseconds;
const double TIME_EPSILON = 0.000001f;

class TimeManager : public Singleton<TimeManager>
{
private:
	friend class Singleton<TimeManager>;
	TimeManager() {};

	double deltaTime = 0.0;
	double gameTime = 0.0;
	std::chrono::high_resolution_clock::time_point lastTime{};
public:
	void Init();
	void Update();
	void Render();
	void Release();

	double GetDeltaTime() const { return deltaTime; }
	double GetGameTime() const { return gameTime; }
	int GetFPS() const { return deltaTime > 0.0 ? static_cast<int>(1.0 / deltaTime) : 0; }
};

