#include "EnginePCH.h"
#include "LuaBindings.h"
#include "LuaBindingsInternal.h"

#include "GameFramework/Actor.h"
#include "Script/LuaActorRef.h"
#include "Script/LuaWidgetRef.h"
#include "Script/CoroutineScheduler.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Core/Stats/LightweightStats.h"
#include <algorithm>
#include <cstdio>
#include <vector>
#include <fstream>
#include "Core/Misc/Paths.h"
#include "Engine/GameplayStatics.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Core/CoreGlobals.h"
#include "UI/UserWidget.h"
#include "UI/Button.h"
#include "UI/TextBlock.h"
#include "UI/ProgressBar.h"
#include "UI/Image.h"
#include "Script/LuaScriptManager.h"
#include "Asset/AssetManager.h"
#include "Text/Font.h"
#include "Text/Utf8.h"
#include "Audio/SoundWave.h"
#include "Audio/AudioDevice.h"

namespace
{
	struct FLuaClickBinding
	{
		AActor* Owner;
		FLuaWidgetRef Button;
	};
	TArray<FLuaClickBinding> ClickBindings;
	TArray<FLuaActorRef> PendingDestroies;
}

namespace LuaBindingsDetail
{
	AActor* OwnerFromEnv(sol::this_environment& ThisEnv)
	{
		if (!ThisEnv)
			return nullptr;

		sol::environment& Env = ThisEnv;
		sol::optional<FLuaActorRef> Ref = Env["obj"];
		return Ref
		           ? Ref->Get()
		           : nullptr;
	}

	UWorld* WorldFromEnv(sol::this_environment& ThisEnv, const char* FuncName)
	{
		AActor* Owner = OwnerFromEnv(ThisEnv);
		UWorld* World = Owner ? Owner->GetWorld() : nullptr;
		if (!World)
			throw sol::error(FString(FuncName) + " must be called from an actor script.");
		return World;
	}

	UWorld* WorldForSpawn(sol::this_environment& ThisEnv, const char* FuncName)
	{
		UWorld* World = WorldFromEnv(ThisEnv, FuncName);
		if (World->IsTearingDown())
			throw sol::error(FString(FuncName) + " cannot spawn actors while the world is tearing down.");
		return World;
	}

	void AddPendingDestroy(const FLuaActorRef& Ref)
	{
		PendingDestroies.Add(Ref);
	}

	void TrackClickBinding(AActor* Owner, const FLuaWidgetRef& Button)
	{
		ClickBindings.Add({Owner, Button});
	}
	
	// 사운드는 액터 스크립트뿐 아니라 Require 로 불러온 모듈 안에서도 울린다. 모듈 환경에는 obj 가
	// 없으므로, 액터를 못 찾으면 리스너가 들어 있는 월드(= 지금 재생 중인 게임 월드)를 쓴다.
	static UWorld* AudioWorld(sol::this_environment& ThisEnv)
	{
		if (AActor* Owner = OwnerFromEnv(ThisEnv))
			if (UWorld* World = Owner->GetWorld())
				return World;
		FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
		return AudioDevice ? AudioDevice->GetListener().World : nullptr;
	}

