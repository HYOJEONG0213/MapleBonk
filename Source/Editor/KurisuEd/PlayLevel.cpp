#include "EnginePCH.h"

#include "Editor/KurisuEd/EditorEngine.h"

#include "Core/EngineStatics.h"
#include "Core/EngineTimer.h"
#include "Launch/LaunchEngineLoop.h"
#include "Core/StatOverlay.h"
#include "Input/InputSystem.h"
#include "Input/GameKeyboardInput.h"

#include "Render/GeometryGenerator.h"

#include "Engine/World.h"
#include "Engine/Level.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"

#include "Render/Renderer.h"
#include "Render/SceneRenderer.h"
#include "Render/TriangleBatcher.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/Actor/LightActorBase.h"
#include "GameFramework/Actor/PointLightActor.h"
#include "GameFramework/Actor/SpotLightActor.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Math/BoxSphereBounds.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/TextRenderComponent.h"
#include "Runtime/Navigation/NavigationDebug.h"

#include "Asset/AssetManager.h"
#include "Render/RenderResourceManager.h"

#include "Render/RenderCommand.h"
#include "Editor/Outliner/OutlinerPanel.h"
#include "Editor/KurisuEd/EditorFileUtils.h"
#include "Editor/Viewports/EditorViewportClient.h"
#include "UObject/UObjectIterator.h"

#include "Core/EngineLog.h"
#include "Core/Stats/LightweightStats.h"

#include "Script/LuaScriptManager.h"
#include "UI/WidgetSerializer.h"
#include <sol/sol.hpp>

#include "Components/ShapeComponent.h"
#include "Components/SkeletalMeshComponent.h"

#include "Physics/Collision.h"

#include "Audio/AudioDevice.h"
#include "Core/SplashScreen.h"
#include "Core/Misc/Paths.h"
#include "Core/Window.h"
#include "Engine/GameSettings.h"
#include "Editor/EditorUI/EditorTitleBar.h"
#include <imgui_internal.h>

// UEditorEngine의 PIE(Play In Editor) 부분. UE도 같은 클래스의 PIE 함수들을 PlayLevel.cpp에 둔다.
// 세션 시작과 종료, PIE 입력과 마우스 캡처, 별도 PIE 창을 다룬다.

void UEditorEngine::UpdatePIEViewCamera()
{
	if (!PlayWorld || PIEViewIndex == InvalidViewIndex)
		return;
	FWorldContext* Context = GetPIEWorldContext();
	if (!Context || !Context->GameViewport)
		return;
	FGameViewportClient& GameViewport = *Context->GameViewport;
	if (PIEViewIndex >= 0 && PIEViewIndex < AllViewportClients.Num())
	{
		if (FEditorViewportClient* View = AllViewportClients[PIEViewIndex])
		{
			// 비율을 고정했으면 실제 게임 화면(레터박스 안쪽) 비율로 카메라를 계산한다.
			const FRect GameRect = GetPIEGameViewRect();
			if (GameRect.Width <= 0.0f || GameRect.Height <= 0.0f)
				return;
			const FSceneView GameView = GameViewport.CalcSceneView(GameRect);
			View->SetViewLocation(GameView.ViewLocation);
			// 에디터 카메라는 Roll 없이 Pitch와 Yaw만으로 움직인다. 게임 카메라의 회전값에는 부모의 회전이나
			// 카메라 효과로 Roll이 섞여 있을 수 있어서, 보는 방향만 가져와 Pitch와 Yaw로 다시 만든다.
			FRotator ViewRotation;
			ViewRotation.LookDirection(GameView.ViewForward);
			View->SetViewRotation(ViewRotation);
			View->SetViewFOV(GameView.FieldOfView);
			View->SetOrthoWidth(GameView.OrthoWidth);
			View->SetIsPerspective(GameView.bIsPerspective);
		}
	}
}

