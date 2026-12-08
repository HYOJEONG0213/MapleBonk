#pragma once

#include <Windows.h>

class FSplashScreen
{
public:
	static void Show(HINSTANCE hInstance, const FString& ImagePath);
	static void SetText(const FString& Text);
	static void SetText(const std::wstring& Text);

	static void SetProgress(float Ratio);
	static void Hide();
	// Bounds를 주면 그 화면 좌표 사각형을 그대로 덮는다. nullptr이면 화면 가운데에 띄운다.
	// 창은 알파 0에서 시작해 서서히 나타난다.
	static bool ShowAnimated(HINSTANCE hInstance, const FString& FramePrefix, int32 FrameCount, int32 FrameMilliseconds,
	                         const RECT* Bounds = nullptr);
	// 서서히 사라지기 시작한다. 다 사라지면 창이 스스로 닫히므로, 그 뒤에 Hide를 부른다.
	static void BeginFadeOut();
};
