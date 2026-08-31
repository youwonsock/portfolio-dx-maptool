#pragma once

class IExecute
{
public:
	virtual ~IExecute() = default;
	virtual bool Init() = 0;

	virtual void FixedUpdate() = 0;
	virtual void Update() = 0;
	virtual void PostUpdate() = 0;

	virtual void PreRender() = 0;
	virtual void Render() = 0;
	virtual void PostRender() = 0;

	virtual void Release() = 0;
};

