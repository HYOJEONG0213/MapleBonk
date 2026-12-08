#pragma once

#include "PrimitiveSceneProxy.h"
#include "ParticleSystemRender.h"

class UParticleSystemComponent;
class UMaterial;

class FParticleSystemSceneProxy : public FPrimitiveSceneProxy
{
public:
	explicit FParticleSystemSceneProxy(UParticleSystemComponent* InComponent);

	void UpdateRenderState() override;
	bool HasDynamicMeshElements() const override { return true; }
	void GetDynamicMeshElements(FRenderQueue& Queue, const FViewContext& View) override;
	void SetPlayerOcclusionSprite(bool bEnabled) { bPlayerOcclusionSprite = bEnabled; }
	void SetSpriteDirection(const FVector& Direction) { SpriteDirection = Direction; }
	void SetSpritePivotOffset(const FVector2& Offset) { SpritePivotOffset = Offset; }
	void SetSpriteAppearance(bool bFlipX, const FVector4& Tint, float DepthOffset)
	{ bSpriteFlipX = bFlipX; SpriteTint = Tint; SpriteDepthOffset = DepthOffset; }

	virtual EProxyType GetProxyType() const override { return EPT_Particle; }

	// 컴포넌트가 틱 끝에 에미터 인스턴스를 시켜 채운다. 인덱스는 EmitterInstances와 같다
	TArray<TUniquePtr<FDynamicEmitterDataBase>>& GetDynamicEmitterData() { return EmitterRenderData; }

	const TArray<TUniquePtr<FDynamicEmitterDataBase>>& GetDynamicEmitterData() const { return EmitterRenderData; }

	double GetBuildRenderDataMs() const { return BuildRenderDataMs; }

private:
	FVector SpriteDirection = FVector(0.0f);
	FVector2 SpritePivotOffset = FVector2(0.0f, 0.0f);
	bool bSpriteFlipX = false;
	bool bPlayerOcclusionSprite = false;
	FVector4 SpriteTint = FVector4(1, 1, 1, 1);
	float SpriteDepthOffset = 0.0f;

	bool EnsureSpriteQuad();

	TArray<TUniquePtr<FDynamicEmitterDataBase>> EmitterRenderData;
	double BuildRenderDataMs = 0.0;

	// 모든 스프라이트 에미터가 공유하는 쿼드
	TUniquePtr<FVertexBuffer> SpriteQuadVertexBuffer;
	TUniquePtr<FIndexBuffer> SpriteQuadIndexBuffer;

	UMaterial* DefaultMaterial = nullptr;
};
