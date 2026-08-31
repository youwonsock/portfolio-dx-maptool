#include "pch.h"
#include "Window.h"

#include "StdHeader.h"
#include <windowsx.h>

Window* pWindow = nullptr;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	// Resize and non-client messages must reach Window before ImGui. ImGui's
	// Win32 handler may consume messages, but it must not hide client-size changes.
	LRESULT windowResult = -1;
	if (pWindow && (message == WM_SIZE || message == WM_GETMINMAXINFO || message == WM_NCHITTEST))
		windowResult = pWindow->MessageHandler(hWnd, message, wParam, lParam);

	const bool imguiHandled = ImGui_ImplWin32_WndProcHandler(hWnd, message, wParam, lParam);
	if (windowResult >= 0)
		return windowResult;
	if (imguiHandled)
		return true;
	if (message == WM_NCHITTEST && pWindow)
		return DefWindowProc(hWnd, message, wParam, lParam);

	LRESULT hr = pWindow ? pWindow->MessageHandler(hWnd, message, wParam, lParam) : -1;
	if (hr > 1)
		return hr;

	switch (message)
	{
	case WM_DESTROY:
		PostQuitMessage(0);
		break;
	default:
		return DefWindowProc(hWnd, message, wParam, lParam); // return message to window
	}

	return 0;
}

LRESULT Window::MessageHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_SIZE:
	{
		RECT clientRect{};
		if (!GetClientRect(hWnd, &clientRect))
			return 0;

		const UINT width = clientRect.right > clientRect.left
			? static_cast<UINT>(clientRect.right - clientRect.left) : 0u;
		const UINT height = clientRect.bottom > clientRect.top
			? static_cast<UINT>(clientRect.bottom - clientRect.top) : 0u;
		if (wParam == SIZE_MINIMIZED || width == 0 || height == 0)
		{
			minimized = true;
			return 0;
		}

		minimized = false;
		if (resizeCallback)
			resizeCallback(width, height);
		return 0;
	}
	case WM_GETMINMAXINFO:
	{
		auto* minMaxInfo = reinterpret_cast<MINMAXINFO*>(lParam);
		if (minMaxInfo)
		{
			RECT minimumClientRect{ 0, 0, 640, 360 };
			AdjustWindowRectEx(&minimumClientRect, dwStyle, FALSE, dwExStyle);
			minMaxInfo->ptMinTrackSize.x = minimumClientRect.right - minimumClientRect.left;
			minMaxInfo->ptMinTrackSize.y = minimumClientRect.bottom - minimumClientRect.top;
		}
		return 0;
	}
	case WM_NCHITTEST:
#ifndef _DEBUG
		if (!IsZoomed(hWnd))
		{
			RECT windowRect{};
			if (GetWindowRect(hWnd, &windowRect))
			{
				const POINT cursor{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
				constexpr LONG resizeBorder = 8;
				const bool left = cursor.x < windowRect.left + resizeBorder;
				const bool right = cursor.x >= windowRect.right - resizeBorder;
				const bool top = cursor.y < windowRect.top + resizeBorder;
				const bool bottom = cursor.y >= windowRect.bottom - resizeBorder;

				if (left && top) return HTTOPLEFT;
				if (right && top) return HTTOPRIGHT;
				if (left && bottom) return HTBOTTOMLEFT;
				if (right && bottom) return HTBOTTOMRIGHT;
				if (left) return HTLEFT;
				if (right) return HTRIGHT;
				if (top) return HTTOP;
				if (bottom) return HTBOTTOM;
				return HTCLIENT;
			}
		}
#endif
		break;
	}

	return -1;
}

void Window::SetResizeCallback(ResizeCallback callback)
{
	resizeCallback = std::move(callback);
}