// PIE와 SIE 사이를 오간다. UE처럼 게임 화면과 레벨 에디터 뷰포트가 자리를 바꾼다.
// SIE에서는 PIE 월드를 레벨 에디터 뷰포트 클라이언트가 그리고, 카메라 이동과 선택도 편집할 때와 같다.
void UEditorEngine::ToggleBetweenPIEandSIE()
{
	// UE처럼 레벨 에디터 뷰포트 안에서 도는 PIE만 전환할 수 있다. 별도 창 PIE에는 바꿔 끼울 뷰포트가 없다.
	if (!PlayWorld || IsPIEInWindow())
		return;
	FWorldContext* Context = GetPIEWorldContext();
	if (!Context || !Context->GameViewport)
		return;
	FGameViewportClient& GameViewport = *Context->GameViewport;

	if (bIsSimulatingInEditor)
	{
		// 게임으로 돌아간다. 뷰포트 패널이 다시 게임 화면을 보여 주게 한다.
		if (ViewportsPanel)
			ViewportsPanel->SetGameViewportClient(PIEStartEditorViewIndex, &GameViewport);
		bIsSimulatingInEditor = false;
		bPendingPIEMouseCapture = true; // 게임으로 돌아오면 다시 잡는다
	}
	else
	{
		EndPIEMouseCapture();
		// 누르고 있던 게임 입력을 지운다.
		GameViewport.LostFocus();
		// 에디터 카메라를 플레이어가 보던 위치로 옮겨, 보던 화면 그대로 SIE가 시작되게 한다.
		UpdatePIEViewCamera();
		// 1인칭 DefaultPawn의 시점은 구체 내부다. 분리된 에디터 시점만 뒤로 빼서
		// Pawn 구체를 바로 볼 수 있게 한다. 게임 카메라와 Pawn 위치는 유지한다.
		if (ADefaultPawn* Pawn = Cast<ADefaultPawn>(PlayWorld->GetPlayerPawn()))
		{
			if (PIEViewIndex >= 0 && PIEViewIndex < AllViewportClients.Num())
			{
				if (FEditorViewportClient* View = AllViewportClients[PIEViewIndex])
				{
					const FBox Bounds = Pawn->GetStaticMeshComponent()->CalcBounds();
					const FVector Extent = (Bounds.Max - Bounds.Min) * 0.5f;
					const FVector Center = (Bounds.Min + Bounds.Max) * 0.5f;
					View->FocusOnBounds({Center, Extent, Extent.Size()}, false);
				}
			}
		}
		// 뷰포트 패널이 게임 화면 대신 에디터 뷰포트의 화면을 보여 주게 한다.
		if (ViewportsPanel)
			ViewportsPanel->ClearGameViewportClient();
		bIsSimulatingInEditor = true;
	}
	OnActiveWorldChanged();
}

// ImGui 백엔드는 매 프레임과 WM_SETCURSOR마다 커서를 OS 화살표로 되돌린다. NoMouseCursorChange로
// 그 처리를 막고 창 클래스 커서를 게임 커서로 바꾸면 DefWindowProc이 클라이언트 영역에 그려 준다.
void UEditorEngine::ApplyPIEGameCursor(bool bUseGameCursor)
{
	const bool bEnable = bUseGameCursor && FWindow::HasCustomCursor();
	if (bEnable == bPIEGameCursorApplied)
		return;
	bPIEGameCursorApplied = bEnable;

	ImGuiIO& io = ImGui::GetIO();
	if (bEnable)
		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
	else
		io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;

	// 엔진 창들은 같은 창 클래스를 쓰므로 한 번만 바꾸면 PIE 창과 메인 창에 함께 적용된다.
	if (PIEWindow)
		FWindow::UseCustomCursorForWindow(PIEWindow->GetHandle(), bEnable);
	if (MainWindow)
		FWindow::UseCustomCursorForWindow(MainWindow->GetHandle(), bEnable);
}

