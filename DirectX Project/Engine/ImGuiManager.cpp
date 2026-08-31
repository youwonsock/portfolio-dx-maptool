#include "pch.h"
#include "ImGuiManager.h"

bool ImGuiManager::Init()
{
	Release();
	if (!Global::g_device || !Global::g_immediateContext || !Global::g_hWnd)
		return false;
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	if (!ImGui::GetCurrentContext())
		return false;
	ImGuiIO& io = ImGui::GetIO(); (void)io;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;		// Enable Keyboard Controls

	// Setup Dear ImGui style
	ImGui::StyleColorsDark();

	// Setup Platform/Renderer backends
	if (!ImGui_ImplWin32_Init(Global::g_hWnd))
	{
		ImGui::DestroyContext();
		return false;
	}
	if (!ImGui_ImplDX11_Init(Global::g_device.Get(), Global::g_immediateContext.Get()))
	{
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		return false;
	}
	return true;
}

void ImGuiManager::Update()
{
	ImGui_ImplDX11_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
}

void ImGuiManager::Render()
{
	ImGui::Render();
	ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void ImGuiManager::Release()
{
	if (ImGui::GetCurrentContext())
	{
		ImGui_ImplDX11_Shutdown();
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
	}
}
