#include "EnginePCH.h"
#include "Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Level.h"
#include "Camera/CameraActor.h"
#include "Audio/AudioDevice.h"

#include "Serialization/JsonArchive.h"
#include "Core/SplashScreen.h"
#include "Core/Window.h"
#include "Launch/LaunchEngineLoop.h"
#include "Core/CoreGlobals.h"

UEngine* GEngine = nullptr;

bool UEngine::Init()
{
	// 모든 엔진 모드가 공통으로 쓰는 것만 여기서 준비한다. 월드와 뷰포트는 서브클래스의 Init이 만든다.
	InitializeAudioDevice(); // 실패해도 엔진은 계속 (UE도 장치가 없으면 Null 디바이스로 돈다)
	return true;
}

void UEngine::RequestQuitGame()
{
	// 창 닫기와 같은 경로라 저장·정리 단계를 똑같이 거친다.
	RequestEngineExit("quit from script");
}

void UEngine::InitializeAudioDevice()
{
	MainAudioDevice = new FAudioDevice();
	if (!MainAudioDevice->Init())
	{
		KRS_LOG(Warning, "[Audio] No audio device. Sound disabled.");
		delete MainAudioDevice;
		MainAudioDevice = nullptr;
	}
}

void UEngine::ShutdownAudioDevice()
{
	if (!MainAudioDevice)
		return;
	MainAudioDevice->Teardown(); // 오디오 스레드 종료. 이후 USoundWave를 지워도 안전
	delete MainAudioDevice;
	MainAudioDevice = nullptr;
}

FWorldContext& UEngine::CreateNewWorldContext(EWorldType WorldType)
{
	FWorldContext* NewWorldContext = new FWorldContext();
	WorldContextlist.Add(NewWorldContext);
	NewWorldContext->WorldType = WorldType;
	NewWorldContext->ContextHandle = FName();

	return *NewWorldContext;
}

FWorldContext* UEngine::GetWorldContextFromWorld(const UWorld* InWorld)
{
	for (FWorldContext& WorldContext : WorldContextlist)
	{
		if (WorldContext.World() == InWorld)
		{
			return &WorldContext;
		}
	}
	return nullptr;
}

FWorldContext* UEngine::GetWorldContextFromType(EWorldType WorldType)
{
	for (FWorldContext& Context : WorldContextlist)
		if (Context.WorldType == WorldType)
			return &Context;
	return nullptr;
}

FWorldContext* UEngine::GetWorldContextFromPIEInstance(int32 PIEInstance)
{
	for (FWorldContext& Context : WorldContextlist)
		if (Context.WorldType == EWorldType::PIE && Context.PIEInstance == PIEInstance)
			return &Context;
	return nullptr;
}

UWorld* UEngine::GetEditorWorld() const
{
	for (const FWorldContext& Context : WorldContextlist)
		if (Context.WorldType == EWorldType::Editor)
			return Context.World();
	return nullptr;
}

UWorld* UEngine::CreatePIEWorldByDuplication(FWorldContext& Context, UWorld* SourceWorld)
{
	UWorld* World = UWorld::GetDuplicatedWorldForPIE(SourceWorld);
	if (World)
		Context.SetCurrentWorld(World);
	return World;
}

void UEngine::DestroyWorldContext(UWorld* InWorld)
{
	for (int32 idx = 0; idx < WorldContextlist.Num(); ++idx)
	{
		if (WorldContextlist[idx].World() == InWorld)
		{
			const EWorldType ContextType = WorldContextlist[idx].WorldType;
			if (WorldContextlist[idx].GameViewport)
			{
				WorldContextlist[idx].GameViewport->LostFocus();
				WorldContextlist[idx].GameViewport->Reset();
			}
			if (WorldContextlist[idx].OwningGameInstance)
			{
				UGameInstance* Instance = WorldContextlist[idx].OwningGameInstance;
				Instance->Shutdown();
				delete Instance;
			}
			WorldContextlist[idx].SetCurrentWorld(nullptr);
			WorldContextlist.RemoveAt(idx);
			if (
			    ContextType == EWorldType::PIE ||
			    ContextType == EWorldType::Game ||
			    ContextType == EWorldType::EditorPreview)
			{
				DestroyWorld(InWorld);
			}
			break;
		}
	}
}

void UEngine::DestroyWorld(UWorld* InWorld)
{
	if (!InWorld)
		return;

	InWorld->DestroyWorld();

	// 이 월드에서 재생하던 오디오를 모두 정리
	if (MainAudioDevice)
		MainAudioDevice->Flush(InWorld);

	delete InWorld;
}

