#include "EnginePCH.h"
#include "ParticleSystemSceneProxy.h"
#include "Components/ParticleSystemComponent.h"
#include "Render/RenderCommand.h"
#include "Render/Material.h"
#include "Asset/AssetManager.h"
#include "Particles/ParticleStats.h"

FParticleSystemSceneProxy::FParticleSystemSceneProxy(UParticleSystemComponent* InComponent)
    : FPrimitiveSceneProxy(InComponent)
{
	bCastsShadow = false;
}

void FParticleSystemSceneProxy::UpdateRenderState()
{
	// 부모는 StaticMesh 렌더 상태를 만들므로 부르지 않는다
	RenderState.reset();
	UpdateCommonFlags();
	bCastsShadow = false;
	SpriteDirection = static_cast<UParticleSystemComponent*>(GetComponent())->GetSpriteDirection();
	SpritePivotOffset = static_cast<UParticleSystemComponent*>(GetComponent())->GetSpritePivotOffset();
	auto* Sprite = static_cast<UParticleSystemComponent*>(GetComponent());
	bPlayerOcclusionSprite = Sprite->IsPlayerOcclusionSprite();
	SetSpriteAppearance(Sprite->IsSpriteFlipped(), Sprite->GetSpriteTint(), Sprite->GetSpriteDepthOffset());

	// Required에 머티리얼이 없는 에미터가 쓰는 기본값
	DefaultMaterial = UAssetManager::GetAssetByPath<UMaterial>("ParticleSpriteAdditive");
}

bool FParticleSystemSceneProxy::EnsureSpriteQuad()
{
	if (!SpriteQuadVertexBuffer)
	{
		const FParticleSpriteCorner Corners[4] = {
		    {FVector2(0.0f, 1.0f)}, {FVector2(0.0f, 0.0f)}, {FVector2(1.0f, 0.0f)}, {FVector2(1.0f, 1.0f)}};
		const uint32 Indices[6] = {0, 1, 2, 0, 2, 3};
		SpriteQuadVertexBuffer = RenderCommand::CreateStaticVertexBuffer(Corners, sizeof(Corners), sizeof(FParticleSpriteCorner));
		SpriteQuadIndexBuffer = RenderCommand::CreateStaticIndexBuffer(Indices, 6);
	}
	return SpriteQuadVertexBuffer && SpriteQuadIndexBuffer;
}

void FParticleSystemSceneProxy::GetDynamicMeshElements(FRenderQueue& Queue, const FViewContext& View)
{
	if (!View.bShowParticles)
		return;

	FScopeCycleCounter Timer{TStatId{}};

	// 프록시가 머티리얼 등록보다 먼저 만들어졌을 수 있다
	if (!DefaultMaterial)
	{
		DefaultMaterial = UAssetManager::GetAssetByPath<UMaterial>("ParticleSpriteAdditive");
	}
	if (!EnsureSpriteQuad())
		return;

	FParticleSubmitContext Context;
	Context.View = &View;
	Context.SpritePivotOffset = SpritePivotOffset;
	Context.bSpriteFlipX = bSpriteFlipX;
	Context.bPlayerOcclusionSprite = bPlayerOcclusionSprite && View.bGameView;
	Context.SpriteTint = SpriteTint;
	Context.SpriteDepthOffset = SpriteDepthOffset;

	// FViewContext::BuildBillboardMatrix와 같은 축
	const FVector Forward = View.CameraForward.Normalized();
	Context.CameraRight = FVector::Cross(FVector(0.0f, 0.0f, 1.0f), Forward).Normalized();
	if (Context.CameraRight.Length() <= 1e-6f)
		Context.CameraRight = FVector(0.0f, 1.0f, 0.0f);
	Context.CameraUp = FVector::Cross(Forward, Context.CameraRight).Normalized();

	// Project the world direction into this view, keeping the sprite readable as a billboard.
	// Recomputed per view so orbiting the camera does not leave projectiles sideways.
	const FVector Projected = Context.CameraRight * SpriteDirection.Dot(Context.CameraRight)
	    + Context.CameraUp * SpriteDirection.Dot(Context.CameraUp);
	if (Projected.Length() > 1e-6f)
	{
		Context.CameraRight = Projected.Normalized();
		Context.CameraUp = FVector::Cross(Forward, Context.CameraRight).Normalized();
	}

	const FVector Delta = GetBounds().Center - Forward * SpriteDepthOffset - View.CameraPosition;
	Context.BoundsDistanceSq = Delta.Dot(Delta);
	Context.EmitterCount = EmitterRenderData.Num();
	Context.DefaultMaterial = DefaultMaterial;
	Context.SpriteQuadVertexBuffer = SpriteQuadVertexBuffer.get();
	Context.SpriteQuadIndexBuffer = SpriteQuadIndexBuffer.get();

	for (int32 EmitterIndex = 0; EmitterIndex < EmitterRenderData.Num(); ++EmitterIndex)
	{
		FDynamicEmitterDataBase* Data = EmitterRenderData[EmitterIndex].get();
		if (!Data || Data->GetSource().ActiveParticleCount == 0)
			continue;

		Context.EmitterIndex = EmitterIndex;
		Data->Submit(Queue, Context);
	}
	BuildRenderDataMs = SmoothParticleStatMs(BuildRenderDataMs, Timer.Finish());
}