	void RegisterAudio(sol::state& Lua)
	{
		// 재생을 시작했으면 true. 디코딩에 실패한 경로를 스크립트가 한 번만 로그하도록 결과를 돌려준다.
		Lua.set_function("PlaySound2D", [](sol::this_environment ThisEnv, const FString& Path,
		                                   sol::optional<float> Volume, sol::optional<float> Pitch) -> bool
		                 {
				USoundWave* Sound = UAssetManager::Get().LoadSound(Path);
				if (!Sound)
					return false;
				UGameplayStatics::PlaySound2D(AudioWorld(ThisEnv), Sound,
					Volume.value_or(1.0f), Pitch.value_or(1.0f));
				return true; });

		Lua.set_function("PlaySoundAtLocation", [](sol::this_environment ThisEnv, const FString& Path,
		                                           const FVector& Location, sol::optional<float> Volume, sol::optional<float> Pitch) -> bool
		                 {
				USoundWave* Sound = UAssetManager::Get().LoadSound(Path);
				if (!Sound)
					return false;
				UGameplayStatics::PlaySoundAtLocation(AudioWorld(ThisEnv), Sound,
					Location, Volume.value_or(1.0f), Pitch.value_or(1.0f));
				return true; });

		// 반복 재생 핸들을 돌려준다. 실패하면 nil. 기본값은 월드가 내려갈 때 같이 멈추고,
		// bPersistent 면 레벨 전환을 넘어 이어진 뒤 게임 세션이 끝날 때 정리된다(BGM).
		Lua.set_function("PlaySoundLooping", [](sol::this_environment ThisEnv, const FString& Path,
		                                        sol::optional<float> Volume, sol::optional<float> Pitch,
		                                        sol::optional<bool> Persistent) -> sol::optional<double>
		                 {
				USoundWave* Sound = UAssetManager::Get().LoadSound(Path);
				if (!Sound)
					return sol::nullopt;
				const uint64 Handle = UGameplayStatics::PlaySoundLooping2D(AudioWorld(ThisEnv), Sound,
					Volume.value_or(1.0f), Pitch.value_or(1.0f), Persistent.value_or(false));
				if (Handle == 0)
					return sol::nullopt;
				return static_cast<double>(Handle); });

		Lua.set_function("StopSound", [](double Handle)
		                 { UGameplayStatics::StopSoundByHandle(static_cast<uint64>(Handle)); });

		Lua.set_function("SetSoundVolume", [](double Handle, float Volume)
		                 { UGameplayStatics::SetSoundVolumeByHandle(static_cast<uint64>(Handle), Volume); });

		Lua.set_function("IsSoundPlaying", [](double Handle)
		                 { return UGameplayStatics::IsSoundPlaying(static_cast<uint64>(Handle)); });

		Lua.set_function("SetMasterVolume", [](float Volume)
		                 { UGameplayStatics::SetMasterVolume(Volume); });

		// 모든 UButton이 공유하는 피드백 사운드. 빈 문자열이면 소리를 끈다.
		Lua.set_function("SetUIHoverSound", [](const FString& Path, sol::optional<float> Volume)
		                 { FUISound::SetHoverSound(Path, Volume.value_or(1.0f)); });
		Lua.set_function("SetUIClickSound", [](const FString& Path, sol::optional<float> Volume)
		                 { FUISound::SetClickSound(Path, Volume.value_or(1.0f)); });
	}

