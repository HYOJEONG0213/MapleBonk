#include "EnginePCH.h"
#include "BlobShadowComponent.h"

FBox UBlobShadowComponent::CalcLocalBounds() const
{
	// The ground point is in world space and is not tied to the component transform.
	// Same never-culled extent as USpriteBatchComponent.
	constexpr float Extent = 10000000.0f;
	return FBox{FVector(-Extent, -Extent, -Extent), FVector(Extent, Extent, Extent)};
}

void UBlobShadowComponent::SubmitToRenderQueue(FRenderQueue& RenderQueue, const FViewContext& ViewContext)
{
	if (!bHasGroundPoint || Radius <= 0.0f || Opacity <= 0.0f)
		return;
	ShadowScratch.SetNum(0, false);
	FBlobShadow& Shadow = ShadowScratch.AddDefaulted_GetRef();
	Shadow.Center = GroundPoint;
	Shadow.Radius = Radius;
	Shadow.Opacity = Opacity;
	ShadowBatch.Submit(RenderQueue, ShadowScratch);
}
