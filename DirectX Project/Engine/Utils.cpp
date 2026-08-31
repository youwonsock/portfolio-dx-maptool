#include "pch.h"
#include "Utils.h"

void Utils::ShowErrorMessage(HRESULT hr)
{
	LPSTR errorText = nullptr;
	FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_ALLOCATE_BUFFER,
		NULL, hr, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPSTR>(&errorText), 0, NULL);
	const char* message = errorText ? errorText : "unknown HRESULT";
	OutputDebugStringA("DX error: ");
	OutputDebugStringA(message);
	OutputDebugStringA("\n");
	if (errorText)
		LocalFree(errorText);
}

void Utils::ShowErrorMessage(ID3DBlob* errorCode)
{
	LPCSTR errorText = "nullptr";
	if (errorCode != nullptr)
		errorText = static_cast<LPCSTR>(errorCode->GetBufferPointer());
	OutputDebugStringA("DX shader error: ");
	OutputDebugStringA(errorText);
	OutputDebugStringA("\n");
}

void Utils::ShowErrorMessage(std::wstring errorMassage)
{
	const std::string errorText = WStringToString(errorMassage);
	OutputDebugStringA("DX error: ");
	OutputDebugStringA(errorText.empty() ? "unknown error" : errorText.c_str());
	OutputDebugStringA("\n");
}

std::string Utils::WStringToString(const std::wstring& wstr)
{
	if (wstr.empty())
		return {};
	const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wstr.data(),
		static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
	if (size <= 0)
		return {};
	std::string result(static_cast<std::size_t>(size), '\0');
	WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wstr.data(),
		static_cast<int>(wstr.size()), result.data(), size, nullptr, nullptr);
	return result;
}

std::wstring Utils::StringToWString(const std::string& str)
{
	if (str.empty())
		return {};
	const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.data(),
		static_cast<int>(str.size()), nullptr, 0);
	if (size <= 0)
		return {};
	std::wstring result(static_cast<std::size_t>(size), L'\0');
	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.data(),
		static_cast<int>(str.size()), result.data(), size);
	return result;
}

bool Utils::StartsWith(const std::wstring& str, const std::wstring& comp)
{
	std::wstring::size_type index = str.find(comp);

	if (index != std::wstring::npos && index == 0)
		return true;

	return false;
}

bool Utils::StartsWith(const std::string& str, const std::string comp)
{
	std::string::size_type index = str.find(comp);
	if (index != std::string::npos && index == 0)
		return true;

	return false;
}

void Utils::Replace(OUT std::string& str, const std::string& comp, const std::string& rep)
{
	std::string temp = str;

	UINT startPos = 0;
	while (true)
	{
		startPos = temp.find(comp, startPos);
		if (startPos == std::string::npos || startPos == -1)
			break;

		temp.replace(startPos, comp.length(), rep);
		startPos += rep.length();
	}

	str = temp;
}

void Utils::Replace(OUT std::wstring& str, const std::wstring& comp, const std::wstring& rep)
{
	std::wstring temp = str;

	UINT startPos = 0;
	while (1)
	{
		startPos = temp.find(comp, startPos);
		if (startPos == std::wstring::npos || startPos == -1)
			break;

		temp.replace(startPos, comp.length(), rep);
		startPos += rep.length();
	}

	str = temp;
}
