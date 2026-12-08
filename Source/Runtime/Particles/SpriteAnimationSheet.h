#pragma once

#include "Core/Types.h"
#include "Containers/Containers.h"

class UParticleSystem;
class UTexture2D;

// 아틀라스 한 칸(프레임)의 재생 정보.
struct FSpriteAnimationFrame
{
	int32 FrameIndex = 0; // 아틀라스 전체에서의 선형 인덱스 (Row * Cols + Col)
	float Duration = 0.1f; // 초
};

// A named animation clip; names and state transitions are defined by content.
struct FSpriteAnimationClip
{
	FString Name;
	bool bLoop = true;
	TArray<FSpriteAnimationFrame> Frames;

	float TotalDuration() const
	{
		float Sum = 0.0f;
		for (const FSpriteAnimationFrame& F : Frames)
			Sum += F.Duration;
		return Sum;
	}
};

// sprite.json 하나를 담는다. 같은 경로는 한 번만 읽고 공유한다.
struct FSpriteAnimationSheet
{
	FString Path;
	UTexture2D* Texture = nullptr;
	int32 CellWidth = 1;
	int32 CellHeight = 1;
	int32 Cols = 1;
	int32 Rows = 1;
	// Pixel-space pivot inside a cell, measured from the top-left.
	int32 PivotX = 0;
	int32 PivotY = 0;
	// 선택적인 로컬 픽셀 경계. Y는 아래가 +.
	int32 BoundsLeft = 0;
	int32 BoundsTop = 0;
	int32 BoundsRight = 0;
	int32 BoundsBottom = 0;

	TMap<FString, FSpriteAnimationClip> Clips;

	const FSpriteAnimationClip* FindClip(const FString& Name) const { return Clips.Find(Name); }
};

// 스프라이트 시트를 파티클 SubUV 플립북으로 바꾼다.
// 클립 하나 = 파티클 시스템 하나(에미터 1개, 파티클 1개)이고, SubUV 모듈이 프레임을 넘긴다.
namespace SpriteAnimation
{
	// Project-relative or absolute sprite sheet path. Returns nullptr on failure.
	const FSpriteAnimationSheet* LoadSheet(const FString& JsonPath);

	// 시트, 클립, 픽셀 배율과 마지막 프레임 유지·가산 블렌드 설정이 같은 파티클 시스템을 캐시에서 공유한다.
	UParticleSystem* GetFlipbook(const FSpriteAnimationSheet& Sheet, const FString& ClipName, float PixelScale, bool bHoldLastFrame = false, bool bAdditive = false);
}
