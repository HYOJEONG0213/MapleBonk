#pragma once

#include "PrimitiveComponent.h"
#include "BillboardComponent.h"
#include "Engine/BlobShadowRender.h"
#include "SpriteBatchComponent.generated.h"

struct FSpriteAnimationSheet;
struct FSpriteAnimationClip;
class UStaticMesh;

// Many sprite.json sprites in one component, so a horde needs one actor instead of one per monster.
// Each slot plays its own clip at its own position. Slots draw as billboards in the
// BillboardOpaque pass: they write depth (alpha clip), sort against foliage billboards, and
// slots that share an atlas texture are merged into one instanced draw by the mesh pass.
// Slot positions are sprite pivots (feet) in world space. Sprites stay upright on world Z,
// matching cylindrical foliage billboards so their upper pixels keep the same ground position.
UCLASS()
class USpriteBatchComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	USpriteBatchComponent();

	virtual void TickComponent(float DeltaTime) override;
	virtual FBox CalcLocalBounds() const override;
	virtual void SubmitToRenderQueue(FRenderQueue& RenderQueue, const FViewContext& ViewContext) override;

	// Starts the clip on the slot from its first frame, even if it is already playing.
	// PixelScale is cm per pixel. Slots are 0-based and the array grows to fit.
	bool Play(int32 Slot, const FString& SheetPath, const FString& ClipName, float PixelScale);
	// Hides the slot until its next Play.
	void Stop(int32 Slot);
	// The slot's one-shot clip reached its end (it keeps showing the last frame), or nothing plays.
	bool HasCompleted(int32 Slot) const;
	bool IsPlaying(int32 Slot) const;
	void SetPosition(int32 Slot, const FVector& Pivot);
	// World XY direction the sprite looks toward. Zero keeps the current facing.
	void SetFacing(int32 Slot, float X, float Y);
	// Multiplies the slot's color. Alpha below 0.5 hides it (the pass alpha-clips). Stop resets it to white.
	void SetTint(int32 Slot, const FVector4& Tint);
	// Blends the slot's color toward pure white (0 = unchanged, 1 = pure white). Stop resets it to 0.
	void SetFlash(int32 Slot, float Amount);
	// Applies squash-and-stretch anchored at the slot pivot (>0 widens/flattens, <0 narrows/stretches). Stop resets to 0.
	void SetSquash(int32 Slot, float Amount);
	void SetPlayerOccluder(bool bEnabled) { bOccludesPlayer = bEnabled; }
	void ConfigureRenderLOD(bool bCullOutsideView, float AnimationDistance, float AnimationInterval);
	void SetAnimationLODOrigin(const FVector& Origin) { AnimationLODOrigin = Origin; }
	void SetFullDetail(int32 Slot);
	int32 GetSlotCount() const { return Slots.Num(); }
	int32 GetLastSubmittedSprites() const { return LastSubmittedSprites; }
	int32 GetLastAnimationSamples() const { return LastAnimationSamples; }

	static constexpr int32 MaxSlots = 1 << 16;

	// Round shadows under every playing slot, drawn as one instanced translucent quad batch.
	UPROPERTY(EditAnywhere)
	bool bCastBlobShadows = true;

	// Shadow radius as a fraction of the sprite's drawn width.
	UPROPERTY(EditAnywhere, meta = (ClampMin = "0"))
	float BlobShadowScale = 0.35f;

	UPROPERTY(EditAnywhere, meta = (ClampMin = "0"))
	float BlobShadowOpacity = 0.35f;

private:
	struct FSlot
	{
		const FSpriteAnimationSheet* Sheet = nullptr;
		const FSpriteAnimationClip* Clip = nullptr; // null: hidden
		UMaterial* Material = nullptr;
		FVector Pivot = FVector::ZeroVector;
		FVector4 Tint = FVector4(1, 1, 1, 1);
		float Flash = 0.0f;
		float Squash = 0.0f;
		float PixelScale = 1.0f;
		float Elapsed = 0.0f;
		float ClipDuration = 0.0f;
		float AnimationSampleAge = 0.0f;
		float PivotBoundsRadius = 0.0f;
		int32 AtlasFrame = 0;
		float FacingX = 0.0f;
		float FacingY = 0.0f;
		bool bCompleted = true;
		bool bFullDetail = false;
		bool bMirrored = false; // kept while the facing is perpendicular to the screen
	};

	const FSlot* FindSlot(int32 Slot) const;
	FSlot* FindSlot(int32 Slot);

	bool bOccludesPlayer = false;
	bool bCullOutsideView = false;
	float AnimationDistanceSquared = 0.0f;
	float AnimationInterval = 0.0f;
	FVector AnimationLODOrigin = FVector::ZeroVector;
	int32 LastSubmittedSprites = 0;
	int32 LastAnimationSamples = 0;
	TArray<FSlot> Slots;
	UStaticMesh* QuadMesh = nullptr;
	// Material constants per view. Packets point into these until the view's passes have built
	// their batches, so each view keeps its own array.
	TMap<int32, TArray<FBillboardConstants>> ViewParams;
	TArray<FBlobShadow> ShadowScratch;
	FBlobShadowBatch ShadowBatch;
};
