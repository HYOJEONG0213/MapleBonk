#pragma once

#include "PrimitiveComponent.h"
#include "Engine/BlobShadowRender.h"
#include "BlobShadowComponent.generated.h"

// One round shadow on the ground under a single character, e.g. the player.
// The ground point is set in world space each frame (the owner may be in the air),
// so the shadow stays on the ground while the character jumps.
UCLASS()
class UBlobShadowComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	virtual FBox CalcLocalBounds() const override;
	virtual void SubmitToRenderQueue(FRenderQueue& RenderQueue, const FViewContext& ViewContext) override;

	void SetGroundPoint(const FVector& Point) { GroundPoint = Point; bHasGroundPoint = true; }

	UPROPERTY(EditAnywhere, meta = (ClampMin = "0"))
	float Radius = 40.0f; // cm

	UPROPERTY(EditAnywhere, meta = (ClampMin = "0"))
	float Opacity = 0.35f;

private:
	FVector GroundPoint = FVector::ZeroVector;
	bool bHasGroundPoint = false;
	TArray<FBlobShadow> ShadowScratch;
	FBlobShadowBatch ShadowBatch;
};
