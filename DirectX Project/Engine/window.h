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
	HINSTANCE hInstance;					
	HWND hWnd;								
	DWORD dwWindowWidth;					
	DWORD dwWindowHeight;							
	bool minimized = false;
	ResizeCallback resizeCallback;
private:
	void SetRegisterClassWindow(HINSTANCE hInstance); 
	void SetWindow(const WCHAR* title, DWORD width, DWORD height);
public:
	virtual LRESULT MessageHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
	void CreateClientWindow(HINSTANCE hInstance, const WCHAR* title, DWORD width = 800,
		DWORD height = 600);
	void SetResizeCallback(ResizeCallback callback);
	bool IsMinimized() const { return minimized; }
public:
	Window();
	virtual ~Window() {};
};