void UEditorEngine::TickPIEInput(float DeltaTime)
{
	bool bWantGameCursor = false;
	// 이 함수는 여러 곳에서 일찍 빠져나간다. 어느 경로로 나가도 커서 상태를 한 번 정리한다.
	struct FGameCursorScope
	{
		UEditorEngine* Engine;
		const bool* Wanted;
		~FGameCursorScope()
		{
			// 게임 화면을 누르고 있는 동안 ImGui가 뷰포트 창을 활성 항목으로 잡아 입력 경로가 일찍 빠진다.
			// 그 사이 커서가 OS 화살표로 깜빡이지 않게 누른 버튼을 뗀 프레임까지 게임 커서를 유지한다.
			const bool bHoldingClick =
			    FInputSystem::IsMouseDown(EMouseButton::Left) || FInputSystem::IsMouseDown(EMouseButton::Right) ||
			    FInputSystem::IsMouseReleased(EMouseButton::Left) || FInputSystem::IsMouseReleased(EMouseButton::Right);
			const bool bKeepGameCursor = Engine->bPIEGameCursorApplied && bHoldingClick && !Engine->bIsSimulatingInEditor;
			Engine->ApplyPIEGameCursor(*Wanted || bKeepGameCursor);
		}
	};
	const FGameCursorScope GameCursorScope{this, &bWantGameCursor};

	// 이번 프레임 휠 값: 에디터 뷰 처리에서 게임 몫으로 떼어 둔 값 + 아직 아무도 안 읽은 값.
	// 포커스가 없어 일찍 돌아가더라도 다음 프레임에 쌓이지 않게 먼저 꺼내 둔다.
	const int32 WheelDelta = PendingPIEWheelDelta + FInputSystem::GetWheelDelta();
	PendingPIEWheelDelta = 0;

	FWorldContext* Context = GetPIEWorldContext();
	if (!Context || !Context->GameViewport)
		return;
	FGameViewportClient& GameViewport = *Context->GameViewport;
	const UWorld* World = GameViewport.GetWorld();
	APlayerController* PC = World ? World->GetPlayerController() : nullptr;
	if (PC)
	{
		// 이번 입력을 받기 전에 지난 프레임에 남은 클릭 정리
		PC->ResetFrameInput();
	}
	const bool bUseUncapturedMouse = GameViewport.GetMouseCaptureMode() == EMouseCaptureMode::NoCapture;
	const FVector2 Mouse = ViewportsPanel->GetLocalMousePosition();
	// 비율 고정 시 검은 띠를 뺀 실제 게임 화면만 게임 입력 영역이다.
	const FRect PIEViewRect = GetPIEGameViewRect();
	const bool bMouseOverPIE = Mouse.X >= PIEViewRect.X && Mouse.Y >= PIEViewRect.Y &&
	                           Mouse.X < PIEViewRect.X + PIEViewRect.Width && Mouse.Y < PIEViewRect.Y + PIEViewRect.Height;
	const int32 ActiveViewIdx = ViewportsPanel ? ViewportsPanel->GetActiveViewIndex() : -1;
	const bool bClickPressed =
	    FInputSystem::IsMousePressed(EMouseButton::Left) || FInputSystem::IsMousePressed(EMouseButton::Right);
	const HWND InputWindow = IsPIEInWindow() ? PIEWindow->GetHandle() : MainWindow->GetHandle();
	const bool bInputWindowForeground = ::GetForegroundWindow() == InputWindow;

// 에디터 툴바, 팝업, 텍스트 입력 영역에서 게임 클릭 제외
	const bool bViewportAcceptsInput = ViewportsPanel->IsHovered() &&
	                                   !ImGui::GetIO().WantTextInput &&
	                                   !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
	const bool bCanUseGamePointer = bMouseOverPIE && bViewportAcceptsInput &&
	                                NavCaptureViewIndex == InvalidViewIndex;

	if (bUseUncapturedMouse)
	{
		// 지점 선택으로 바뀌면 기존 캡처와 재캡처 예약 해제
		EndPIEMouseCapture();
	}
	else if (bPIEMouseWasUncaptured && PC && !PC->ShouldShowMouseCursor(true))
	{
		bPendingPIEMouseCapture = true;
	}
	else if (bGameMouseCaptured)
	{
		const bool bReleaseKey = FInputSystem::IsKeyDown(EKeyCode::Shift) && FInputSystem::IsKeyPressed(EKeyCode::F1);
		if (bReleaseKey || bIsSimulatingInEditor || !bInputWindowForeground)
		{
			EndPIEMouseCapture();
			bPendingPIEMouseCapture = !bReleaseKey && !bIsSimulatingInEditor;
		}
	}
	bPIEMouseWasUncaptured = bUseUncapturedMouse;

	bool bCaptureStartedThisFrame = false;
	if (!bUseUncapturedMouse && !bGameMouseCaptured && !bIsSimulatingInEditor && bInputWindowForeground)
	{
		const bool bClickOnPIE = bClickPressed && (IsPIEInWindow() || (bMouseOverPIE && bViewportAcceptsInput));
		if (bPendingPIEMouseCapture || bClickOnPIE)
		{
			BeginPIEMouseCapture();
			// 캡처를 시작한 첫 클릭과 그 프레임 상대 이동량 제외
			bCaptureStartedThisFrame = bGameMouseCaptured;
		}
	}

	// 게임 UI 버튼을 누른 채라면 뗄 때까지 포커스를 유지한다. 누르는 동안 ImGui가 뷰포트 창을
	// 활성 항목(창 이동)으로 잡아 bViewportAcceptsInput이 false가 되는데, 여기서 LostFocus로
	// 끊으면 버튼이 "바깥에서 뗌"으로 취소되어 클릭이 완성되지 않는다.
	const bool bHoldingUIPress = !bIsSimulatingInEditor && bInputWindowForeground && GameViewport.IsHoldingUIPress();

	// 세션 제어 키에 쓰던 활성 뷰 포커스와 자유 커서의 게임 화면 진입 확인
	const bool bFocused = bHoldingUIPress || bGameMouseCaptured ||
	                      (bInputWindowForeground &&
	                       (IsPIEInWindow() ||
	                        (bViewportAcceptsInput && ActiveViewIdx == PIEViewIndex) ||
	                        (bUseUncapturedMouse && bCanUseGamePointer)));
	if (!bFocused)
	{
		GameViewport.LostFocus();
		return;
	}

	if (!bGameMouseCaptured && !IsPIEInWindow() && bClickPressed && !bMouseOverPIE)
	{
		GameViewport.LostFocus();
		return;
	}

	if (!bIsSimulatingInEditor)
		ProcessNavMeshShortcut();

	if (FInputSystem::IsKeyPressed(EKeyCode::F8))
		ToggleBetweenPIEandSIE();
	// ESC는 게임 몫이다(ESC 메뉴). PIE 종료는 툴바 Stop 버튼으로만 한다.
	// 같은 ESC가 다음 ImGui::NewFrame에서 부모 패널로 포커스를 옮기지 않게 소유권만 잡는다.
	if (FInputSystem::IsKeyPressed(EKeyCode::Escape))
		ImGui::SetKeyOwner(ImGuiKey_Escape, ImGuiKeyOwner_Any, ImGuiInputFlags_LockUntilRelease);
	// SIE에는 게임 입력을 보내지 않고 NoCapture는 게임 화면 안에서만 허용
	if (bIsSimulatingInEditor ||
	    (!bGameMouseCaptured && (!bUseUncapturedMouse || (!IsPIEInWindow() && !bCanUseGamePointer && !bHoldingUIPress))))
	{
		GameViewport.LostFocus();
		return;
	}
	// PIE 기본 표시는 캡처 상태를 따르고 명시적인 표시 요청이 있으면 적용
	const bool bDefaultVisible = !bGameMouseCaptured;
	GameViewport.ApplyMouseCursorVisibility(bDefaultVisible || (PC && PC->ShouldShowMouseCursor(false)));
	// 여기까지 왔으면 게임이 입력을 받는 중이다. 보이는 커서는 게임 커서로 둔다.
	bWantGameCursor = true;

	DispatchGameKeyboardInput([&](int32 Key, bool bDown)
	                          { GameViewport.InputKey(nullptr, Key, bDown); });

	// UI 히트 테스트용 마우스 좌표 → 게임 렌더 타깃 기준
	if (IsPIEInWindow())
	{
		// PIE 창은 렌더 타깃과 크기가 같고, FInputSystem 좌표가 그 창의 클라이언트 좌표다.
		GameViewport.MouseMove(nullptr, FInputSystem::GetMouseX(), FInputSystem::GetMouseY());
	}
	else if (PIEViewRect.Width > 0.0f && PIEViewRect.Height > 0.0f)
	{
		// Mouse는 뷰포트 패널 기준, PIEViewRect는 그 안의 게임 뷰 영역이다.
		const float U = (Mouse.X - PIEViewRect.X) / PIEViewRect.Width;
		const float V = (Mouse.Y - PIEViewRect.Y) / PIEViewRect.Height;
		GameViewport.MouseMove(nullptr,
		                       static_cast<int32>(U * GameViewport.GetWidth()),
		                       static_cast<int32>(V * GameViewport.GetHeight()));
	}

	constexpr EMouseButton MouseButtons[] = {EMouseButton::Left, EMouseButton::Right};
	for (EMouseButton Button : MouseButtons)
	{
		const int32 Key = Button == EMouseButton::Left ? static_cast<int32>(EKeyCode::LButton) : static_cast<int32>(EKeyCode::RButton);
		if (FInputSystem::IsMousePressed(Button) && !bCaptureStartedThisFrame)
			GameViewport.InputKey(nullptr, Key, true);
		if (FInputSystem::IsMouseReleased(Button))
			GameViewport.InputKey(nullptr, Key, false);
	}
	float MouseX = static_cast<float>(FInputSystem::GetMouseDeltaX());
	float MouseY = static_cast<float>(FInputSystem::GetMouseDeltaY());
	if (bGameMouseCaptured)
	{
		// 캡처 중에는 WM_MOUSEMOVE 좌표 차 대신 "지난 프레임에 놓아 둔 중앙에서 얼마나 움직였나"를 쓴다.
		// 커서가 가장자리에 닿아 이동량이 0이 되는 일이 없고, 어느 창이 메시지를 받든 상관없다.
		POINT Cursor{};
		if (::GetCursorPos(&Cursor))
		{
			MouseX = static_cast<float>(Cursor.x - PIECaptureCenterX);
			MouseY = static_cast<float>(Cursor.y - PIECaptureCenterY);
		}
		if (bCaptureStartedThisFrame || !RecenterPIEMouseCapture())
			MouseX = MouseY = 0.0f;
	}
	GameViewport.InputAxis(nullptr, 0, EGameInputAxis::MouseX, MouseX, DeltaTime);
	GameViewport.InputAxis(nullptr, 0, EGameInputAxis::MouseY, MouseY, DeltaTime);
	if (WheelDelta != 0)
		GameViewport.InputAxis(nullptr, 0, EGameInputAxis::MouseWheel, static_cast<float>(WheelDelta), DeltaTime);
}

