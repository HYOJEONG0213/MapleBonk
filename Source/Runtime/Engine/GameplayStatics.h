#pragma once

#include "Core/EngineString.h"
#include "Core/NameTypes.h"

class UWorld;
class UGameInstance;
class USoundBase;
struct FSoundAttenuationSettings;

struct UGameplayStatics
{
	static void PlaySound2D(const UWorld* World, USoundBase* Sound, float VolumeMultiplier = 1.0f,
	                        float PitchMultiplier = 1.0f, float StartTime = 0.0f, bool bIsUISound = true);

	static void PlaySoundAtLocation(const UWorld* World, USoundBase* Sound, FVector Location,
	                                float VolumeMultiplier = 1.0f, float PitchMultiplier = 1.0f, float StartTime = 0.0f,
	                                const FSoundAttenuationSettings* AttenuationSettings = nullptr);

	// 반복 재생. 0 = 실패. 게임이 멈춘 동안에도 들리므로 BGM과 환경음에 쓴다.
	// 핸들은 UAudioComponent의 ID 공간과 겹치지 않는 별도 구간에서 발급한다.
	// bPersistent면 레벨 전환으로 월드가 바뀌어도 끊기지 않고, 게임 세션이 끝날 때 정리된다.
	static uint64 PlaySoundLooping2D(const UWorld* World, USoundBase* Sound, float VolumeMultiplier = 1.0f,
	                                 float PitchMultiplier = 1.0f, bool bPersistent = false);
	static void StopSoundByHandle(uint64 Handle);
	static void SetSoundVolumeByHandle(uint64 Handle, float VolumeMultiplier);
	static bool IsSoundPlaying(uint64 Handle);
	// 장치 전체 볼륨. 카테고리 볼륨은 호출자가 곱해서 넘긴다.
	static void SetMasterVolume(float Volume);

	static void OpenLevel(UWorld* World, const FString& LevelName, FName PlayerStartTag = FName());
	static UGameInstance* GetGameInstance(const UWorld* World);
	static FString ResolveLevelPath(const FString& LevelName);
};