#include "EnginePCH.h"

#include "Window.h"
#include "Core/Windows/ResourceIds.h"
#include "Input/InputSystem.h"
#include "Render/ImageLoader.h"
#include "Core/Misc/Paths.h"

#include <dwmapi.h>
#include <imm.h>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "imm32")

namespace
{
	// 등록 전에는 nullptr이며, 그 동안의 메시지는 창이 직접 처리한다.
	FWndProcHook GWndProcHook = nullptr;

	// WM_CHAR로 서로게이트 쌍의 앞쪽 절반이 먼저 오면 뒤쪽이 올 때까지 들고 있는다.
	wchar_t GPendingHighSurrogate = 0;

	FString WideToUtf8(const wchar_t* Text, int32 Length)
	{
		if (Length <= 0)
			return {};
		const int32 Needed = WideCharToMultiByte(CP_UTF8, 0, Text, Length, nullptr, 0, nullptr, nullptr);
		FString Out(static_cast<size_t>(Needed > 0 ? Needed : 0), '\0');
		if (Needed > 0)
			WideCharToMultiByte(CP_UTF8, 0, Text, Length, Out.data(), Needed, nullptr, nullptr);
		return Out;
	}

	FString ReadImeString(HIMC Context, DWORD Index)
	{
		const LONG Bytes = ImmGetCompositionStringW(Context, Index, nullptr, 0);
		if (Bytes <= 0)
			return {};
		std::wstring Wide(static_cast<size_t>(Bytes) / sizeof(wchar_t), L'\0');
		ImmGetCompositionStringW(Context, Index, Wide.data(), Bytes);
		return WideToUtf8(Wide.data(), static_cast<int32>(Wide.size()));
	}

	void HandleCharMessage(wchar_t Char)
	{
		if (Char >= 0xD800 && Char <= 0xDBFF)
		{
			GPendingHighSurrogate = Char;
			return;
		}
		if (Char >= 0xDC00 && Char <= 0xDFFF)
		{
			if (GPendingHighSurrogate)
			{
				const wchar_t Pair[2] = {GPendingHighSurrogate, Char};
				FInputSystem::OnTextInput(WideToUtf8(Pair, 2));
			}
			GPendingHighSurrogate = 0;
			return;
		}
		GPendingHighSurrogate = 0;
		// Backspace, Enter, Tab 같은 제어 문자는 키 입력으로만 다룬다.
		if (Char < 0x20 || Char == 0x7F)
			return;
		FInputSystem::OnTextInput(WideToUtf8(&Char, 1));
	}

	// 확정된 글자는 문자 입력으로, 조합 중인 글자는 조합 상태로 넘긴다. 한 메시지에 둘 다 올 수 있다.
	void HandleImeComposition(HWND hWnd, LPARAM lParam)
	{
		HIMC Context = ImmGetContext(hWnd);
		if (!Context)
			return;
		if (lParam & GCS_RESULTSTR)
			FInputSystem::OnTextInput(ReadImeString(Context, GCS_RESULTSTR));
		if (lParam & GCS_COMPSTR)
			FInputSystem::SetTextComposition(ReadImeString(Context, GCS_COMPSTR));
		else if (lParam & GCS_RESULTSTR)
			FInputSystem::SetTextComposition({});
		ImmReleaseContext(hWnd, Context);
	}

	// 기본 프레임의 크기 조절 테두리 두께. 창의 DPI에 맞춘 값이다.
	int GetFrameThicknessX(HWND hWnd)
	{
		const UINT Dpi = GetDpiForWindow(hWnd);
		return GetSystemMetricsForDpi(SM_CXFRAME, Dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, Dpi);
	}

	int GetFrameThicknessY(HWND hWnd)
	{
		const UINT Dpi = GetDpiForWindow(hWnd);
		return GetSystemMetricsForDpi(SM_CYFRAME, Dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, Dpi);
	}

	// Create가 창 클래스에 달아 주는 커서. 없으면 OS 화살표를 쓴다.
	HCURSOR GCustomCursor = nullptr;

