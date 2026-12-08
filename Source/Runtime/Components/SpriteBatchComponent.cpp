#include "EnginePCH.h"
#include "SpriteBatchComponent.h"

#include <cmath>

#include "Asset/AssetManager.h"
#include "Core/Stats/LightweightStats.h"
#include "Engine/World.h"
#include "Math/Frustum.h"
#include "Particles/SpriteAnimationSheet.h"
#include "Render/Material.h"
#include "Render/RenderPacket.h"

DECLARE_CYCLE_STAT("Sprite Batch Submit", STAT_SpriteBatchSubmit);

namespace
{
	constexpr float CameraLean = 0.60f;

	// One billboard material per atlas texture. Slots of one monster type share it, so the mesh
	// pass merges them into one instanced draw (its batch key is texture + sampler).
	UMaterial* SpriteMaterialFor(UTexture2D* Texture)
	{
		static TMap<UTexture2D*, UMaterial*> Cache;
		if (UMaterial** Cached = Cache.Find(Texture))
			return *Cached;
		UMaterial* Base = UAssetManager::GetAssetByPath<UMaterial>("BillboardMaterial");
		UMaterial* Instance = Base ? UMaterial::CreateInstance(Base) : nullptr;
		if (!Instance)
			return nullptr;
		Instance->SetTexture(0, Texture);
		Instance->SamplerState = ESamplerState::PointClamp; // keep pixel art crisp
		Cache.Add(Texture, Instance);
		return Instance;
	}

	int32 CurrentAtlasFrame(const FSpriteAnimationClip& Clip, float Elapsed)
	{
		float End = 0.0f;
		for (const FSpriteAnimationFrame& Frame : Clip.Frames)
		{
			End += Frame.Duration;
			if (Elapsed < End)
				return Frame.FrameIndex;
		}
		return Clip.Frames[Clip.Frames.Num() - 1].FrameIndex;
	}

	bool IsSpriteInView(const FVector& Pivot, float Radius, const FFrustumPlanes& Frustum)
	{
		for (const FPlane& Plane : Frustum.Planes)
			if (Plane.Normal.Dot(Pivot) + Plane.Distance < -Radius)
				return false;
		return true;
	}
}

USpriteBatchComponent::USpriteBatchComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	QuadMesh = UAssetManager::GetAssetByPath<UStaticMesh>("BillboardQuad");
}

const USpriteBatchComponent::FSlot* USpriteBatchComponent::FindSlot(int32 Slot) const
{
	return Slot >= 0 && Slot < Slots.Num() ? &Slots[Slot] : nullptr;
}

USpriteBatchComponent::FSlot* USpriteBatchComponent::FindSlot(int32 Slot)
{
	return Slot >= 0 && Slot < Slots.Num() ? &Slots[Slot] : nullptr;
}

bool USpriteBatchComponent::Play(int32 Slot, const FString& SheetPath, const FString& ClipName, float PixelScale)
{
	if (Slot < 0 || Slot >= MaxSlots || !std::isfinite(PixelScale) || PixelScale <= 0.0f)
		return false;
	const FSpriteAnimationSheet* Sheet = SpriteAnimation::LoadSheet(SheetPath);
	const FSpriteAnimationClip* Clip = Sheet ? Sheet->FindClip(ClipName) : nullptr;
	if (!Clip || Clip->Frames.Num() == 0)
		return false;
	UMaterial* Material = SpriteMaterialFor(Sheet->Texture);
	if (!Material)
		return false;
	if (Slot >= Slots.Num())
		Slots.SetNum(Slot + 1);
	FSlot& Target = Slots[Slot];
	Target.Sheet = Sheet;
	Target.Clip = Clip;
	Target.Material = Material;
	Target.PixelScale = PixelScale;
	Target.Elapsed = 0.0f;
	Target.ClipDuration = Clip->TotalDuration();
	Target.AnimationSampleAge = 0.0f;
	Target.AtlasFrame = Clip->Frames[0].FrameIndex;
	// Enclose the whole cell around its foot pivot for any facing or camera lean.
	const float Across = static_cast<float>(std::max(std::abs(Sheet->PivotX), std::abs(Sheet->CellWidth - Sheet->PivotX)));
	const float Up = static_cast<float>(std::max(std::abs(Sheet->PivotY), std::abs(Sheet->CellHeight - Sheet->PivotY)));
	Target.PivotBoundsRadius = std::hypot(Across, Up) * PixelScale;
	Target.bCompleted = false;
	return true;
}

void USpriteBatchComponent::Stop(int32 Slot)
{
	if (FSlot* Target = FindSlot(Slot))
	{
		Target->Clip = nullptr;
		Target->bCompleted = true;
		Target->bFullDetail = false;
		Target->Tint = FVector4(1, 1, 1, 1);
		Target->Flash = 0.0f;
		Target->Squash = 0.0f;
	}
}

void USpriteBatchComponent::SetTint(int32 Slot, const FVector4& Tint)
{
	if (FSlot* Target = FindSlot(Slot))
		Target->Tint = Tint;
}

