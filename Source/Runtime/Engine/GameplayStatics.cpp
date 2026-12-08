#include "EnginePCH.h"
#include "GameplayStatics.h"
#include "Core/Misc/Paths.h"

#include "Audio/AudioDevice.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"

FString UGameplayStatics::ResolveLevelPath(const FString& LevelName)
{
	// 경로가 들어 있으면 그대로 쓴다.
	if (LevelName.find('/') != FString::npos || LevelName.find('\\') != FString::npos)
		return LevelName;
	constexpr const char* Ext = ".scene";
	const bool bHasExt = LevelName.size() >= 6 && LevelName.compare(LevelName.size() - 6, 6, Ext) == 0;
	return FPaths::ToUtf8(FPaths::ProjectScenesDir() / (LevelName + (bHasExt ? "" : Ext)));
}

void UGameplayStatics::OpenLevel(UWorld* World, const FString& LevelName, FName PlayerStartTag)
{
	if (!GEngine || !World || LevelName.empty())
		return;

	FURL URL;
	URL.Map = ResolveLevelPath(LevelName);
	URL.Portal = PlayerStartTag;
	GEngine->SetClientTravel(World, URL);
}

UGameInstance* UGameplayStatics::GetGameInstance(const UWorld* World)
{
	FWorldContext* Context = GEngine ? GEngine->GetWorldContextFromWorld(World) : nullptr;
	return Context ? Context->OwningGameInstance : nullptr;
}

// 스크립트가 들고 있는 반복 사운드 핸들. UAudioComponent는 1부터 올라가므로 겹치지 않는 구간에서 발급하고,
// Lua 숫자(double)가 정확히 담을 수 있는 크기로 둔다.
static uint64 GNextScriptSoundHandle = (static_cast<uint64>(1) << 40);

uint64 UGameplayStatics::PlaySoundLooping2D(const UWorld* World, USoundBase* Sound, float VolumeMultiplier,
                                            float PitchMultiplier, bool bPersistent)
{
	FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
	if (!AudioDevice || !Sound)
		return 0;

	FActiveSound NewActiveSound;
	NewActiveSound.AudioComponentID = GNextScriptSoundHandle++;
	NewActiveSound.Sound = Sound;
	// 세션을 넘어 이어지는 사운드는 특정 월드에 묶지 않는다.
	NewActiveSound.World = bPersistent ? nullptr : const_cast<UWorld*>(World);
	NewActiveSound.VolumeMultiplier = VolumeMultiplier;
	NewActiveSound.PitchMultiplier = PitchMultiplier;
	NewActiveSound.bLooping = true;
	NewActiveSound.bPersistent = bPersistent;
	// 일시정지 메뉴가 떠 있어도 음악은 이어진다.
	NewActiveSound.bIsUISound = true;
	AudioDevice->AddNewActiveSound(NewActiveSound);
	// 디코딩 실패처럼 소스가 만들어지지 않은 경우를 호출자가 구분할 수 있게 한다.
	if (!AudioDevice->FindActiveSound(NewActiveSound.AudioComponentID))
		return 0;
	return NewActiveSound.AudioComponentID;
}

void UGameplayStatics::StopSoundByHandle(uint64 Handle)
{
	FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
	if (!AudioDevice || Handle == 0)
		return;
	AudioDevice->StopActiveSound(Handle);
}

void UGameplayStatics::SetSoundVolumeByHandle(uint64 Handle, float VolumeMultiplier)
{
	FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
	if (!AudioDevice || Handle == 0)
		return;
	if (FActiveSound* ActiveSound = AudioDevice->FindActiveSound(Handle))
		ActiveSound->VolumeMultiplier = VolumeMultiplier;
}

bool UGameplayStatics::IsSoundPlaying(uint64 Handle)
{
	FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
	if (!AudioDevice || Handle == 0)
		return false;
	return AudioDevice->FindActiveSound(Handle) != nullptr;
}

void UGameplayStatics::SetMasterVolume(float Volume)
{
	if (FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr)
		AudioDevice->SetTransientPrimaryVolume(Volume);
}

void UGameplayStatics::PlaySound2D(const UWorld* World, USoundBase* Sound, float VolumeMultiplier,
                                   float PitchMultiplier, float StartTime, bool bIsUISound)
{
	FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
	if (!AudioDevice || !Sound)
		return;

	FActiveSound NewActiveSound;
	NewActiveSound.Sound = Sound;
	NewActiveSound.World = const_cast<UWorld*>(World);
	NewActiveSound.VolumeMultiplier = VolumeMultiplier;
	NewActiveSound.PitchMultiplier = PitchMultiplier;
	NewActiveSound.RequestedStartTime = StartTime;
	NewActiveSound.bIsUISound = bIsUISound;
	AudioDevice->AddNewActiveSound(NewActiveSound);
}

void UGameplayStatics::PlaySoundAtLocation(const UWorld* World, USoundBase* Sound, FVector Location,
                                           float VolumeMultiplier, float PitchMultiplier, float StartTime, const FSoundAttenuationSettings* AttenuationSettings)
{
	FAudioDevice* AudioDevice = GEngine ? GEngine->GetMainAudioDevice() : nullptr;
	if (!AudioDevice || !Sound)
		return;

	FActiveSound NewActiveSound;
	NewActiveSound.Sound = Sound;
	NewActiveSound.World = const_cast<UWorld*>(World);
	NewActiveSound.Location = Location;
	NewActiveSound.VolumeMultiplier = VolumeMultiplier;
	NewActiveSound.PitchMultiplier = PitchMultiplier;
	NewActiveSound.RequestedStartTime = StartTime;
	NewActiveSound.bHasAttenuationSettings = true;
	if (AttenuationSettings)
		NewActiveSound.AttenuationSettings = *AttenuationSettings;
	AudioDevice->AddNewActiveSound(NewActiveSound);
}