bool UEditorEngine::GetPIECaptureScreenRect(int32& OutLeft, int32& OutTop, int32& OutRight, int32& OutBottom) const
{
	if (IsPIEInWindow())
	{
		RECT Client{};
		if (!::GetClientRect(PIEWindow->GetHandle(), &Client))
			return false;
		POINT TopLeft{Client.left, Client.top};
		POINT BottomRight{Client.right, Client.bottom};
		::ClientToScreen(PIEWindow->GetHandle(), &TopLeft);
		::ClientToScreen(PIEWindow->GetHandle(), &BottomRight);
		OutLeft = TopLeft.x;
		OutTop = TopLeft.y;
		OutRight = BottomRight.x;
		OutBottom = BottomRight.y;
	}
	else
	{
		if (!ViewportsPanel)
			return false;
		// PIE 게임 영역은 Viewports 패널 내용 기준, 패널 원점은 화면 좌표. 비율 고정 시 검은 띠 밖으로 커서를 가두지 않는다.
		const FRect ViewRect = GetPIEGameViewRect();
		if (ViewRect.Width <= 0.0f || ViewRect.Height <= 0.0f)
			return false;
		const FVector2 Origin = ViewportsPanel->GetContentOrigin();
		OutLeft = static_cast<int32>(Origin.X + ViewRect.X);
		OutTop = static_cast<int32>(Origin.Y + ViewRect.Y);
		OutRight = static_cast<int32>(Origin.X + ViewRect.X + ViewRect.Width);
		OutBottom = static_cast<int32>(Origin.Y + ViewRect.Y + ViewRect.Height);
	}
	return OutRight - OutLeft > 2 && OutBottom - OutTop > 2;
}

