#pragma once

#include "Core/Types.h"
#include "Containers/Array.h"
#include "Math/Vector.h"
#include "Render/Buffer.h"
#include "Render/Vertex.h"
#include "Render/VertexFactory.h"

class FRenderQueue;

// 캐릭터 발밑에 까는 둥근 그림자 한 개. 그림자 맵 없이 Unlit 조명에서도 접지감을 준다.
struct FBlobShadow
{
	FVector Center = FVector::ZeroVector; // 지면 위 발 위치
	float Radius = 0.0f;                  // cm
	float Opacity = 0.35f;
};

// 둥근 그림자 묶음을 바닥 평면 메시의 인스턴스로 한 번에 그린다.
// 반투명 패스에서 깊이를 읽기만 하므로 나무 뒤에 있으면 가려지고 다른 물체에는 깊이를 남기지 않는다.
class FBlobShadowBatch
{
public:
	// Shadows가 비어 있으면 아무것도 내지 않는다. 패킷이 이 객체의 버퍼를 가리키므로
	// 패스가 끝날 때까지 객체가 살아 있어야 한다.
	void Submit(FRenderQueue& Queue, const TArray<FBlobShadow>& Shadows);

private:
	TUniquePtr<FVertexBuffer> InstanceBuffer;
	int32 Capacity = 0;
	TArray<FParticleMeshInstance> Scratch;
	FMeshParticleVertexFactory VertexFactory;
};
