#include "pch.h"
#include "GameObject.h"

#include "EngineHeader.h"

bool GameObject::Init()
{
	std::shared_ptr<GameObject> self;
	try
	{
		self = shared_from_this();
	}
	catch (const std::bad_weak_ptr&)
	{
		// Components need a stable owner for their initialization contract.
		return false;
	}

	for (auto& component : componentArr)
		if (component)
			component->SetOwnerGameObject(self);
	for (auto& script : scriptArr)
		if (script)
			script->SetOwnerGameObject(self);

	for (auto& component : componentArr)
	{
		if (component)
			if (!component->Init())
			{
				Release();
				return false;
			}
	}

	for (auto script : scriptArr)
	{
		if (script && !script->Init())
		{
			Release();
			return false;
		}
	}
	return true;
}

void GameObject::BeginPlay()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->BeginPlay();
	}

	for (auto& script : scriptArr)
		if (script) script->BeginPlay();
}

void GameObject::FixedUpdate()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->FixedUpdate();
	}

	for (auto& script : scriptArr)
		if (script) script->FixedUpdate();
}

void GameObject::Update()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->Update();
	}

	for (auto& script : scriptArr)
		if (script) script->Update();
}

void GameObject::PostUpdate()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->PostUpdate();
	}

	for (auto& script : scriptArr)
		if (script) script->PostUpdate();
}

void GameObject::PreRender()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->PreRender();
	}

	for (auto& script : scriptArr)
		if (script) script->PreRender();
}

void GameObject::Render()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->Render();
	}

	for (auto& script : scriptArr)
		if (script) script->Render();
}

void GameObject::PostRender()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->PostRender();
	}

	for (auto& script : scriptArr)
		if (script) script->PostRender();
}

void GameObject::Release()
{
	for (auto& component : componentArr)
	{
		if (component)
			component->Release();
	}

	for (auto& script : scriptArr)
		if (script) script->Release();
}

std::shared_ptr<Component> GameObject::GetFixedComponent(ComponentType type)
{
	UINT index = (UINT)type;
	if (index >= (UINT)ComponentType::FixedComponentCount)
		return nullptr;

	return componentArr[index];
}

std::shared_ptr<Transform> GameObject::GetTransform()
{
	auto& fixedComponent = componentArr[(UINT)ComponentType::Transform];
	if (!fixedComponent)
		return nullptr;
	return std::static_pointer_cast<Transform>(fixedComponent);
}

std::shared_ptr<Camera> GameObject::GetCamera()
{
	return std::static_pointer_cast<Camera>(componentArr[(UINT)ComponentType::Camera]);
}

std::shared_ptr<MeshRenderer> GameObject::GetMeshRenderer()
{
	auto& fixedComponent = componentArr[(UINT)ComponentType::MeshRenderer];
	return std::static_pointer_cast<MeshRenderer>(fixedComponent);
}

std::shared_ptr<ModelRenderer> GameObject::GetModelRenderer()
{
	auto& fixedComponent = componentArr[(UINT)ComponentType::ModelRenderer];
	return std::static_pointer_cast<ModelRenderer>(fixedComponent);
}

std::shared_ptr<Light> GameObject::GetLight()
{
	auto& fixedComponent = componentArr[(UINT)ComponentType::Light];
	return std::static_pointer_cast<Light>(fixedComponent);
}

bool GameObject::AddComponent(std::shared_ptr<Component> component)
{
	if (component == nullptr)
		return false;

	UINT index = (UINT)component->GetType();
	if (index < (UINT)ComponentType::FixedComponentCount)
	{
		if (componentArr[index])
			return false;
		componentArr[index] = std::move(component);
	}
	else
	{
		auto script = std::dynamic_pointer_cast<MonoBehaviour>(component);
		if (!script)
			return false;
		scriptArr.push_back(std::move(script));
	}
	return true;
}

GameObject::GameObject()
{
	componentArr[(UINT)ComponentType::Transform] = std::make_shared<Transform>();
}

GameObject::~GameObject()
{
	Release();
}