void USpriteBatchComponent::SetFlash(int32 Slot, float Amount)
{
	if (FSlot* Target = FindSlot(Slot))
		Target->Flash = std::clamp(Amount, 0.0f, 1.0f);
}

void USpriteBatchComponent::SetSquash(int32 Slot, float Amount)
{
	if (FSlot* Target = FindSlot(Slot))
		Target->Squash = std::clamp(Amount, -1.0f, 2.0f);
}

bool USpriteBatchComponent::HasCompleted(int32 Slot) const
{
	const FSlot* Target = FindSlot(Slot);
	return !Target || Target->bCompleted;
}

bool USpriteBatchComponent::IsPlaying(int32 Slot) const
{
	const FSlot* Target = FindSlot(Slot);
	return Target && Target->Clip;
}

void USpriteBatchComponent::SetPosition(int32 Slot, const FVector& Pivot)
{
	if (FSlot* Target = FindSlot(Slot))
		Target->Pivot = Pivot;
}

void USpriteBatchComponent::SetFacing(int32 Slot, float X, float Y)
{
	FSlot* Target = FindSlot(Slot);
	if (!Target || !std::isfinite(X) || !std::isfinite(Y) || X * X + Y * Y < 1e-6f)
		return;
	Target->FacingX = X;
	Target->FacingY = Y;
}

void USpriteBatchComponent::ConfigureRenderLOD(bool bCull, float Distance, float Interval)
{
	bCullOutsideView = bCull;
	AnimationDistanceSquared = Distance * Distance;
	AnimationInterval = Interval;
}

void USpriteBatchComponent::SetFullDetail(int32 Slot)
{
	if (FSlot* Target = FindSlot(Slot))
		Target->bFullDetail = true;
}

void USpriteBatchComponent::TickComponent(float DeltaTime)
{
	Super::TickComponent(DeltaTime);
	const UWorld* World = GetWorld();
	if (DeltaTime <= 0.0f || (World && World->IsSpriteAnimationPaused()))
		return;
	for (FSlot& Slot : Slots)
	{
		if (!Slot.Clip || Slot.bCompleted)
			continue;
		Slot.Elapsed += DeltaTime;
		if (Slot.Elapsed >= Slot.ClipDuration)
		{
			if (Slot.Clip->bLoop)
				Slot.Elapsed = std::fmod(Slot.Elapsed, Slot.ClipDuration);
			else
			{
				Slot.Elapsed = Slot.ClipDuration;
				Slot.bCompleted = true;
			}
		}
		if (AnimationInterval > 0.0f)
			Slot.AnimationSampleAge += DeltaTime;
	}
}

FBox USpriteBatchComponent::CalcLocalBounds() const
{
	// Slots move every frame anywhere in the level; the batch is never frustum culled as a whole.
	// 100 km around the component is past any level and still safe for bounds math.
	constexpr float Extent = 10000000.0f;
	return FBox{FVector(-Extent, -Extent, -Extent), FVector(Extent, Extent, Extent)};
}