	void RegisterGameplay(sol::state& Lua)
	{
		// 사용자 기록은 콘텐츠와 분리하고, 스크립트에 임의 파일 접근 권한은 열지 않는다.
		Lua.set_function("LoadLeaderboardData", []() -> FString
		{
			const auto Path = FPaths::ProjectDir() / "Saved" / "Leaderboard.tsv";
			std::error_code Error;
			if (!std::filesystem::exists(Path, Error) && !Error) return {};
			if (Error || std::filesystem::file_size(Path, Error) > 4 * 1024 * 1024 || Error)
				throw sol::error("Cannot read leaderboard file");
			std::ifstream File(Path, std::ios::binary);
			if (!File) throw sol::error("Cannot open leaderboard file");
			FString Data((std::istreambuf_iterator<char>(File)), std::istreambuf_iterator<char>());
			if (File.bad()) throw sol::error("Cannot read leaderboard file");
			return Data;
		});
		Lua.set_function("SaveLeaderboardData", [](const FString& Data) -> bool
		{
			if (Data.size() > 4 * 1024 * 1024) return false;
			const auto Directory = FPaths::ProjectDir() / "Saved";
			std::error_code Error;
			std::filesystem::create_directories(Directory, Error);
			if (Error) return false;
			const auto Path = Directory / "Leaderboard.tsv";
			const auto Temporary = Directory / "Leaderboard.tsv.tmp";
			std::ofstream File(Temporary, std::ios::binary | std::ios::trunc);
			if (!File) return false;
			File.write(Data.data(), static_cast<std::streamsize>(Data.size()));
			File.close();
			if (!File) return false;
			return MoveFileExW(Temporary.c_str(), Path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
		});
		// 실제 전환은 다음 Tick 시작. 호출한 뒤의 코드도 이번 프레임에는 그대로 실행된다.
		Lua.set_function("OpenLevel", [](sol::this_environment ThisEnv, const FString& LevelName, sol::optional<FString> PlayerStartTag,
		                                sol::optional<FString> LoadingPrefix, sol::optional<int32> LoadingFrames)
		                 {
				UWorld* World = WorldFromEnv(ThisEnv, "OpenLevel");
				if (GEngine)
					if (FWorldContext* Context = GEngine->GetWorldContextFromWorld(World))
					{
						Context->TravelLoadingPrefix = LoadingPrefix.value_or("");
						Context->TravelLoadingFrames = LoadingFrames.value_or(0);
					}
				UGameplayStatics::OpenLevel(World, LevelName, FName(PlayerStartTag.value_or("")));
			});
		// 게임을 끝낸다. 독립 실행은 창 닫기와 같은 종료 경로를 타고, 에디터 Play 중에는 PIE만 끝낸다.
		Lua.set_function("QuitGame", []
		                 {
				if (GEngine)
					GEngine->RequestQuitGame();
				else
					RequestEngineExit("quit from script"); });
		Lua.set_function("SetGameValue", [](sol::this_environment ThisEnv, const FString& Key, double Value)
		                 {
			if (UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldFromEnv(ThisEnv, "SetGameValue")))
				GameInstance->SetValue(Key, Value); });
		Lua.set_function("GetGameValue", [](sol::this_environment ThisEnv, const FString& Key, sol::optional<double> Default)
		                 {
			const double Fallback = Default.value_or(0.0);
			UGameInstance* GameInstance = UGameplayStatics::GetGameInstance(WorldFromEnv(ThisEnv, "GetGameValue"));
			return GameInstance ? GameInstance->GetValue(Key, Fallback) : Fallback; });

		// 성능 진단용: 엔진 전체 UObject 수와 이 월드 레벨의 액터 수. 시간이 지나며 계속 늘면 엔진 쪽 누수다.
		// 세 번째 값: 엔진 사이클 스탯(CPU/GPU)의 최근 120프레임 평균 ms를 큰 순서로 6개 이어 붙인 문자열.
		Lua.set_function("GetEngineStats", [](sol::this_environment ThisEnv) -> std::tuple<int32, int32, std::string>
		                 {
			UWorld* World = WorldFromEnv(ThisEnv, "GetEngineStats");
			int32 Actors = 0;
			for (ULevel* Level : World->GetLevels())
				if (Level) Actors += static_cast<int32>(Level->GetActorNum());
			std::vector<std::pair<double, std::string>> Rows;
			for (const auto& Pair : FStatRegistry::GetAll())
				Rows.emplace_back(Pair.second.GetRecentAverageMs(), Pair.first);
			for (const auto& Pair : FStatRegistry::GetAllGPU())
				Rows.emplace_back(Pair.second.GetRecentAverageMs(), std::string("GPU:") + Pair.first);
			std::sort(Rows.begin(), Rows.end(), [](const auto& A, const auto& B) { return A.first > B.first; });
			std::string Top;
			char Buffer[96];
			for (size_t i = 0; i < Rows.size() && i < 6; ++i)
			{
				std::snprintf(Buffer, sizeof(Buffer), "%s%s=%.2f", Top.empty() ? "" : " ", Rows[i].second.c_str(), Rows[i].first);
				Top += Buffer;
			}
			return {GUObjectArray.Num(), Actors, Top}; });

		// Require(경로): 다른 Lua 파일을 불러와 그 파일이 return한 값(보통 테이블)을 돌려준다.
		// 스크립트끼리 데이터(프리셋 표 등)를 나눠 쓰는 용도다. 경로는 ScriptPath와 같은 방식(Content/...)이다.
		// 같은 파일은 한 번만 실행해서 값을 공유하고, 파일이 바뀌면(핫 리로드) 다시 읽는다.
		Lua.set_function("Require", [](sol::this_state State, const std::string& Path) -> sol::object
		                 {
			sol::state_view View(State);
			// nil을 sol::table로 바로 받으면 타입 오류(sol::error)가 나므로 optional로 받는다.
			sol::table Cache;
			if (sol::optional<sol::table> Existing = View["__ModuleCache"])
				Cache = *Existing;
			else
			{
				Cache = View.create_table();
				View["__ModuleCache"] = Cache;
			}

			const fs::path File = FLuaScriptManager::ToPath(Path);
			std::error_code Ec;
			const long long Stamp = static_cast<long long>(fs::last_write_time(File, Ec).time_since_epoch().count());
			if (Ec)
				throw sol::error("Require: cannot open " + Path);

			if (sol::optional<sol::table> Entry = Cache[Path])
				if (Entry->get<long long>("Stamp") == Stamp)
					return Entry->get<sol::object>("Value");

			std::ifstream Stream(File, std::ios::binary);
			if (!Stream)
				throw sol::error("Require: cannot read " + Path);
			const std::string Code((std::istreambuf_iterator<char>(Stream)), std::istreambuf_iterator<char>());

			// 모듈은 자기만의 환경에서 실행한다 (전역은 그대로 보인다).
			sol::environment Env(View, sol::create, View.globals());
			sol::protected_function_result Result = View.safe_script(Code, Env, sol::script_pass_on_error, "@" + Path);
			if (!Result.valid())
			{
				sol::error Err = Result;
				throw sol::error("Require: " + Path + " failed\n" + Err.what());
			}
			sol::object Value = Result.get<sol::object>();
			sol::table NewEntry = View.create_table();
			NewEntry["Stamp"] = Stamp;
			NewEntry["Value"] = Value;
			Cache[Path] = NewEntry;
			return Value; });
	}