	// 32비트 알파 비트맵과 빈 마스크로 커서를 만든다. 마스크는 알파가 대신하므로 0으로 둔다.
	HCURSOR CreateCursorFromImage(const FImageData& Image, int32 HotspotX, int32 HotspotY)
	{
		BITMAPINFO Info{};
		Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		Info.bmiHeader.biWidth = static_cast<LONG>(Image.Width);
		Info.bmiHeader.biHeight = -static_cast<LONG>(Image.Height); // 음수 = 위에서 아래로 (stb 순서)
		Info.bmiHeader.biPlanes = 1;
		Info.bmiHeader.biBitCount = 32;
		Info.bmiHeader.biCompression = BI_RGB;

		void* Bits = nullptr;
		HBITMAP Color = CreateDIBSection(nullptr, &Info, DIB_RGB_COLORS, &Bits, nullptr, 0);
		if (!Color)
			return nullptr;

		// stb는 RGBA, GDI는 BGRA 순서다. 알파는 그대로 둔다.
		const uint8* Src = Image.Pixels.GetData();
		uint8* Dst = static_cast<uint8*>(Bits);
		const uint32 PixelCount = Image.Width * Image.Height;
		for (uint32 i = 0; i < PixelCount; ++i)
		{
			Dst[i * 4 + 0] = Src[i * 4 + 2];
			Dst[i * 4 + 1] = Src[i * 4 + 1];
			Dst[i * 4 + 2] = Src[i * 4 + 0];
			Dst[i * 4 + 3] = Src[i * 4 + 3];
		}

		HBITMAP Mask = CreateBitmap(static_cast<int>(Image.Width), static_cast<int>(Image.Height), 1, 1, nullptr);
		if (!Mask)
		{
			DeleteObject(Color);
			return nullptr;
		}

		ICONINFO IconInfo{};
		IconInfo.fIcon = FALSE; // FALSE = 커서. 핫스팟이 의미를 가진다.
		IconInfo.xHotspot = static_cast<DWORD>(HotspotX);
		IconInfo.yHotspot = static_cast<DWORD>(HotspotY);
		IconInfo.hbmMask = Mask;
		IconInfo.hbmColor = Color;

		HCURSOR Cursor = static_cast<HCURSOR>(CreateIconIndirect(&IconInfo));
		DeleteObject(Mask);
		DeleteObject(Color);
		return Cursor;
	}
}

void FWindow::SetCursorImage(const FString& Path, int32 HotspotX, int32 HotspotY)
{
	const FImageData Image = ImageLoader::Load(FPaths::ResolveContentPath(Path));
	if (!Image.IsValid() || Image.BytesPerPixel != 4)
		return;
	if (HCURSOR Cursor = CreateCursorFromImage(Image, HotspotX, HotspotY))
	{
		if (GCustomCursor)
			DestroyCursor(GCustomCursor);
		GCustomCursor = Cursor;
	}
}

bool FWindow::HasCustomCursor()
{
	return GCustomCursor != nullptr;
}

void FWindow::UseCustomCursorForWindow(HWND hWnd, bool bUseCustom)
{
	if (!hWnd)
		return;
	HCURSOR Desired = (bUseCustom && GCustomCursor) ? GCustomCursor : LoadCursorW(nullptr, IDC_ARROW);
	if (!Desired)
		return;
	if (reinterpret_cast<HCURSOR>(GetClassLongPtrW(hWnd, GCLP_HCURSOR)) == Desired)
		return;
	SetClassLongPtrW(hWnd, GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(Desired));
	// 다음 WM_SETCURSOR를 기다리지 않고 지금 보이는 커서도 바꾼다.
	::SetCursor(Desired);
}

void FWindow::SetWndProcHook(FWndProcHook Hook)
{
	GWndProcHook = Hook;
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	FWindow* window = nullptr;

	if (msg == WM_NCCREATE)
	{
		CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
		window = reinterpret_cast<FWindow*>(cs->lpCreateParams);

		SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
	}
	else
	{
		window = reinterpret_cast<FWindow*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
	}

	// 훅을 받지 않는 창의 메시지는 ImGui 입력 상태에 섞이지 않게 바로 창이 처리한다.
	if ((!window || window->ReceivesWndProcHook()) &&
	    GWndProcHook && GWndProcHook(hWnd, msg, wParam, lParam))
		return true;

	if (window)
		return window->HandleMessage(hWnd, msg, wParam, lParam);

	return DefWindowProc(hWnd, msg, wParam, lParam); // return 0 대신
}