void USpriteBatchComponent::SubmitToRenderQueue(FRenderQueue& RenderQueue, const FViewContext& ViewContext)
{
	SCOPE_CYCLE_COUNTER(STAT_SpriteBatchSubmit);
	LastSubmittedSprites = 0;
	LastAnimationSamples = 0;
	if (!QuadMesh)
		return;
	const FFrustumPlanes Frustum = bCullOutsideView ? ExtractFrustumPlanes(ViewContext.ViewProjection) : FFrustumPlanes{};

	if (bCastBlobShadows && BlobShadowScale > 0.0f && BlobShadowOpacity > 0.0f)
	{
		ShadowScratch.SetNum(0, false);
		for (const FSlot& Slot : Slots)
		{
			if (!Slot.Clip)
				continue;
			// 셀 전체보다 실제로 그려진 몸통 폭(Bounds)을 쓴다. 경계가 없는 시트는 셀 폭을 쓴다.
			const FSpriteAnimationSheet& Sheet = *Slot.Sheet;
			const int32 BodyPixels = Sheet.BoundsRight > Sheet.BoundsLeft ? Sheet.BoundsRight - Sheet.BoundsLeft : Sheet.CellWidth;
			const float Radius = BodyPixels * Slot.PixelScale * BlobShadowScale;
			if (bCullOutsideView && !Slot.bFullDetail
				&& !IsAABBInFrustum({Slot.Pivot, FVector(Radius, Radius, 8.0f)}, Frustum))
				continue;
			FBlobShadow& Shadow = ShadowScratch.AddDefaulted_GetRef();
			Shadow.Center = Slot.Pivot;
			Shadow.Radius = Radius;
			Shadow.Opacity = BlobShadowOpacity;
		}
		ShadowBatch.Submit(RenderQueue, ShadowScratch);
	}

	TArray<FBillboardConstants>& Params = ViewParams.FindOrAdd(ViewContext.ViewIndex);
	// Size once before taking pointers: packets keep pointing into this array.
	if (Params.Num() < Slots.Num())
		Params.SetNum(Slots.Num());

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		FSlot& Slot = Slots[Index];
		if (!Slot.Clip)
			continue;
		if (bCullOutsideView && !Slot.bFullDetail && !IsSpriteInView(Slot.Pivot, Slot.PivotBoundsRadius, Frustum))
			continue;
		const FSpriteAnimationSheet& Sheet = *Slot.Sheet;
		const float ScaleX = std::max(0.5f, 1.0f + Slot.Squash * 0.18f);
		const float ScaleY = std::max(0.5f, 1.0f - Slot.Squash * 0.15f);
		const float Width = Sheet.CellWidth * Slot.PixelScale * ScaleX;
		const float Height = Sheet.CellHeight * Slot.PixelScale * ScaleY;
		FMatrix Matrix = ViewContext.BuildBillboardMatrix(Slot.Pivot, Width, Height);
		const FVector Right(Matrix.M[1][0] / Width, Matrix.M[1][1] / Width, Matrix.M[1][2] / Width);
		const FVector CameraUp(Matrix.M[2][0] / Height, Matrix.M[2][1] / Height, Matrix.M[2][2] / Height);
		const FVector WorldUp(0.0f, 0.0f, 1.0f);
		// 월드 수직 방향에 카메라 기울기를 일부 섞고, 발 피벗에도 같은 축을 사용한다.
		const FVector Up = (WorldUp * (1.0f - CameraLean) + CameraUp * CameraLean).Normalized();
		const FVector Facing = FVector::Cross(Up, Right).Normalized();
		Matrix.M[0][0] = Facing.X;
		Matrix.M[0][1] = Facing.Y;
		Matrix.M[0][2] = Facing.Z;
		Matrix.M[2][0] = Up.X * Height;
		Matrix.M[2][1] = Up.Y * Height;
		Matrix.M[2][2] = Up.Z * Height;

		// Maple sprites look left. Mirror when the facing points to screen right.
		const float FacingOnScreen = Slot.FacingX * Right.X + Slot.FacingY * Right.Y;
		if (std::abs(FacingOnScreen) > 1e-3f)
			Slot.bMirrored = FacingOnScreen > 0.0f;

		// The quad is centered on its matrix origin; move it so the pivot pixel sits on the slot
		// position. In the cell the center is (Width/2 - PivotX) right of the pivot and
		// (PivotY - Height/2) above it.
		const float CenterRight = (Sheet.CellWidth * 0.5f - Sheet.PivotX) * Slot.PixelScale * ScaleX * (Slot.bMirrored ? -1.0f : 1.0f);
		const float CenterUp = (Sheet.PivotY - Sheet.CellHeight * 0.5f) * Slot.PixelScale * ScaleY;
		const FVector Center = Slot.Pivot + Right * CenterRight + Up * CenterUp;
		Matrix.M[3][0] = Center.X;
		Matrix.M[3][1] = Center.Y;
		Matrix.M[3][2] = Center.Z;

		const bool bThrottle = AnimationInterval > 0.0f && Slot.Clip->bLoop && !Slot.bFullDetail
			&& (Slot.Pivot - AnimationLODOrigin).SizeSquared() > AnimationDistanceSquared;
		if (!bThrottle || Slot.AnimationSampleAge >= AnimationInterval)
		{
			Slot.AtlasFrame = CurrentAtlasFrame(*Slot.Clip, Slot.Elapsed);
			Slot.AnimationSampleAge = bThrottle ? std::fmod(Slot.AnimationSampleAge, AnimationInterval) : 0.0f;
			++LastAnimationSamples;
		}
		const int32 Frame = Slot.AtlasFrame;
		const float CellU = 1.0f / Sheet.Cols;
		const float CellV = 1.0f / Sheet.Rows;
		const float U = (Frame % Sheet.Cols) * CellU;
		const float V = (Frame / Sheet.Cols) * CellV;

		FBillboardConstants& Constants = Params[Index];
		Constants = FBillboardConstants{0.0f, 1.0f, 1.0f, Slot.Tint.W};
		Constants.Tint = Slot.Tint;
		Constants.FlashAmount = Slot.Flash;
		Constants.DecodeSRGB = 1.0f; // the billboard pass writes HDR color before translucency
		Constants.UVRect = Slot.bMirrored ? FVector4(U + CellU, V, -CellU, CellV) : FVector4(U, V, CellU, CellV);

		FRenderPacket Packet;
		Packet.Mesh = QuadMesh;
		Packet.Material = Slot.Material;
		Packet.Model = RenderQueue.StoreWorldMatrix(Matrix);
		Packet.MaterialParamData = &Constants;
		Packet.MaterialParamDataSize = sizeof(FBillboardConstants);
		Packet.bBatchBillboard = true;
		Packet.bSpriteOccluder = bOccludesPlayer;
		const FVector Delta = Center - ViewContext.CameraPosition;
		Packet.CameraToParticleDistance = Delta.Dot(Delta);
		RenderQueue.Add(Packet);
		++LastSubmittedSprites;
	}
}