	void RegisterWidget(sol::state& Lua)
	{
		Lua.new_usertype<FLuaWidgetRef>("Widget", sol::no_constructor, "IsValid", [](const FLuaWidgetRef& R)
		                                { return R.Get() != nullptr; }, "Name", sol::property([](const FLuaWidgetRef& R)
		                                                                                      { return DerefWidget<UWidget>(R).WidgetName; }),
		                                "Visible", sol::property([](const FLuaWidgetRef& R)
		                                                         { return DerefWidget<UWidget>(R).IsVisible(); }, [](const FLuaWidgetRef& R, bool b)
		                                                         { DerefWidget<UWidget>(R).Visibility = b ? 0 : 1; }),
		                                "Find", [](const FLuaWidgetRef& R, const std::string& Name) -> sol::optional<FLuaWidgetRef>
		                                {
				UWidget* Found = DerefWidget<UUserWidget>(R).FindWidget(Name);
				return Found ? sol::optional(FLuaWidgetRef::Make(Found)) : sol::nullopt; }, "AddToViewport", [](const FLuaWidgetRef& R, sol::optional<int> Z)
		                                { DerefWidget<UUserWidget>(R).AddToViewport(Z.value_or(0)); }, "RemoveFromViewport", [](const FLuaWidgetRef& R)
		                                { DerefWidget<UUserWidget>(R).RemoveFromViewport(); }, "Destroy", [](const FLuaWidgetRef& R)
		                                { DerefWidget<UUserWidget>(R).Destroy(); }, "SetText", [](const FLuaWidgetRef& R, const std::string& T)
		                                { DerefWidget<UTextBlock>(R).SetText(T); }, "BindClick", [](sol::this_environment Env, const FLuaWidgetRef& R, sol::protected_function Fn)
		                                {
				AActor* Owner = OwnerFromEnv(Env);
				if (!Owner) throw sol::error("BindClick needs an Actor script context.");
				UButton& Button = DerefWidget<UButton>(R);
				const FLuaActorRef OwnerRef = FLuaActorRef::Make(Owner);
				Button.OnClicked = [OwnerRef, Fn]
					{
						if (!OwnerRef.Get()) return;              // 액터가 이미 지워졌다
						sol::protected_function_result Result = Fn();
						if (!Result.valid())
						{
							sol::error Err = Result;
							KRS_LOG(Error, "[Lua] OnClicked: {}", Err.what());
						}
					};
				TrackClickBinding(Owner, R); });

		// 폰트 아틀라스에 글자가 모두 있는지 본다. 없는 글자는 화면에 빈칸으로 그려진다.
		Lua.set_function("FontHasGlyphs", [](const FString& FontPath, const FString& Text)
		                 {
			UFont* Font = UAssetManager::GetAssetByPath<UFont>(FontPath);
			if (!Font)
				return false;
			for (uint32 CodePoint : DecodeUTF8(Text))
			{
				if (!Font->GlyphMap.Find(CodePoint))
					return false;
			}
			return true; });
		Lua.set_function("CreateWidget", [](sol::this_environment Env, const std::string& Path) -> sol::optional<FLuaWidgetRef>
		                 {
				AActor* Owner = OwnerFromEnv(Env);
				UUserWidget* W = Owner ? ::CreateWidget(Owner->GetWorld(), Path) : nullptr;
				return W ? sol::optional(FLuaWidgetRef::Make(W)) : sol::nullopt; });

		// 진행 바(UProgressBar)를 0~1로 채운다.
		sol::usertype<FLuaWidgetRef> WidgetType = Lua["Widget"];
		// 부모 안 위치(Offsets의 X, Y)를 바꾼다. 디자인 해상도 기준 픽셀. 미니맵 점처럼 매 프레임 움직이는 표시에 쓴다.
		WidgetType["SetPosition"] = [](const FLuaWidgetRef& R, float X, float Y)
		{
			UWidget& W = DerefWidget<UWidget>(R);
			W.Offsets.X = X;
			W.Offsets.Y = Y;
		};
		WidgetType["SetOcclusionAnchor"] = [](const FLuaWidgetRef& R, sol::optional<FVector> Anchor)
		{
			UWidget& W = DerefWidget<UWidget>(R);
			if (Anchor && (!std::isfinite(Anchor->X) || !std::isfinite(Anchor->Y) || !std::isfinite(Anchor->Z)))
				throw sol::error("SetOcclusionAnchor needs a finite world position.");
			W.OcclusionAnchor = Anchor ? std::optional<FVector>(*Anchor) : std::nullopt;
		};
		WidgetType["SetSize"] = [](const FLuaWidgetRef& R, float Width, float Height)
		{
			if (!std::isfinite(Width) || !std::isfinite(Height) || Width <= 0.0f || Height <= 0.0f)
				throw sol::error("SetSize needs a positive finite width and height.");
			UWidget& W = DerefWidget<UWidget>(R);
			W.Offsets.Z = Width;
			W.Offsets.W = Height;
		};
		WidgetType["SetFontSize"] = [](const FLuaWidgetRef& R, float Size)
		{
			if (!std::isfinite(Size) || Size <= 0.0f)
				throw sol::error("SetFontSize needs a positive finite font size.");
			DerefWidget<UTextBlock>(R).FontSize = Size;
		};
		// 이미지(UImage)가 텍스처의 어느 영역을 그릴지 정한다. 값은 0~1. 아틀라스 프레임 재생에 쓴다.
		WidgetType["SetUV"] = [](const FLuaWidgetRef& R, float U0, float V0, float U1, float V1)
		{ DerefWidget<UImage>(R).UVRect = FVector4(U0, V0, U1, V1); };
		WidgetType["SetPercent"] = [](const FLuaWidgetRef& R, float Percent)
		{ DerefWidget<UProgressBar>(R).SetPercent(Percent); };
		// 글자(TextBlock)의 색, 진행 바의 채움 색, 이미지의 색조와 투명도를 바꾼다. 값은 0~1.
		// 버튼이 지금 마우스 아래 있는지. 사각형 틴트 대신 명패 같은 다른 위젯을 밝힐 때 쓴다.
		WidgetType["IsHovered"] = [](const FLuaWidgetRef& R)
		{ return DerefWidget<UButton>(R).IsHovered(); };
		WidgetType["SetColor"] = [](const FLuaWidgetRef& R, float Red, float Green, float Blue, sol::optional<float> Alpha)
		{
			UWidget* W = R.Get();
			const FLinearColor Color(Red, Green, Blue, Alpha.value_or(1.0f));
			if (auto* Text = Cast<UTextBlock>(W))
				Text->ColorAndOpacity = Color;
			else if (auto* Bar = Cast<UProgressBar>(W))
				Bar->SetFillColorAndOpacity(Color);
			else if (auto* Image = Cast<UImage>(W))
				Image->ColorAndOpacity = Color;
			else
				throw sol::error("SetColor works on a TextBlock, a ProgressBar or an Image.");
		};
	}

