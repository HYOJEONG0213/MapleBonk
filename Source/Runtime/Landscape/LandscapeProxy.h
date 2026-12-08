#pragma once
#include "GameFramework/Actor.h"
#include "LandscapeDataAccess.h"
#include "LandscapeRender.h"
#include "Render/Texture2D.h"
#include "Render/Material.h"
#include "Render/ImageLoader.h"
#include "LandscapeProxy.generated.h"

class ULandscapeComponent;

// 언리얼은 APartitionActor를 상속받지만 현재 프로젝트에서는 AActor 상속(∵ 월드 분할 시스템 X)
// 언리얼처럼 추상 클래스
UCLASS()
class ALandscapeProxy : public AActor
{
	GENERATED_BODY()

	// 컴포넌트가 초기화 과정에서 LandscapeComponents에 접근
	friend class ULandscapeComponent;

public:
	ALandscapeProxy() = default;
	virtual ~ALandscapeProxy() = 0;

	bool Initialize(const FLandscapeHeightfieldData& InHeightfield, int32 InComponentSizeQuads);
	bool Initialize(const FLandscapeHeightfieldData& InHeightfield, const FLandscapeGridConfig& Config);
	const FLandscapeHeightfieldData& GetHeightfieldData() const { return Heightfield; }
	bool ApplyHeightfieldEdit(const FLandscapeHeightfieldData& Data, int32 MinX, int32 MinY, int32 MaxX, int32 MaxY);
	UTexture2D* GetSplatMap() const { return SplatMap; }
	bool IsSplatVFlipped() const { return bFlipSplatV; }
	const FImageData& GetPaintedSplat() const { return PaintedSplat; }
	bool ApplySplatPaint(int32 Width, int32 Height, const TArray<uint8>& Pixels);
	const TArray<ULandscapeComponent*>& GetLandscapeComponents() const { return LandscapeComponents; }
	int32 GetComponentSizeQuads() const { return ComponentSizeQuads; }

	using Super::Serialize;
	void Serialize(FStructuredArchive::FRecord Record) override;
	void RegisterAllComponents() override;
	// 에디터 등에서 청크 컴포넌트를 지우면 LandscapeComponents에도 남지 않게 한다.
	void RemoveOwnedComponent(UActorComponent* Component) override;
	void PostEditChangeProperty(const FProperty& Property) override;
	void SetLandscapeMaterial(UMaterial* Material);
	const FLandscapeGridConfig& GetGridConfig() const { return GridConfig; }
	float GetLOD0ScreenSize() const { return LOD0ScreenSize; }
	float GetLODDistribution() const { return LODDistribution; }
	static constexpr int64 MaxSamples = 4 * 1024 * 1024;
	static constexpr int32 MaxComponents = 1024;
	static bool ValidateSize(int32 SizeX, int32 SizeY, const FLandscapeGridConfig& Config);

protected:
	UPROPERTY(EditAnywhere, meta = (ClampMin = "0.01"))
	float LOD0ScreenSize = 0.5f;

	UPROPERTY(EditAnywhere, meta = (ClampMin = "1.01"))
	float LODDistribution = 2.0f;

	bool RestoreComponents();
	bool UpdateSplatResources();
	FImageData PaintedSplat;

	UPROPERTY(EditAnywhere)
	UTexture2D* SplatMap = nullptr;

	UPROPERTY(EditAnywhere)
	UMaterial* Layer0 = nullptr; // SplatMap R

	UPROPERTY(EditAnywhere)
	UMaterial* Layer1 = nullptr; // SplatMap G

	UPROPERTY(EditAnywhere)
	UMaterial* Layer2 = nullptr; // SplatMap B

	UPROPERTY(EditAnywhere)
	UMaterial* Layer3 = nullptr; // SplatMap A

	UPROPERTY(EditAnywhere, meta = (ClampMin = "1"))
	float TileSize = 500.0f; // 텍스처가 한 번 반복되는 월드 길이(cm)

	UPROPERTY(EditAnywhere)
	bool bFlipSplatV = false;

	// Unlit 조명에서만 쓰는 2단 음영. 해 쪽 방향을 향한 경사는 밝게, 반대쪽은 그늘색으로 칠한다.
	UPROPERTY(EditAnywhere)
	bool bToonShading = true;

	UPROPERTY(EditAnywhere)
	FVector ToonSunDirection = FVector(0.4f, -0.35f, 0.85f);

	UPROPERTY(EditAnywhere)
	FColor ToonLitColor = FColor(255, 255, 255, 255);

	UPROPERTY(EditAnywhere)
	FColor ToonShadeColor = FColor(176, 186, 222, 255);

	FLandscapeGridConfig GridConfig;
	FString MaterialPath;
	bool bPendingResourceRestore = false;
	bool bLoadLegacyComponents = false;
	FLandscapeHeightfieldData Heightfield;
	// 언리얼도 LandscapeComponents를 ALandscapeProxy에 선언
	TArray<ULandscapeComponent*> LandscapeComponents;
	int32 ComponentSizeQuads = 0;
};
inline ALandscapeProxy::~ALandscapeProxy() = default;
