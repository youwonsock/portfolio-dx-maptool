#include "pch.h"
#include "MonoBehaviour.h"

MonoBehaviour::MonoBehaviour() : Base(ComponentType::Script)
{
}

MonoBehaviour::~MonoBehaviour()
{
}

bool MonoBehaviour::Init()
{
	return true;
}

void MonoBehaviour::BeginPlay()
{
}

void MonoBehaviour::FixedUpdate()
{
}

void MonoBehaviour::Update()
{
}

void MonoBehaviour::PostUpdate()
{
}

void MonoBehaviour::PreRender()
{
}

void MonoBehaviour::Render()
{
}

void MonoBehaviour::PostRender()
{
}

void MonoBehaviour::Release()
{
}
