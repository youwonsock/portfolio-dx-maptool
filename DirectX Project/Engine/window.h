#pragma once

#include <functional>

class Window
{
public:
	using ResizeCallback = std::function<void(UINT, UINT)>;

private:
	DWORD dwStyle = WS_OVERLAPPEDWINDOW;	
	DWORD dwExStyle = 0;					
	DWORD dwWindowPosX = 100;				
	DWORD dwWindowPosY = 100;				

	std::wstring windowClassName = L"windowClass";
protected:
	HINSTANCE hInstance = nullptr;
	HWND hWnd = nullptr;
	DWORD dwWindowWidth = 0;
	DWORD dwWindowHeight = 0;
	bool minimized = false;
	bool classRegistered = false;
	HBRUSH backgroundBrush = nullptr;
	ResizeCallback resizeCallback;
private:
	bool SetRegisterClassWindow(HINSTANCE hInstance);
	bool SetWindow(const WCHAR* title, DWORD width, DWORD height);
public:
	virtual LRESULT MessageHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
	bool Init(HINSTANCE hInstance, const WCHAR* title, DWORD width = 800,
		DWORD height = 600);
	void Release();
	void SetResizeCallback(ResizeCallback callback);
	bool IsInitialized() const { return hWnd != nullptr; }
	bool IsMinimized() const { return minimized; }
public:
	Window();
	virtual ~Window();
};

