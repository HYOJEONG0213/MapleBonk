#include "EnginePCH.h"
#include "UI/Button.h"

#include "Asset/AssetManager.h"
#include "Audio/SoundWave.h"
#include "Engine/GameplayStatics.h"

namespace FUISound
{
	static FString GHoverSoundPath;
	static FString GClickSoundPath;
	static float GHoverVolume = 1.0f;
	static float GClickVolume = 1.0f;

	void SetHoverSound(const FString& Path, float Volume)
	{
		GHoverSoundPath = Path;
		GHoverVolume = Volume;
	}

	void SetClickSound(const FString& Path, float Volume)
	{
		GClickSoundPath = Path;
		GClickVolume = Volume;
	}

	static void Play(const FString& Path, float Volume)
	{
		if (Path.empty() || Volume <= 0.0f)
			return;
		// 에셋 매니저가 결과를 캐시하므로 매 호버마다 파일을 다시 읽지 않는다.
		if (USoundWave* Sound = UAssetManager::Get().LoadSound(Path))
			UGameplayStatics::PlaySound2D(nullptr, Sound, Volume);
	}

	void PlayHover() { Play(GHoverSoundPath, GHoverVolume); }
	void PlayClick() { Play(GClickSoundPath, GClickVolume); }
}

void UButton::OnMouseEnter()
{
	bHovered = true;
	FUISound::PlayHover();
}

void UButton::OnMouseButtonUp(bool bInside)
{
	bPressed = false;
	if (!bInside)
		return;
	FUISound::PlayClick();
	// 콜백이 레벨을 바꾸거나 위젯을 지울 수 있으므로 소리를 먼저 낸다.
	if (OnClicked)
		OnClicked();
}

void UButton::ResolveShapeTexture()
{
	// UI 텍스처는 밉맵이 필요 없다.
	ShapeTexture = ShapeTexturePath.empty() ? nullptr : UAssetManager::Get().LoadTexture(ShapeTexturePath, false);
}

void UButton::PostEditChangeProperty(const FProperty& Property)
{
	if (Property.Name == "ShapeTexturePath")
		ResolveShapeTexture();
}

bool UButton::HasCustomHitQuad() const
{
	return !(HitQuadTop.X == 0.0f && HitQuadTop.Y == 0.0f && HitQuadTop.Z == 1.0f && HitQuadTop.W == 0.0f &&
	         HitQuadBottom.X == 1.0f && HitQuadBottom.Y == 1.0f && HitQuadBottom.Z == 0.0f && HitQuadBottom.W == 1.0f);
}

void UButton::GetHitCorners(FVector2 (&P)[4]) const
{
	const FUIRect& R = CachedRect;
	P[0] = FVector2(R.X + R.W * HitQuadTop.X, R.Y + R.H * HitQuadTop.Y);
	P[1] = FVector2(R.X + R.W * HitQuadTop.Z, R.Y + R.H * HitQuadTop.W);
	P[2] = FVector2(R.X + R.W * HitQuadBottom.X, R.Y + R.H * HitQuadBottom.Y);
	P[3] = FVector2(R.X + R.W * HitQuadBottom.Z, R.Y + R.H * HitQuadBottom.W);
}

UWidget* UButton::HitTest(float X, float Y)
{
	// 라벨이 클릭을 가져가지 않도록 패널의 히트 테스트 대신 자기 영역만 본다.
	if (!UWidget::HitTest(X, Y))
		return nullptr;
	if (!HasCustomHitQuad())
		return this;

	// 볼록 사각형: 모든 변에 대해 점이 같은 쪽에 있어야 안이다.
	FVector2 P[4];
	GetHitCorners(P);
	bool bPositive = false, bNegative = false;
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector2& A = P[i];
		const FVector2& B = P[(i + 1) % 4];
		const float Cross = (B.X - A.X) * (Y - A.Y) - (B.Y - A.Y) * (X - A.X);
		bPositive |= Cross > 0.0f;
		bNegative |= Cross < 0.0f;
	}
	return (bPositive && bNegative) ? nullptr : this;
}

void UButton::Paint(FUIDrawList& DrawList, float ParentOpacity) const
{
	if (!IsVisible())
		return;
	FLinearColor Color = bPressed ? PressedColor : (bHovered ? HoveredColor : NormalColor);
	Color.A *= ParentOpacity * RenderOpacity;
	if (ShapeTexture)
	{
		// 투명한 상태 색은 그릴 필요가 없다. 모양 텍스처는 흰색이라 색이 그대로 묻는다.
		if (Color.A > 0.0f)
			DrawList.AddImage(CachedRect, ShapeTexture, Color, FVector2(0.0f, 0.0f), FVector2(1.0f, 1.0f));
	}
	else if (HasCustomHitQuad())
	{
		FVector2 P[4];
		GetHitCorners(P);
		DrawList.AddSolidQuad(P, Color);
	}
	else
	{
		DrawList.AddRect(CachedRect, Color);
	}
	Super::Paint(DrawList, ParentOpacity); // 라벨
}