	void RegisterCoroutine(sol::state& Lua)
	{
		Lua.set_function("StartCoroutine",
		                 [](sol::this_environment ThisEnv, sol::function Fn)
		                 {
			                 UWorld* World = WorldFromEnv(ThisEnv, "StartCoroutine");
			                 World->GetCoroutineScheduler().Start(OwnerFromEnv(ThisEnv), Fn);
		                 });

		// C++ 함수가 반환값을 yield 값으로 남기고 멈춘다. 코루틴 밖에서 부르면 Lua 에러
		Lua.set_function("wait", sol::yielding(
		                             [](float Seconds)
		                             {
			                             return std::make_tuple("time", Seconds);
		                             }));
		Lua.set_function("wait_frame", sol::yielding(
		                                   []()
		                                   {
			                                   return;
		                                   }));
		Lua.set_function("wait_until", sol::yielding(
		                                   [](sol::function Cond)
		                                   {
			                                   return std::make_tuple("until", Cond);
		                                   }));
		Lua.set_function("wait_until_move_done", sol::yielding(
		                                             []()
		                                             {
			                                             return "move";
		                                             }));

		Lua.set_function("move_to",
		                 [](sol::this_environment ThisEnv, const FVector& Target, float Speed)
		                 {
			                 UWorld* World = WorldFromEnv(ThisEnv, "move_to");
			                 World->GetCoroutineScheduler().MoveTo(OwnerFromEnv(ThisEnv), Target, Speed);
		                 });
	}
}

