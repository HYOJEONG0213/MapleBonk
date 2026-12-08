#pragma once

#include "PrimitiveComponent.h"
#include "LightComponentBase.h"
#include "BillboardComponent.generated.h"

struct FBillboardConstants
{
	// 빌보드를 그릴 때 Shader에 전달할 Atlas 프레임과 투명도 값을 담는다.
	float CurrentFrame;
	float AtlasRowSize;
	float AtlasColSize;
	float Alpha;
	FVector4 Tint = FVector4(1, 1, 1, 1); // default 흰색
	// 1이면 HDR 빌보드 패스에 맞춰 sRGB -> 선형 변환한다.
	float DecodeSRGB = 1.0f;
	uint32 UseInstances = 0;
	float AtmosphereAmount = 0.0f;
	float FlashAmount = 0.0f;
	// Atlas cell (u, v, width, height). The whole texture by default; negative width mirrors it.
	FVector4 UVRect = FVector4(0, 0, 1, 1);
};
static_assert(sizeof(FBillboardConstants) == 64, "Size must match cbuffer MaterialParams in BillboardShader.hlsl");

UCLASS()
class UBillboardComponent : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	UBillboardComponent();
	virtual ~UBillboardComponent() override;

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime) override;

	virtual bool LineTraceComponent(const FRay& WorldRay, FHitResult& OutHit) override;
	// 클릭한 View의 실제 렌더 행렬로 Quad Mesh 교차를 판정한다.
	bool LineTraceComponentForView(const FRay& WorldRay, FHitResult& OutHit, const FMatrix& BillboardWorldMatrix);

	virtual int32 GetNumMaterials() const override { return 1; }
	virtual UMaterial* GetMaterial(int32 SlotIndex) const override { return SlotIndex == 0 ? Material : nullptr; }
	virtual void SetMaterial(int32 SlotIndex, UMaterial* InMaterial) override
	{
		if (SlotIndex == 0)
			Material = InMaterial;
	}

	void SetFadeForPlayer(bool bEnabled) { bFadeForPlayer = bEnabled; }
	void SetTintSource(const ULightComponentBase* InSource) { TintSource = InSource; }

	// Per-component tint. Keep the shared material unchanged when recoloring a sprite.
	UPROPERTY(EditAnywhere)
	FColor SpriteColor = FColor(255, 255, 255, 255);

	// Fades the sprite toward a low-contrast atmospheric palette (0 to 1).
	UPROPERTY(EditAnywhere)
	float AtmosphereAmount = 0.0f;

	// Keep world Z upright: follow camera yaw only (cylindrical billboard).
	UPROPERTY(EditAnywhere)
	bool bLockToZAxis = false;

	virtual const FStaticMeshData* GetMeshData() const override { return QuadMesh ? &QuadMesh->GetMeshData() : nullptr; }
	virtual FBox CalcLocalBounds() const override;

	void GetWorldTransformedMatrix(FMatrix* OutWorldMatrix) const;
	// 뷰 컨텍스트 기준 월드 행렬로 Billboard 렌더 패킷을 제출한다.
	virtual void SubmitToRenderQueue(FRenderQueue& RenderQueue, const FViewContext& ViewContext) override;
	// View별 ViewportLayout가 계산한 Billboard 행렬을 사용해 같은 렌더 패킷 형식으로 제출한다.
	void SubmitToRenderQueue(FRenderQueue& RenderQueue, const FMatrix& BillboardWorldMatrix);

	using Super::Serialize;
	virtual void Serialize(FStructuredArchive::FRecord Record) override;

	bool IsEditorIcon() const { return bEditorIcon; }
	void SetEditorIcon(bool IsEditorIcon) { bEditorIcon = IsEditorIcon; }
	void SetIconSize(float S) { IconSize = S; }

protected:
	UMaterial* Material = nullptr;
	UStaticMesh* QuadMesh = nullptr;
	FBillboardConstants IconParams{0.0f, 1.0f, 1.0f, 1.0f}; // CurrentFrame, RowSize, ColSize, Alpha
private:
	const ULightComponentBase* TintSource = nullptr;
	bool bEditorIcon = false;
	bool bFadeForPlayer = false;
	float IconSize = 100.0f; // cm
};