float UEditorEngine::GetPIEAspectRatio() const
{
	return EditorSettings ? GetPIEAspectRatioFromPreset(EditorSettings->GetSettings().PIEAspectRatioPreset) : 0.0f;
}

FRect UEditorEngine::GetPIEGameViewRect(int32 ViewIndex) const
{
	if (ViewIndex < 0)
		ViewIndex = PIEViewIndex;
	if (ViewIndex < 0 || ViewIndex >= AllViewportClients.Num() || !AllViewportClients[ViewIndex])
		return {};
	const float Aspect = GetPIEAspectRatio();
	if (Aspect <= 0.0f)
		return AllViewportClients[ViewIndex]->GetRect();
	// 뷰포트 툴바가 View 위쪽을 덮으므로 그 아래 영역에 맞춰야 게임 상단이 가려지지 않는다.
	const FRect Bounds = ViewportsPanel ? ViewportsPanel->GetViewBoundsBelowToolbar(ViewIndex)
	                                    : AllViewportClients[ViewIndex]->GetRect();
	return FGameViewportClient::ConstrainAspectRatio(Bounds, Aspect);
}

bool UEditorEngine::RecenterPIEMouseCapture()
{
	int32 Left, Top, Right, Bottom;
	if (!GetPIECaptureScreenRect(Left, Top, Right, Bottom))
		return false;
	// 패널 이동·크기 변경을 따라가도록 매 프레임 다시 가둔다
	const RECT Clip{Left, Top, Right, Bottom};
	::ClipCursor(&Clip);
	PIECaptureCenterX = (Left + Right) / 2;
	PIECaptureCenterY = (Top + Bottom) / 2;
	::SetCursorPos(PIECaptureCenterX, PIECaptureCenterY);
	return true;
}