namespace FLuaBindings
{
	void Register(sol::state& Lua)
	{
		using namespace LuaBindingsDetail;
		// TODO(B): wait, wait_until, wait_until_move_done, StartCoroutine
		RegisterMath(Lua);
		RegisterActor(Lua);
		RegisterComponent(Lua);
		RegisterInput(Lua);
		RegisterCoroutine(Lua);
		RegisterWidget(Lua);
		RegisterGameplay(Lua);
		RegisterAudio(Lua);
		RegisterCameraAction(Lua);
		RegisterAnimation(Lua);
		RegisterSpriteAnimation(Lua);
		RegisterPhysics(Lua);
		RegisterVehicle(Lua);
	}

	void FlushPendingDestroy(UWorld* World)
	{
		TArray<FLuaActorRef> ToDestroy = std::move(PendingDestroies);
		PendingDestroies = TArray<FLuaActorRef>();

		for (const FLuaActorRef& Ref : ToDestroy)
		{
			if (Ref.World != World)
			{
				continue;
			}
			if (AActor* Actor = Ref.Get()) // 살아 있는 액터만 Destroy
			{
				Actor->Destroy();
			}
		}
	}

	void ReleaseCallbacks(AActor* Owner)
	{
		for (int32 i = ClickBindings.Num() - 1; i >= 0; --i)
		{
			if (ClickBindings[i].Owner != Owner)
				continue;
			if (UButton* B = Cast<UButton>(ClickBindings[i].Button.Get()))
				B->OnClicked = nullptr;
			ClickBindings.RemoveAt(i);
		}

		LuaBindingsDetail::ReleaseAnimGraphBindings(Owner);
		LuaBindingsDetail::ReleasePhysicsBindings(Owner);
	}
}
