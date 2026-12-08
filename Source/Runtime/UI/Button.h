#pragma once

#include "UI/PanelWidget.h"

#include <functional>
#include "Button.generated.h"

class UTexture2D;

// 버튼 공통 피드백 사운드. 스크립트가 경로를 넣기 전에는 비어 있고 아무 소리도 나지 않는다.
// 버튼마다 바인딩을 다시 걸지 않아도 되도록 한 군데에 모아 둔다. Lua: SetUIHoverSound / SetUIClickSound.
namespace FUISound
{
	void SetHoverSound(const FString& Path, float Volume = 1.0f);
	void SetClickSound(const FString& Path, float Volume = 1.0f);
	void PlayHover();
	void PlayClick();
}

// 자식(보통 UTextBlock 라벨)을 가지는 버튼. 버튼 전체가 하나의 클릭 대상이다.
UCLASS()
class UButton : public UPanelWidget
{
	GENERATED_BODY()

public:
	std::function<void()> OnClicked;

	virtual void Paint(FUIDrawList& DrawList, float ParentOpacity) const override;
	virtual void OnLoaded() override { ResolveShapeTexture(); }
	virtual void PostEditChangeProperty(const FProperty& Property) override;
	// 라벨이 클릭을 가져가지 않도록 패널의 히트 테스트 대신 자기 영역만 본다.
	// HitQuad가 기본값이 아니면 그 사각형 안만 클릭·호버로 받는다.
	virtual UWidget* HitTest(float X, float Y) override;

	bool IsHovered() const { return bHovered; }

	virtual void OnMouseEnter() override;
	virtual void OnMouseLeave() override { bHovered = false; }
	virtual bool OnMouseButtonDown() override
	{
		bPressed = true;
		return true;
	}
	virtual void OnMouseButtonUp(bool bInside) override;

	UPROPERTY(EditAnywhere)
	FLinearColor NormalColor = FLinearColor(0.12f, 0.15f, 0.20f, 0.90f);
	UPROPERTY(EditAnywhere)
	FLinearColor HoveredColor = FLinearColor(0.20f, 0.25f, 0.32f, 0.95f);
	UPROPERTY(EditAnywhere)
	FLinearColor PressedColor = FLinearColor(0.85f, 0.55f, 0.10f, 1.00f);

	// 버튼 영역 안 비율(0~1)로 적은 네 꼭짓점. 기울어진 간판처럼 사각형이 아닌 버튼에 쓴다.
	// HitQuadTop: 왼위 X, 왼위 Y, 오른위 X, 오른위 Y / HitQuadBottom: 오른아래 X, 오른아래 Y, 왼아래 X, 왼아래 Y
	UPROPERTY(EditAnywhere)
	FVector4 HitQuadTop = FVector4(0.0f, 0.0f, 1.0f, 0.0f);
	UPROPERTY(EditAnywhere)
	FVector4 HitQuadBottom = FVector4(1.0f, 1.0f, 0.0f, 1.0f);

	// 상태 색을 이 텍스처의 알파 모양대로 칠한다. 배경 그림에 그려진 구름·간판 모양 버튼처럼
	// 사각형이나 HitQuad로는 테두리를 따라갈 수 없을 때 쓴다. 텍스처는 버튼 영역에 늘려 그린다.
	UPROPERTY(EditAnywhere)
	FString ShapeTexturePath;

private:
	void ResolveShapeTexture();
	void GetHitCorners(FVector2 (&P)[4]) const;
	bool HasCustomHitQuad() const;

	UTexture2D* ShapeTexture = nullptr;
	bool bHovered = false;
	bool bPressed = false;
};