void UEditorEngine::BeginPIEMouseCapture()
{
	bPendingPIEMouseCapture = false;
	if (bGameMouseCaptured || !RecenterPIEMouseCapture())
		return;
	bGameMouseCaptured = true;
	// 숨은 커서가 에디터 UI(툴바, 패널)를 누르거나 hover하지 않게 한다
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
}

void UEditorEngine::EndPIEMouseCapture()
{
	bPendingPIEMouseCapture = false;
	if (!bGameMouseCaptured)
		return;
	bGameMouseCaptured = false;
	::ClipCursor(nullptr);
	ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouse;

	// 캡처 중 SetCursorPos가 만든 이동이 풀린 직후 델타로 튀지 않게 현재 위치로 맞춘다
	POINT Cursor{};
	const HWND InputWindow = IsPIEInWindow() ? PIEWindow->GetHandle() : MainWindow->GetHandle();
	if (::GetCursorPos(&Cursor) && ::ScreenToClient(InputWindow, &Cursor))
		FInputSystem::SyncMousePosition(Cursor.x, Cursor.y);
}

// Play 버튼은 요청만 남긴다. 실제 시작은 다음 프레임의 시작에서 한다. UE의 같은 이름 함수와 같은 역할이다.
void UEditorEngine::StartQueuedPlaySessionRequest()
{
	if (!bPlaySessionRequested)
		return;
	bPlaySessionRequested = false;

	const bool bSimulate = bSimulateRequested;
	bSimulateRequested = false;
	if (!PlayWorld)
	{
		StartPlayInEditorSession(bSimulate);
	}
}

