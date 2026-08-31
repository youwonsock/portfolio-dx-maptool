#include "pch.h"
#include "InputManager.h"

#include "Camera.h"

namespace
{
bool IsExpectedFocusLoss(HRESULT result)
{
	return result == DIERR_INPUTLOST || result == DIERR_NOTACQUIRED ||
		result == DIERR_OTHERAPPHASPRIO;
}
}

bool InputManager::InitKeyboard(HINSTANCE hInstance, HWND hwnd)
{
	if (!hInstance || !hwnd)
		return false;
	HRESULT hr = DirectInput8Create(hInstance, DIRECTINPUT_VERSION
		, IID_IDirectInput8, (void**)&pDirectInput, nullptr);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pDirectInput->CreateDevice(GUID_SysKeyboard, &pKeyboardDevice, nullptr);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pKeyboardDevice->SetDataFormat(&c_dfDIKeyboard);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pKeyboardDevice->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pKeyboardDevice->Acquire();
	if (FAILED(hr))
	{
		if (!IsExpectedFocusLoss(hr))
		{
			Utils::ShowErrorMessage(hr);
			Release();
			return false;
		}
		ZeroMemory(keyboardState, sizeof(keyboardState));
	}

	return true;
}
bool InputManager::InitMouse(HINSTANCE hInstance, HWND hwnd)
{
	if (!pDirectInput || !hwnd)
		return false;
	HRESULT hr = pDirectInput->CreateDevice(GUID_SysMouse, &pMouseDevice, nullptr);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pMouseDevice->SetDataFormat(&c_dfDIMouse);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pMouseDevice->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		Release();
		return false;
	}

	hr = pMouseDevice->Acquire();
	if (FAILED(hr))
	{
		if (!IsExpectedFocusLoss(hr))
		{
			Utils::ShowErrorMessage(hr);
			Release();
			return false;
		}
		ZeroMemory(&mouseState, sizeof(mouseState));
	}

	return true;
}
bool InputManager::ReadKeyboard()
{
	if (!pKeyboardDevice)
		return false;
	HRESULT hr = pKeyboardDevice->GetDeviceState(256, keyboardState);

	if (FAILED(hr))
	{
		if (IsExpectedFocusLoss(hr)) // focus loss is an input-empty state
		{
			const HRESULT acquireResult = pKeyboardDevice->Acquire();
			if (FAILED(acquireResult))
			{
				ZeroMemory(keyboardState, sizeof(keyboardState));
				std::fill(std::begin(keyStateArr), std::end(keyStateArr), KeyState::NONE);
				return IsExpectedFocusLoss(acquireResult);
			}
			ZeroMemory(keyboardState, sizeof(keyboardState));
		}
		else
			return false;
	}

	return true;
}
bool InputManager::ReadMouse()
{
	if (!pMouseDevice)
		return false;
	HRESULT hr = pMouseDevice->GetDeviceState(sizeof(DIMOUSESTATE), &mouseState);

	if (FAILED(hr))
	{
		if (IsExpectedFocusLoss(hr)) // focus loss is an input-empty state
		{
			const HRESULT acquireResult = pMouseDevice->Acquire();
			if (FAILED(acquireResult))
			{
				ZeroMemory(&mouseState, sizeof(mouseState));
				std::fill(std::begin(mouseStateArr), std::end(mouseStateArr), KeyState::NONE);
				return IsExpectedFocusLoss(acquireResult);
			}
			ZeroMemory(&mouseState, sizeof(mouseState));
		}
		else
			return false;
	}

	return true;
}
void InputManager::ProcessKeyboardInput()
{
	for (int i = 0; i < 256; ++i)
	{
		if (keyboardState[i] & 0x80)
		{
			if (keyStateArr[i] == KeyState::NONE)
				keyStateArr[i] = KeyState::PUSH;
			else
				keyStateArr[i] = KeyState::HOLD;
		}
		else
		{
			if (keyStateArr[i] == KeyState::PUSH || keyStateArr[i] == KeyState::HOLD)
				keyStateArr[i] = KeyState::UP;
			else
				keyStateArr[i] = KeyState::NONE;
		}
	}
}
void InputManager::ProcessMouseInput()
{
	// updeate mouse position
	GetCursorPos(&mousePoint);
	ScreenToClient(Global::g_hWnd, &mousePoint);

	beforeMousePos = mousePos;

	//mousePos.x = Camera::position.x - Global::g_windowWidth * 0.5f;
	//mousePos.y = Camera::position.y + Global::g_windowHeight * 0.5f;
	mousePos.x = mousePoint.x;
	mousePos.y = mousePoint.y;

	mouseOffset.x = mousePos.x - beforeMousePos.x;
	mouseOffset.y = mousePos.y - beforeMousePos.y;

	// update mouse button state

	for (int i = 0; i < 4; ++i)
	{
		if (mouseState.rgbButtons[i] & 0x80)
		{
			if (mouseStateArr[i] == KeyState::NONE)
				mouseStateArr[i] = KeyState::PUSH;
			else
				mouseStateArr[i] = KeyState::HOLD;
		}
		else
		{
			if (mouseStateArr[i] == KeyState::PUSH || mouseStateArr[i] == KeyState::HOLD)
				mouseStateArr[i] = KeyState::UP;
			else
				mouseStateArr[i] = KeyState::NONE;
		}
	}
}
bool InputManager::Init(HINSTANCE hInstance, HWND hwnd, bool enableDevices)
{
	Release();
	enabled = false;
	ZeroMemory(keyboardState, sizeof(keyboardState));
	ZeroMemory(&mouseState, sizeof(mouseState));
	std::fill(std::begin(keyStateArr), std::end(keyStateArr), KeyState::NONE);
	std::fill(std::begin(mouseStateArr), std::end(mouseStateArr), KeyState::NONE);
	if (!enableDevices)
		return true;
	if (!InitKeyboard(hInstance, hwnd))
		return false;
	if (!InitMouse(hInstance, hwnd))
		return false;

	enabled = true;
	return true;
}
bool InputManager::Update()
{
	if (!enabled)
		return true;
	if(!ReadKeyboard())
		return false;

	if (!ReadMouse())
		return false;

	ProcessMouseInput();
	ProcessKeyboardInput();

	return true;
}

void InputManager::Release()
{
	enabled = false;
	if (pKeyboardDevice)
	{
		pKeyboardDevice->Unacquire();
		pKeyboardDevice->Release();
		pKeyboardDevice = nullptr;
	}

	if (pMouseDevice)
	{
		pMouseDevice->Unacquire();
		pMouseDevice->Release();
		pMouseDevice = nullptr;
	}

	if (pDirectInput)
	{
		pDirectInput->Release();
		pDirectInput = nullptr;
	}

	return;
}

KeyState InputManager::GetKeyState(const unsigned char key) const
{
	constexpr size_t keyCount = sizeof(keyStateArr) / sizeof(keyStateArr[0]);
	return static_cast<size_t>(key) < keyCount ? keyStateArr[key] : KeyState::NONE;
}

KeyState InputManager::GetMouseState(const int key) const
{
	constexpr size_t mouseCount = sizeof(mouseStateArr) / sizeof(mouseStateArr[0]);
	return key >= 0 && static_cast<size_t>(key) < mouseCount
		? mouseStateArr[static_cast<size_t>(key)] : KeyState::NONE;
}
