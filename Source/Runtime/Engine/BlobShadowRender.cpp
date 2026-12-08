#include "EnginePCH.h"
#include "BlobShadowRender.h"

#include "Asset/AssetManager.h"
#include "Render/Material.h"
#include "Render/Mesh.h"
#include "Render/RenderCommand.h"
#include "Render/RenderPacket.h"
#include <algorithm>

namespace
{
	// 평면 메시는 XY 100cm 정사각형이다.
	constexpr float PlaneMeshSize = 100.0f;
	// 지면과 같은 깊이로 겹쳐 깜빡이지 않도록 살짝 띄운다.
	constexpr float GroundLift = 4.0f;
	// 반투명 패스는 먼 것부터 그린다. 그림자는 바닥에 붙어 있으므로 다른 반투명 효과보다 먼저 그린다.
	constexpr float DrawFirstDistance = 1.0e30f;
}

void FBlobShadowBatch::Submit(FRenderQueue& Queue, const TArray<FBlobShadow>& Shadows)
{
	if (Shadows.Num() == 0)
		return;

	static UStaticMesh* Plane = UAssetManager::GetAssetByPath<UStaticMesh>("Plane");
	static UMaterial* Material = UAssetManager::GetAssetByPath<UMaterial>("BlobShadowMaterial");
	if (!Plane || !Material || !Plane->GetVertexBuffer() || !Plane->GetIndexBuffer())
		return;

	Scratch.SetNum(0, false);
	for (const FBlobShadow& Shadow : Shadows)
	{
		if (Shadow.Radius <= 0.0f || Shadow.Opacity <= 0.0f)
			continue;
		const float Scale = Shadow.Radius * 2.0f / PlaneMeshSize;
		FParticleMeshInstance& Instance = Scratch.AddDefaulted_GetRef();
		// row-vector 행렬의 열. 회전 없이 XY만 늘리고 w에 이동값을 둔다.
		Instance.Transform0 = FVector4(Scale, 0.0f, 0.0f, Shadow.Center.X);
		Instance.Transform1 = FVector4(0.0f, Scale, 0.0f, Shadow.Center.Y);
		Instance.Transform2 = FVector4(0.0f, 0.0f, 1.0f, Shadow.Center.Z + GroundLift);
		Instance.Color = FLinearColor(1.0f, 1.0f, 1.0f, std::min(Shadow.Opacity, 1.0f));
	}
	const int32 Count = Scratch.Num();
	if (Count == 0)
		return;

	if (!InstanceBuffer || Capacity < Count)
	{
		Capacity = std::max(Count, Capacity * 2);
		InstanceBuffer = RenderCommand::CreateDynamicVertexBuffer(sizeof(FParticleMeshInstance) * Capacity, sizeof(FParticleMeshInstance));
		if (!InstanceBuffer)
		{
			Capacity = 0;
			return;
		}
	}
	RenderCommand::UpdateBufferData(InstanceBuffer.get(), Scratch.GetData(), sizeof(FParticleMeshInstance) * Count);
	VertexFactory.Init(Plane->GetVertexBuffer(), Plane->GetIndexBuffer(), InstanceBuffer.get());

	FRenderPacket Packet;
	// 정점 타입이 World를 쓰지 않지만 오브젝트 슬롯 상수를 채우는 데 필요하다
	Packet.Model = Queue.StoreWorldMatrix(FMatrix::Identity);
	Packet.VertexFactory = &VertexFactory;
	Packet.InstanceCount = static_cast<uint32>(Count);
	Packet.Material = Material;
	Packet.CameraToParticleDistance = DrawFirstDistance;
	Queue.Add(Packet);
}