void UEditorEngine::StartPlayInEditorSession(bool bSimulate)
{
	// 에디터와 게임이 동시에 커서를 고정하거나 NoMouse를 서로 해제하지 않게 한다.
	EndViewportNavCapture();
	LeftPressViewIndex = -1;
	// 별도 창 모드면 패널 View는 모두 에디터 월드로 두고 창 하나에만 PIE 월드를 그린다.
	// 창을 만들지 못하면 선택한 View에서 실행한다.
	// Simulate는 UE처럼 항상 레벨 에디터 뷰포트 안에서 돈다. (F8로 게임 화면과 오가려면 바꿔 끼울 View가 필요하다)
	const bool bNewWindow = !bSimulate && (PlayMode == EPlayModeType::InEditorFloating);

	// 게임 커서는 패키징된 게임과 같은 설정에서 읽는다. 창 클래스 커서로 달 수 있게 미리 만들어 둔다.
	{
		const FGameSettings GameSettings = FGameSettings::Load(FPaths::ToUtf8(FPaths::ProjectDir() / L"Config/DefaultGame.ini"));
		if (!GameSettings.CursorImage.empty())
			FWindow::SetCursorImage(GameSettings.CursorImage,
			                        static_cast<int32>(GameSettings.CursorHotspotX),
			                        static_cast<int32>(GameSettings.CursorHotspotY));
	}

	PIEStartEditorViewIndex = ViewportsPanel ? ViewportsPanel->GetActiveViewIndex() : 0;
	if (bNewWindow && CreatePIEWindow())
		PIEViewIndex = -2;
	else
		// 지금 편집 중인 View 하나만 PIE 월드를 보여준다.
		PIEViewIndex = PIEStartEditorViewIndex;

	FWorldContext& PIEContext = CreateNewWorldContext(EWorldType::PIE);
	PIEContext.PIEInstance = 0;
	// PIE를 다시 시작하면 에디터 밖에서 저장한 위젯 파일도 다시 읽는다.
	FWidgetAssetCache::Clear();
	UGameInstance* GameInstance = NewObject<UGameInstance>();
	GameInstance->SetWorldContext(&PIEContext);
	if (!GameInstance->InitializeForPlayInEditor(0) ||
	    !GameInstance->StartPlayInEditorGameInstance())
	{
		UWorld* FailedWorld = PIEContext.World();
		DestroyWorldContext(FailedWorld);
		PIEViewIndex = InvalidViewIndex;
		PIEStartEditorViewIndex = InvalidViewIndex;
		DestroyPIEWindow();
		return;
	}
	PlayWorld = GameInstance->GetWorld();

	// PIE 게임 화면은 게임 뷰포트 클라이언트의 Draw가 그린다. 그 위에 에디터가 올릴 디버그 표시를 여기서 등록해 둔다.
	// Draw가 패스를 등록할 때마다 이 함수를 부른다. SIE 화면은 레벨 에디터 뷰포트가 그리므로 여기를 거치지 않는다.
	if (FGameViewportClient* GameClient = PIEContext.GameViewport.get())
	{
		GameClient->DebugDrawDelegate = [this, GameClient](const FSceneView& SceneView, FSceneOverlayCallbacks& Overlays)
		{
			// Settings > Debug Draw (PIE)

			Overlays.EditorSurface = [&SceneView, this, GameClient]
			{
				if (EditorSettings->GetSettings().ShowFlags.NavMesh)
				{
					UWorld* World = GameClient->GetWorld();
					FTriangleBatcher* TriangleBatcher = World->TriangleBatcher.get();
					TriangleBatcher->BeginFrame();
					FNavigationDebug::DrawNavMeshSurface(World, TriangleBatcher);
					TriangleBatcher->OnRender(SceneView.ViewProjectionMatrix);
				}
			};


				
			Overlays.EditorLines = [this, &SceneView, GameClient]
			{
				DrawPIEDebug(GameClient->GetWorld(), SceneView.ViewProjectionMatrix);
			};
		};
	}

	if (!bNewWindow && PIEContext.GameViewport && ViewportsPanel)
	{
		ViewportsPanel->SetGameViewportClient(PIEStartEditorViewIndex, PIEContext.GameViewport.get());
	}
	bPIEMouseWasUncaptured = true;
	if (bSimulate && !bNewWindow && ViewportsPanel)
	{
		// 게임 화면을 거치지 않고 에디터 뷰포트로 PIE 월드를 보여 준다. 카메라는 지금 보던 에디터 카메라 그대로다.
		ViewportsPanel->ClearGameViewportClient();
		bIsSimulatingInEditor = true;
		bPendingPIEMouseCapture = false;
	}
	else
	{
		// 시작할 때는 커서를 그대로 두고, 게임 화면을 한 번 클릭하면 잡는다 (Shift+F1로 해제).
		// 그 클릭은 게임에 넘기지 않는다 (TickPIEInput의 bCaptureStartedThisFrame).
		bPendingPIEMouseCapture = false;
	}

	OnActiveWorldChanged();
}

UWorld* UEditorEngine::CreatePIEWorldByDuplication(FWorldContext& PIEContext, UWorld* InEditorWorld)
{
	UWorld* NewPIEWorld = UWorld::GetDuplicatedWorldForPIE(InEditorWorld);
	if (!NewPIEWorld)
		return nullptr;
	const int32 StartView = PIEStartEditorViewIndex;
	if (StartView >= 0 && StartView < AllViewportClients.Num() && AllViewportClients[StartView] && NewPIEWorld->GetMainCamera())
	{
		FEditorViewportClient* Source = AllViewportClients[StartView];
		UCameraComponent* Camera = NewPIEWorld->GetMainCamera()->GetCameraComponent();
		Camera->SetWorldLocationAndRotation(Source->GetViewLocation(), Source->GetViewRotation(), false);
		Camera->SetFieldOfView(Source->GetViewFOV());
		Camera->SetOrthoWidth(Source->GetOrthoWidth());
		Camera->SetIsOrthogonal(!Source->IsPerspective());
	}
	PIEContext.SetCurrentWorld(NewPIEWorld);
	return NewPIEWorld;
}

