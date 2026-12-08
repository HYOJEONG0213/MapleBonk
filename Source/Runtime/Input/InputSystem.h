#pragma once

#include "KeyCode.h"
#include "MouseButton.h"
#include "Core/Types.h"

enum class EGameInputAxis : uint8
{
	MouseX,
	MouseY,
	MouseWheel
};

class FInputSystem
{
public:
	static bool IsKeyPressed(EKeyCode KeyCode);
	static bool IsKeyReleased(EKeyCode KeyCode);
	static bool IsKeyDown(EKeyCode KeyCode);

	static bool IsMouseDown(EMouseButton MouseButton);
	static bool IsMousePressed(EMouseButton MouseButton);
	static bool IsMouseReleased(EMouseButton MouseButton);

	static void UpdateInputStates();
	static void ClearAllStates();
	static void SyncMousePosition(int32 x, int32 y);
	static void OnKeyUp(int VirtualKey);
	static void OnMouseUp(EMouseButton MouseButton);
	static void OnKeyDown(int VirtualKey);
	static void OnMouseDown(EMouseButton MouseButton);
	static void OnMouseMove(int32 x, int32 y);
	static void OnMouseWheelDelta(int32 Wheel);

	static inline int32 GetMouseX() { return MouseX; }
	static inline int32 GetMouseY() { return MouseY; }

	static inline int32 GetMouseDeltaX() { return DeltaX; }
	static inline int32 GetMouseDeltaY() { return DeltaY; }

	// 문자 입력. 이번 프레임에 확정된 글자(UTF-8)와 IME가 조합 중인 글자를 따로 둔다.
	static void OnTextInput(const FString& Utf8);
	static void SetTextComposition(const FString& Utf8);
	static const FString& GetFrameText() { return FrameText; }
	static const FString& GetTextComposition() { return TextComposition; }
	// 켜져 있는 동안 창이 IME 조합을 직접 받아 TextComposition에 담고, IME 기본 조합 창은 띄우지 않는다.
	static void SetTextInputActive(bool bActive);
	static bool IsTextInputActive() { return bTextInputActive; }

	static inline int32 GetWheelDelta()
	{
		int32 Delta = WheelDelta;
		WheelDelta = 0;
		return Delta;
	}

private:
	FInputSystem() = delete;

	static inline bool bMouseStates[5] = {};
	static inline bool bPrevMouseStates[5] = {};

	static inline bool bKeyStates[256] = {};
	static inline bool bPrevKeyStates[256] = {};

	static inline int32 MouseX = 0, MouseY = 0;
	static inline int32 PrevMouseX = 0, PrevMouseY = 0;
	static inline int32 DeltaX = 0, DeltaY = 0;

	static inline int32 WheelDelta = 0;

	static inline FString FrameText;
	static inline FString TextComposition;
	static inline bool bTextInputActive = false;
};