void UEngine::SetClientTravel(UWorld* InWorld, const FURL& URL)
{
	if (!InWorld || InWorld->IsTearingDown() || URL.Map.empty())
		return;

	if (FWorldContext* Context = GetWorldContextFromWorld(InWorld))
		Context->TravelURL = URL;
}

void UEngine::TickWorldTravel(FWorldContext& Context)
{
	if (Context.TravelURL.Map.empty())
		return;

	// 새 월드의 BeginPlay에서 다시 이동을 요청할 수 있으므로, 복사하고 비운 뒤 맵을 연다.
	const FURL URL = Context.TravelURL;
	Context.TravelURL = FURL();
	const FString LoadingPrefix = std::move(Context.TravelLoadingPrefix);
	const int32 LoadingFrames = Context.TravelLoadingFrames;
	Context.TravelLoadingPrefix.clear();
	Context.TravelLoadingFrames = 0;
	// 게임 뷰포트의 화면 좌표를 사용한다. PIE에서는 에디터 창 전체와 영역이 다르다.
	RECT Bounds{};
	bool bHasBounds = false;
	if (Context.GameViewport)
	{
		const FRect& ViewRect = Context.GameViewport->GetRect();
		if (ViewRect.Width > 0.0f && ViewRect.Height > 0.0f)
		{
			Bounds.left = static_cast<LONG>(ViewRect.X);
			Bounds.top = static_cast<LONG>(ViewRect.Y);
			Bounds.right = static_cast<LONG>(ViewRect.X + ViewRect.Width);
			Bounds.bottom = static_cast<LONG>(ViewRect.Y + ViewRect.Height);
			bHasBounds = true;
		}
	}
	const bool bLoadingScreen = bHasBounds && !LoadingPrefix.empty() &&
	    FSplashScreen::ShowAnimated(GetModuleHandleW(nullptr), LoadingPrefix, LoadingFrames, 180,
	                                &Bounds);
	LoadMap(Context, URL);
	// LoadMap이 돌아와도 새 월드는 아직 한 프레임도 그리지 않았다. 여기서 바로 닫으면
	// 로딩창이 사라진 다음에 첫 프레임 준비로 또 멈춘다. 실제로 화면에 나온 뒤에 닫는다.
	if (bLoadingScreen)
		LoadingScreenFramesLeft = 2;
}

void UEngine::NotifyFramePresented()
{
	if (LoadingScreenFramesLeft > 0 && --LoadingScreenFramesLeft == 0)
	{
		// 새 화면이 나왔다. 바로 치우지 않고 서서히 걷는다. 페이드가 도는 동안에도
		// 게임은 계속 그려야 하므로, 여기서 join 하지 않고 프레임만 더 센다.
		FSplashScreen::BeginFadeOut();
		LoadingScreenFadeFramesLeft = 15; // 약 0.25초. 페이드(0.18초)보다 넉넉하게.
		return;
	}
	if (LoadingScreenFadeFramesLeft > 0 && --LoadingScreenFadeFramesLeft == 0)
		FSplashScreen::Hide();
}

bool UEngine::LoadMap(FWorldContext& Context, const FURL& URL)
{
	// 새 월드를 먼저 읽는다. 파일이 없거나 깨졌으면 지금 월드를 그대로 둔다.
	UWorld* NewWorld = UWorld::CreateWorld(Context.WorldType, true);
	if (!NewWorld)
		return false;
	if (!FJsonArchive::LoadWorld(NewWorld, URL.Map))
	{
		KRS_LOG(Error, "Failed to load map: {}", URL.Map);
		DestroyWorld(NewWorld);
		return false;
	}

	NewWorld->URL = URL;
	PreLoadMap(Context);
	if (Context.GameViewport)
	{
		Context.GameViewport->ClearViewportWidgets();
		Context.GameViewport->SetWorld(nullptr);
	}

	DestroyWorld(Context.World());

	Context.SetCurrentWorld(NewWorld);
	if (Context.GameViewport)
		Context.GameViewport->SetWorld(NewWorld);
	NewWorld->BeginPlay();
	PostLoadMap(Context);

	KRS_LOG(Info, "Map loaded: {} (PlayerStart: {})", URL.Map, URL.Portal.ToString());
	return true;
}

void FWorldContext::SetCurrentWorld(UWorld* World)
{
	ThisCurrentWorld = World;
}