void UEditorEngine::EndPlayMap()
{
	if (!PlayWorld)
		return;
	EndPIEMouseCapture();
	ApplyPIEGameCursor(false);
	bIsPaused = false;
	bStepRequested = false;
	bIsSimulatingInEditor = false;

	ResetSceneSelection();
	if (ViewportsPanel)
		ViewportsPanel->ClearGameViewportClient();
	DestroyWorldContext(PlayWorld);
	PlayWorld = nullptr;
	PIEViewIndex = InvalidViewIndex;
	PIEStartEditorViewIndex = InvalidViewIndex;
	DestroyPIEWindow();
	OnActiveWorldChanged();
}

bool UEditorEngine::CreatePIEWindow()
{
	constexpr int32 DefaultWidth = 1280;
	constexpr int32 DefaultHeight = 720;

	TUniquePtr<FWindow> NewWindow = MakeUnique<FWindow>();
	if (!NewWindow->Create(::GetModuleHandleW(nullptr), DefaultWidth, DefaultHeight, L"Kurisu Engine - PIE"))
	{
		KRS_LOG(Error, "Failed to create PIE window. Falling back to the selected viewport.");
		return false;
	}
	// 닫기 버튼은 PIE만 끝내고, ImGui는 메인 창 입력만 받도록 훅을 끊는다.
	NewWindow->SetQuitOnClose(false);
	NewWindow->SetReceivesWndProcHook(false);

	PIEWindow = std::move(NewWindow);
	PIESwapchain = MakeUnique<FSwapchain>(GetEngineLoop().GetRenderDevice(), PIEWindow.get());
	PIETargetWidth = 0;
	PIETargetHeight = 0;
	PIEWindow->Show();
	return true;
}

void UEditorEngine::DestroyPIEWindow()
{
	if (!PIEWindow)
		return;

	PIETargetWidth = 0;
	PIETargetHeight = 0;
	bPIEWindowRendered = false;

	// Swapchain이 창 핸들을 출력 대상으로 쥐고 있으므로 창보다 먼저 놓는다.
	PIESwapchain.reset();
	PIEWindow->Destroy();
	PIEWindow.reset();

	// PIE 창이 포커스를 갖고 있었다면 에디터로 돌려준다.
	::SetForegroundWindow(MainWindow->GetHandle());
}

bool UEditorEngine::UpdatePIEWindowTargets()
{
	const uint32 Width = PIEWindow->GetWidth();
	const uint32 Height = PIEWindow->GetHeight();
	// 최소화 중에는 그릴 대상이 없다.
	if (Width == 0 || Height == 0 || ::IsIconic(PIEWindow->GetHandle()))
	{
		return false;
	}

	if (PIEWindow->CheckResized())
		PIESwapchain->Resize(Width, Height);

	if (Width != PIETargetWidth || Height != PIETargetHeight)
	{
		FWorldContext* Context = GetPIEWorldContext();
		if (!Context || !Context->GameViewport)
			return false;
		Context->GameViewport->Resize(Width, Height);
		if (!Context->GameViewport->GetViewTargets().IsValidFor(Width, Height))
		{
			return false;
		}

		PIETargetWidth = Width;
		PIETargetHeight = Height;
	}

	return true;
}

void UEditorEngine::CopyPIEWindowToBackbuffer()
{
	if (!PIESwapchain)
		return;

	FTexture2D* Backbuffer = PIESwapchain->GetBackbuffer();
	FWorldContext* Context = GetPIEWorldContext();
	FTexture2D* PIEColorTarget = Context && Context->GameViewport
	                                 ? Context->GameViewport->GetColorTarget()
	                                 : nullptr;
	if (!Backbuffer || !PIEColorTarget ||
	    Backbuffer->GetWidth() != PIETargetWidth ||
	    Backbuffer->GetHeight() != PIETargetHeight)
		return;

	RenderCommand::CopyTexture(Backbuffer, PIEColorTarget);
	bPIEWindowRendered = true;
}