namespace
{
	const wchar_t* FindKurisuIconPath(wchar_t* OutPath, DWORD MaxLen)
	{
		const DWORD Len = GetModuleFileNameW(nullptr, OutPath, MaxLen);
		if (Len == 0 || Len >= MaxLen)
			return nullptr;

		wchar_t Current[512]{};
		wcscpy_s(Current, OutPath);

		for (int Depth = 0; Depth < 6; ++Depth)
		{
			wchar_t* LastSlash = wcsrchr(Current, L'\\');
			if (!LastSlash)
				LastSlash = wcsrchr(Current, L'/');
			if (!LastSlash)
				break;
			*LastSlash = L'\0';

			wchar_t Candidate[512]{};
			swprintf_s(Candidate, L"%s\\EngineResources\\Icons\\Logo\\KurisuDrPepper.ico", Current);
			if (GetFileAttributesW(Candidate) != INVALID_FILE_ATTRIBUTES)
			{
				wcscpy_s(OutPath, MaxLen, Candidate);
				return OutPath;
			}
		}
		return nullptr;
	}

	void GetKurisuWindowIcons(HICON& OutBigIcon, HICON& OutSmallIcon)
	{
		static bool bLoaded = false;
		static HICON CachedBigIcon = nullptr;
		static HICON CachedSmallIcon = nullptr;

		if (!bLoaded)
		{
			bLoaded = true;
			wchar_t IconPath[512]{};
			if (FindKurisuIconPath(IconPath, 512))
			{
				const int SmallW = GetSystemMetrics(SM_CXSMICON);
				const int SmallH = GetSystemMetrics(SM_CYSMICON);
				CachedBigIcon = static_cast<HICON>(LoadImageW(nullptr, IconPath, IMAGE_ICON, 64, 64, LR_LOADFROMFILE));
				CachedSmallIcon = static_cast<HICON>(LoadImageW(nullptr, IconPath, IMAGE_ICON, SmallW, SmallH, LR_LOADFROMFILE));
			}
		}

		OutBigIcon = CachedBigIcon;
		OutSmallIcon = CachedSmallIcon;
	}
}

bool FWindow::Create(HINSTANCE hInstance, int InWidth, int InHeight, const wchar_t* Title, bool bBorderless)
{
	Width = InWidth;
	Height = InHeight;
	const wchar_t CLASS_NAME[] = L"EngineWindowClass";

	HICON BigIcon = nullptr;
	HICON SmallIcon = nullptr;
	GetKurisuWindowIcons(BigIcon, SmallIcon);

	WNDCLASS wc = {};
	wc.lpfnWndProc = WndProc;
	wc.hInstance = hInstance;
	wc.lpszClassName = CLASS_NAME;
	wc.hIcon = BigIcon ? BigIcon : LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ICON2));
	// 클래스 커서를 달아 두면 DefWindowProc이 클라이언트 영역에서 알아서 써 준다.
	wc.hCursor = GCustomCursor ? GCustomCursor : LoadCursorW(nullptr, IDC_ARROW);
	RegisterClassW(&wc);

	DWORD style = bBorderless ? WS_POPUP : WS_OVERLAPPEDWINDOW;

	// 원하는 클라이언트 크기 -> 실제 윈도우 크기로 보정
	RECT rc = {0, 0, InWidth, InHeight};
	AdjustWindowRect(&rc, style, FALSE); // FALSE = 메뉴 없음
	int WindowWidth = rc.right - rc.left;
	int WindowHeight = rc.bottom - rc.top;

	hWnd = CreateWindowEx(
	    0, CLASS_NAME, Title,
	    style,
	    bBorderless ? 0 : CW_USEDEFAULT, bBorderless ? 0 : CW_USEDEFAULT, WindowWidth, WindowHeight,
	    nullptr, nullptr, hInstance, this);

	if (hWnd == nullptr)
		return false;

	if (BigIcon)
	{
		SetClassLongPtrW(hWnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(BigIcon));
		SendMessageW(hWnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(BigIcon));
	}
	if (SmallIcon)
	{
		SetClassLongPtrW(hWnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(SmallIcon));
		SendMessageW(hWnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(SmallIcon));
	}

	// 초기화(스플래시)가 끝난 뒤 Show()로 띄운다.
	return true;
}

