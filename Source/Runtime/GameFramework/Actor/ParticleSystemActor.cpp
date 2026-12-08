#include "EnginePCH.h"
#include "ParticleSystemActor.h"
#include "Asset/AssetManager.h"

AParticleSystemActor::AParticleSystemActor()
{
	ParticleSystemComponent = CreateDefaultSubobject<UParticleSystemComponent>("UParticleSystemComponent");
	SetRootComponent(ParticleSystemComponent);

	// 엔진 기본 파티클 (EngineResources/Particles). 프로젝트 Content에 의존하지 않는다
	UParticleSystem* DefaultTemplate = UAssetManager::LoadParticleSystem("Engine/Particles/DefaultParticle.particle");
	ParticleSystemComponent->InitializeSystem(DefaultTemplate);

	BillboardComponent = CreateDefaultSubobject<UBillboardComponent>("UBillboardComponent");
	BillboardComponent->SetEditorIcon(true);
	BillboardComponent->SetIconSize(200.0f);
	BillboardComponent->SetHiddenInGame(true);
	BillboardComponent->SetupAttachment(ParticleSystemComponent);
	BillboardComponent->SetHiddenInDetails(true);

	// 아이콘 머티리얼은 모든 파티클 액터가 같이 쓴다. 액터마다 인스턴스를 만들면 해제되지 않아
	// 런타임에 이펙트 스프라이트를 자주 만들고 지울 때 UObject가 계속 쌓인다.
	static UMaterial* SharedIconMat = nullptr;
	if (!SharedIconMat)
	{
		UMaterial* Base = UAssetManager::GetAssetByPath<UMaterial>("BillboardMaterial");
		UTexture2D* Icon = UAssetManager::Get().LoadTexture("Engine/Icons/Emitter.png");
		if (Base && Icon)
		{
			SharedIconMat = UMaterial::CreateInstance(Base);
			SharedIconMat->Textures[0] = Icon;
		}
	}
	if (SharedIconMat)
		BillboardComponent->SetMaterial(0, SharedIconMat);
}
