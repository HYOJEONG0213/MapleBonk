#pragma once

#include "Core/Types.h"
#include "Particles/ParticleModule.h"
#include "Particles/Distributions.h"
#include "ParticleModuleSubUV.generated.h"

class UParticleModuleRequired;

struct FFullSubUVPayload
{
	float ImageIndex;      // 정수부 = 칸 번호, 소수부 = 다음 칸과 섞는 비율
	float RandomImageTime; // 마지막으로 칸을 뽑은 RelativeTime
};

UCLASS()
class UParticleModuleSubUV : public UParticleModule
{
	GENERATED_BODY()
public:
	UParticleModuleSubUV();

	void Spawn(FParticleEmitterInstance& Owner, int32 Offset, float SpawnTime, FBaseParticle& Particle) override;
	void Update(FParticleEmitterInstance& Owner, int32 Offset, float DeltaTime) override;
	uint32 RequiredBytes() const override { return sizeof(FFullSubUVPayload); }
	void BakeDistributions() override;

	FFloatDistribution& GetSubImageIndex() { return SubImageIndex; }
	// 플립북은 정확한 프레임 키를 사용한다. 길이가 양수면 파티클 수명 대신 에미터 경과 시간을 쓴다.
	void SetFlipbookTiming(float InEmitterDuration, bool bInLoopFrames)
	{
		bUseExactFrameKeys = true;
		EmitterDuration = InEmitterDuration;
		bLoopFrames = bInLoopFrames;
	}

private:
	float DetermineImageIndex(FParticleEmitterInstance& Owner, const UParticleModuleRequired& Required,
	                          const FBaseParticle& Particle, FFullSubUVPayload& Payload) const;

	// Linear 모드: RelativeTime(0~1) → 칸 번호
	UPROPERTY(EditAnywhere, meta = (ClampMin = 0))
	FFloatDistribution SubImageIndex;
	// 플립북을 생성할 때 설정한다. 일반 파티클에는 기존 분포 샘플링을 사용한다.
	bool bUseExactFrameKeys = false;
	float EmitterDuration = 0.0f;
	bool bLoopFrames = false;
};