void FWindow::Show()
{
	ShowWindow(hWnd, SW_SHOW);
	UpdateWindow(hWnd);
	SetForegroundWindow(hWnd);
}

void FWindow::EnableCustomTitleBar(FCaptionHitTest HitTest)
{
	if (!hWnd)
		return;

	bCustomTitleBar = true;
	CaptionHitTest = HitTest;

	// 창 스타일(WS_OVERLAPPEDWINDOW)은 그대로 둬서 그림자, 스냅, 최소화 애니메이션을 유지한다.
	// DWM 프레임을 클라이언트 쪽으로 1픽셀 넓혀야 기본 프레임을 없앤 뒤에도 그림자가 남는다.
	const MARGINS Margins{0, 0, 1, 0};
	DwmExtendFrameIntoClientArea(hWnd, &Margins);

	// WM_NCCALCSIZE를 다시 받아 기본 제목 표시줄을 걷어낸다. 클라이언트 크기가 바뀌므로 WM_SIZE도 뒤따른다.
	SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
	             SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

LRESULT FWindow::HitTestCustomFrame(HWND hWnd, LPARAM lParam) const
{
	POINT Point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
	ScreenToClient(hWnd, &Point);

	RECT Client;
	GetClientRect(hWnd, &Client);

	// 최대화 상태에서는 테두리로 크기를 바꿀 수 없다.
	if (!IsZoomed(hWnd))
	{
		const int BorderX = GetFrameThicknessX(hWnd);
		const int BorderY = GetFrameThicknessY(hWnd);
		const bool bLeft = Point.x < BorderX;
		const bool bRight = Point.x >= Client.right - BorderX;
		const bool bTop = Point.y < BorderY;
		const bool bBottom = Point.y >= Client.bottom - BorderY;

		if (bTop && bLeft)
			return HTTOPLEFT;
		if (bTop && bRight)
			return HTTOPRIGHT;
		if (bBottom && bLeft)
			return HTBOTTOMLEFT;
		if (bBottom && bRight)
			return HTBOTTOMRIGHT;
		if (bLeft)
			return HTLEFT;
		if (bRight)
			return HTRIGHT;
		if (bTop)
			return HTTOP;
		if (bBottom)
			return HTBOTTOM;
	}

	// HTCAPTION을 돌려주면 끌기, 더블클릭 최대화, 우클릭 시스템 메뉴를 Windows가 처리한다.
	if (CaptionHitTest && CaptionHitTest(Point.x, Point.y))
		return HTCAPTION;

	return HTCLIENT;
}

void FWindow::Destroy()
{
	if (!hWnd)
		return;

	DestroyWindow(hWnd);
	hWnd = nullptr;
}

void FWindow::ProcessMessage(bool& bIsRunning)
{
	MSG msg;
	while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
	{
		TranslateMessage(&msg);
		DispatchMessage(&msg);
		if (msg.message == WM_QUIT)
		{
			bIsRunning = false;
		}
	}
}

LRESULT FWindow::HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_DPICHANGED:
	{
		const RECT* Suggested = reinterpret_cast<const RECT*>(lParam);
		SetWindowPos(hWnd, nullptr, Suggested->left, Suggested->top,
		             Suggested->right - Suggested->left, Suggested->bottom - Suggested->top,
		             SWP_NOZORDER | SWP_NOACTIVATE);
		return 0;
	}

	case WM_GETMINMAXINFO:
	{
		if (MinWidth <= 0 && MinHeight <= 0)
			break;
		// 창이 놓인 모니터의 배율을 따라간다. 다른 배율의 모니터로 옮기면 최소 크기도 함께 바뀐다.
		MINMAXINFO* Info = reinterpret_cast<MINMAXINFO*>(lParam);
		const UINT Dpi = GetDpiForWindow(hWnd);
		if (MinWidth > 0)
			Info->ptMinTrackSize.x = MulDiv(MinWidth, static_cast<int>(Dpi), 96);
		if (MinHeight > 0)
			Info->ptMinTrackSize.y = MulDiv(MinHeight, static_cast<int>(Dpi), 96);
		return 0;
	}

	case WM_NCCALCSIZE:
		if (!bCustomTitleBar || !wParam)
			return DefWindowProc(hWnd, msg, wParam, lParam);
		// 0을 돌려주면 창 전체가 클라이언트 영역이 된다.
		// 최대화된 창은 테두리 두께만큼 화면 밖으로 나가 있으므로 그만큼 안쪽으로 줄인다.
		if (IsZoomed(hWnd))
		{
			NCCALCSIZE_PARAMS* Params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
			const int BorderX = GetFrameThicknessX(hWnd);
			const int BorderY = GetFrameThicknessY(hWnd);
			Params->rgrc[0].left += BorderX;
			Params->rgrc[0].right -= BorderX;
			Params->rgrc[0].top += BorderY;
			Params->rgrc[0].bottom -= BorderY;
		}
		return 0;

	case WM_NCHITTEST:
		if (!bCustomTitleBar)
			return DefWindowProc(hWnd, msg, wParam, lParam);
		return HitTestCustomFrame(hWnd, lParam);

	case WM_LBUTTONDOWN:
		FInputSystem::OnMouseDown(EMouseButton::Left);
		break;
	case WM_LBUTTONUP:
		FInputSystem::OnMouseUp(EMouseButton::Left);
		break;
	case WM_RBUTTONDOWN:
		FInputSystem::OnMouseDown(EMouseButton::Right);
		break;
	case WM_RBUTTONUP:
		FInputSystem::OnMouseUp(EMouseButton::Right);
		break;
	case WM_MBUTTONDOWN:
		FInputSystem::OnMouseDown(EMouseButton::Middle);
		break;
	case WM_MBUTTONUP:
		FInputSystem::OnMouseUp(EMouseButton::Middle);
		break;
	case WM_XBUTTONDOWN:
	{
		int Button = GET_XBUTTON_WPARAM(wParam); // XBUTTON1 또는 XBUTTON2 매크로
		if (Button == XBUTTON1)
			FInputSystem::OnMouseDown(EMouseButton::Side1);
		else if (Button == XBUTTON2)
			FInputSystem::OnMouseDown(EMouseButton::Side2);
		break;
	}

	case WM_XBUTTONUP:
	{
		int Button = GET_XBUTTON_WPARAM(wParam); // XBUTTON1 또는 XBUTTON2 매크로
		if (Button == XBUTTON1)
			FInputSystem::OnMouseUp(EMouseButton::Side1);
		else if (Button == XBUTTON2)
			FInputSystem::OnMouseUp(EMouseButton::Side2);
		break;
	}

	case WM_MOUSEMOVE:
	{
		int MouseX = (int)(short)LOWORD(lParam);
		int MouseY = (int)(short)HIWORD(lParam);
		FInputSystem::OnMouseMove(MouseX, MouseY);
	}
	break;

	case WM_MOUSEWHEEL:
		FInputSystem::OnMouseWheelDelta(GET_WHEEL_DELTA_WPARAM(wParam));
		break;

	case WM_KEYDOWN:
		FInputSystem::OnKeyDown(static_cast<int>(wParam));
		break;

	case WM_KEYUP:
		FInputSystem::OnKeyUp(static_cast<int>(wParam));
		break;

	// Alt를 누른 상태의 키(Alt 자체 포함)는 WM_KEY* 대신 WM_SYSKEY*로 온다. Alt+P 같은 단축키를 위해 같이 기록한다.
	case WM_SYSKEYDOWN:
		FInputSystem::OnKeyDown(static_cast<int>(wParam));
		// Alt+F4(창 닫기)는 기본 처리로 넘긴다. 나머지는 넘기지 않아야 Alt가 시스템 메뉴를 열지 않는다
		if (wParam == VK_F4)
			return DefWindowProc(hWnd, msg, wParam, lParam);
		break;

	case WM_SYSKEYUP:
		FInputSystem::OnKeyUp(static_cast<int>(wParam));
		break;

	// Alt+문자 조합이 메뉴 단축키를 찾다 경고음을 내지 않도록 먹는다
	case WM_SYSCHAR:
		break;

	case WM_CHAR:
		HandleCharMessage(static_cast<wchar_t>(wParam));
		break;

	// 스크립트가 문자 입력을 켠 동안에는 IME 조합을 직접 받는다. 기본 처리로 넘기면
	// IME가 자기 조합 창을 띄우고 확정 글자를 WM_IME_CHAR로 한 번 더 보낸다.
	// 꺼져 있으면 에디터 ImGui 입력 칸이 쓰도록 기본 처리로 넘긴다.
	case WM_IME_STARTCOMPOSITION:
		if (FInputSystem::IsTextInputActive())
			return 0;
		return DefWindowProc(hWnd, msg, wParam, lParam);

	case WM_IME_COMPOSITION:
		if (FInputSystem::IsTextInputActive())
		{
			HandleImeComposition(hWnd, lParam);
			return 0;
		}
		return DefWindowProc(hWnd, msg, wParam, lParam);

	case WM_IME_ENDCOMPOSITION:
		FInputSystem::SetTextComposition({});
		if (FInputSystem::IsTextInputActive())
			return 0;
		return DefWindowProc(hWnd, msg, wParam, lParam);

	// 포커스를 잃으면 이후의 KeyUp/ButtonUp 메시지가 이 창으로 오지 않으므로
	// 눌린 상태가 그대로 남는다. 여기서 전부 비워준다.
	case WM_KILLFOCUS:
		FInputSystem::ClearAllStates();
		break;

	case WM_ACTIVATEAPP:
		if (wParam == FALSE)
			FInputSystem::ClearAllStates();
		break;

	// 포커스가 없는 동안 커서가 이동했어도 델타가 튀지 않도록 현재 위치로 맞춰준다.
	case WM_SETFOCUS:
	{
		POINT Cursor;
		if (GetCursorPos(&Cursor) && ScreenToClient(hWnd, &Cursor))
			FInputSystem::SyncMousePosition(Cursor.x, Cursor.y);
		break;
	}

	case WM_CLOSE:
		if (bQuitOnClose)
			return DefWindowProc(hWnd, msg, wParam, lParam);
		// 소유자가 다음 프레임에 정리하도록 요청만 남기고 창은 아직 파괴하지 않는다.
		bCloseRequested = true;
		break;

	case WM_DESTROY:
		if (bQuitOnClose)
			PostQuitMessage(0);
		// 파괴 뒤에 오는 메시지가 해제된 FWindow를 가리키지 않게 연결을 끊는다.
		SetWindowLongPtr(hWnd, GWLP_USERDATA, 0);
		break;

	case WM_SIZE:
		if (wParam == SIZE_MINIMIZED)
			break;

		Width = LOWORD(lParam);
		Height = HIWORD(lParam);

		if (wParam == SIZE_MAXIMIZED || wParam == SIZE_RESTORED)
		{
			if (!bIsInSizeMove)
				bIsResized = true;
		}
		break;

	case WM_ENTERSIZEMOVE:
		bIsInSizeMove = true;
		break;
	case WM_EXITSIZEMOVE:
	{
		RECT rc;
		GetClientRect(hWnd, &rc);
		Width = rc.right - rc.left;
		Height = rc.bottom - rc.top;

		bIsResized = true;
		bIsInSizeMove = false;
		break;
	}
	default:
		return DefWindowProc(hWnd, msg, wParam, lParam);
	}
	return 0;
}
