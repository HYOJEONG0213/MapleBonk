#include "EnginePCH.h"
#include "InputSystem.h"

#include <imm.h>
#pragma comment(lib, "imm32")

bool FInputSystem::IsMouseDown(EMouseButton MouseCode)
{
	return bMouseStates[static_cast<int>(MouseCode)];
}

bool FInputSystem::IsMousePressed(EMouseButton MouseCode)
{
	unsigned int Index = static_cast<unsigned int>(MouseCode);
	return bMouseStates[Index] && !bPrevMouseStates[Index];
}

bool FInputSystem::IsMouseReleased(EMouseButton MouseCode)
{
	unsigned int Index = static_cast<unsigned int>(MouseCode);
	return !bMouseStates[Index] && bPrevMouseStates[Index];
}

bool FInputSystem::IsKeyDown(EKeyCode KeyCode)
{
	return bKeyStates[static_cast<int>(KeyCode)];
}

bool FInputSystem::IsKeyPressed(EKeyCode KeyCode)
{
	unsigned int Index = static_cast<unsigned int>(KeyCode);
	return bKeyStates[Index] && !bPrevKeyStates[Index];
}

bool FInputSystem::IsKeyReleased(EKeyCode KeyCode)
{
	unsigned int Index = static_cast<unsigned int>(KeyCode);
	return !bKeyStates[Index] && bPrevKeyStates[Index];
}

void FInputSystem::OnKeyUp(int VirtualKey)
{
	if (VirtualKey < 256)
	{
		bKeyStates[VirtualKey] = false;
	}
}

void FInputSystem::OnMouseUp(EMouseButton MouseButton)
{
	unsigned int Index = static_cast<int>(MouseButton);
	if (Index < 5)
	{
		bMouseStates[Index] = false;
	}
}

void FInputSystem::OnKeyDown(int VirtualKey)
{
	if (VirtualKey < 256)
	{
		bKeyStates[VirtualKey] = true;
	}
}

void FInputSystem::OnMouseDown(EMouseButton MouseButton)
{
	unsigned int Index = static_cast<int>(MouseButton);
	if (Index < 5)
	{
		bMouseStates[Index] = true;
		if (MouseButton == EMouseButton::Right)
		{
			// 같은 메시지 큐에서 우클릭보다 먼저 들어온 이동을 카메라 캡처에 사용하지 않는다.
			DeltaX = 0;
			DeltaY = 0;
			PrevMouseX = MouseX;
			PrevMouseY = MouseY;
		}
	}
}

void FInputSystem::OnMouseMove(int32 x, int32 y)
{
	// BeginFrame에서 초기화한 뒤 이번 메시지 큐에 들어온 이동량만 누적한다.
	// 여러 WM_MOUSEMOVE가 한 프레임에 처리돼도 첫 위치와 마지막 위치 사이의 실제 델타가 남는다.
	DeltaX += x - MouseX;
	DeltaY += y - MouseY;

	PrevMouseX = MouseX;
	PrevMouseY = MouseY;
	MouseX = x;
	MouseY = y;
}

void FInputSystem::OnMouseWheelDelta(int32 Wheel)
{
	WheelDelta = Wheel;
}

void FInputSystem::SyncMousePosition(int32 x, int32 y)
{
	// 커서가 창 밖에서 움직인 뒤 돌아왔을 때 델타가 한 번 크게 튀는 것을 막는다.
	MouseX = PrevMouseX = x;
	MouseY = PrevMouseY = y;

	DeltaX = 0;
	DeltaY = 0;
}

void FInputSystem::ClearAllStates()
{
	// 포커스를 잃으면 WM_KEYUP / WM_*BUTTONUP 이 이 창으로 오지 않는다.
	// 현재 상태만 비워서 다음 UpdateInputStates 에서 Released 가 한 번 발생하도록 한다.
	std::memset(bKeyStates, 0, sizeof(bKeyStates));
	std::memset(bMouseStates, 0, sizeof(bMouseStates));

	WheelDelta = 0;
	TextComposition.clear();
	DeltaX = 0;
	DeltaY = 0;
}

void FInputSystem::UpdateInputStates()
{
	std::memcpy(bPrevKeyStates, bKeyStates, sizeof(bKeyStates));
	std::memcpy(bPrevMouseStates, bMouseStates, sizeof(bMouseStates));

	// ProcessMessage가 이 호출 뒤에 실행되므로 여기서는 이전 프레임 델타만 비운다.
	// 현재 프레임 델타는 OnMouseMove가 메시지를 처리하면서 누적한다.
	DeltaX = 0;
	DeltaY = 0;
	PrevMouseX = MouseX;
	PrevMouseY = MouseY;
	// 문자 입력도 프레임 단위다. 이번 프레임의 WM_CHAR/IME 결과는 ProcessMessage가 다시 채운다.
	FrameText.clear();
}

void FInputSystem::OnTextInput(const FString& Utf8)
{
	FrameText += Utf8;
}

void FInputSystem::SetTextComposition(const FString& Utf8)
{
	TextComposition = Utf8;
}

void FInputSystem::SetTextInputActive(bool bActive)
{
	if (bTextInputActive == bActive)
		return;
	bTextInputActive = bActive;
	if (bActive)
		return;

	// 입력 칸을 떠나면 아직 조합 중인 글자는 버린다. 남겨 두면 다음 키 입력에 엉뚱하게 확정된다.
	if (HWND Focus = ::GetFocus())
	{
		if (HIMC Context = ::ImmGetContext(Focus))
		{
			::ImmNotifyIME(Context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
			::ImmReleaseContext(Focus, Context);
		}
	}
	TextComposition.clear();
}
