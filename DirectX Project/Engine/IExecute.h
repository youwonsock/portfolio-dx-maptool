#pragma once

class IExecute
{
public:
	virtual ~IExecute() = default;
	virtual bool IsHealthy() const { return true; }
	virtual void Init() abstract;

	virtual void FixedUpdate() abstract;
	virtual void Update() abstract;
	virtual void PostUpdate() abstract;

	virtual void PreRender() abstract;
	virtual void Render() abstract;
	virtual void PostRender() abstract;

	virtual void Release() abstract;
};