bool Window::SetRegisterClassWindow(HINSTANCE hInstance)
{
	this->hInstance = hInstance;

	WNDCLASSEX wcex;							
	ZeroMemory(&wcex, sizeof(wcex));			

	//set window class EX members value
	wcex.cbSize = sizeof(WNDCLASSEX);			
	wcex.style = CS_HREDRAW | CS_VREDRAW;		
	wcex.lpfnWndProc = WndProc;					
	wcex.hInstance = hInstance;					
	wcex.lpszClassName = windowClassName.c_str();
	backgroundBrush = CreateSolidBrush(RGB(0, 0, 0));
	if (!backgroundBrush)
		return false;
	wcex.hbrBackground = backgroundBrush;
	wcex.hCursor = LoadCursor(nullptr, IDC_CROSS);					

	WORD ret = RegisterClassEx(&wcex);								

	if (!ret)
	{
		if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		{
			DeleteObject(backgroundBrush);
			backgroundBrush = nullptr;
			return false;
		}
		DeleteObject(backgroundBrush);
		backgroundBrush = nullptr;
		classRegistered = false;
	}
	else
	{
		classRegistered = true;
	}
	return true;
}

bool Window::SetWindow(const WCHAR* title, DWORD width, DWORD height)
{
	if (!title || width == 0 || height == 0 ||
		width > static_cast<DWORD>((std::numeric_limits<LONG>::max)()) ||
		height > static_cast<DWORD>((std::numeric_limits<LONG>::max)()))
		return false;
	dwWindowHeight = Global::g_windowHeight = height;
	dwWindowWidth = Global::g_windowWidth = width;

#ifdef _DEBUG
	dwExStyle = WS_EX_APPWINDOW | WS_EX_WINDOWEDGE;
	dwStyle |= WS_VISIBLE;
#else // release
	dwStyle = WS_POPUPWINDOW | WS_THICKFRAME | WS_MAXIMIZEBOX;
	dwExStyle = WS_EX_TOPMOST;
#endif
	RECT rc = { 0, 0, static_cast<LONG>(dwWindowWidth), static_cast<LONG>(dwWindowHeight) };
	AdjustWindowRectEx(&rc, dwStyle, FALSE, dwExStyle); // adjust window size

	// create window
	// window class name is need to same with window class EX name
	hWnd = CreateWindowEx(dwExStyle, windowClassName.c_str(), title, dwStyle
		, CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top
		, nullptr, nullptr, hInstance, nullptr);

	if (!hWnd)
		return false;

	ShowWindow(hWnd, SW_SHOWNORMAL);
	Global::g_hWnd = hWnd;
	return true;
}

bool Window::Init(HINSTANCE hInstance, const WCHAR* title, DWORD width, DWORD height)
{
	Release();
	if (!hInstance || !title || width == 0 || height == 0)
		return false;
	if (!SetRegisterClassWindow(hInstance) || !SetWindow(title, width, height))
	{
		Release();
		return false;
	}
	Global::g_hInstance = hInstance;
	return true;
}

void Window::Release()
{
	const HWND oldWindow = hWnd;
	if (hWnd)
	{
		DestroyWindow(hWnd);
		hWnd = nullptr;
	}
	if (classRegistered)
	{
		UnregisterClass(windowClassName.c_str(), hInstance);
		classRegistered = false;
	}
	if (backgroundBrush)
	{
		DeleteObject(backgroundBrush);
		backgroundBrush = nullptr;
	}
	if (Global::g_hWnd == oldWindow)
		Global::g_hWnd = nullptr;
	if (Global::g_hInstance == hInstance)
		Global::g_hInstance = nullptr;
	if (oldWindow || dwWindowWidth != 0 || dwWindowHeight != 0)
	{
		Global::g_windowWidth = 0;
		Global::g_windowHeight = 0;
	}
	dwWindowWidth = 0;
	dwWindowHeight = 0;
	minimized = false;
	// Do not retain an Engine-bound callback after the native window and
	// graphics device have been released.  This also makes a subsequent Init
	// start with a clean lifetime boundary.
	resizeCallback = {};
}

Window::Window()
{
	pWindow = this;
}

Window::~Window()
{
	Release();
	if (pWindow == this)
		pWindow = nullptr;
}
