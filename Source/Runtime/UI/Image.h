#pragma once

#include "UI/Widget.h"
#include "Image.generated.h"

class UTexture2D;

// 텍스처가 없으면 단색 판으로 그린다 (점수판 배경에 사용).
UCLASS()
class UImage : public UWidget
{
	GENERATED_BODY()

public:
	virtual void Paint(FUIDrawList& DrawList, float ParentOpacity) const override;
	virtual void PostEditChangeProperty(const FProperty& Property) override;
	virtual void OnLoaded() override { ResolveTexture(); }

	UPROPERTY(EditAnywhere)
	FString TexturePath;
	UPROPERTY(EditAnywhere)
	FLinearColor ColorAndOpacity = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
	// 텍스처에서 그릴 영역(0~1): UMin, VMin, UMax, VMax. 스프라이트 아틀라스의 한 칸만 그릴 때 쓴다.
	UPROPERTY(EditAnywhere)
	FVector4 UVRect = FVector4(0.0f, 0.0f, 1.0f, 1.0f);

private:
	void ResolveTexture();

	UTexture2D* Texture = nullptr;
};
