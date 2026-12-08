#include "EnginePCH.h"
#include "Particles/SpriteAnimationSheet.h"

#include <fstream>
#include <cmath>
#include <stdexcept>

#include "Asset/AssetManager.h"
#include "Core/EngineLog.h"
#include "Core/Misc/Paths.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleLODLevel.h"
#include "Particles/Module/ParticleModuleRequired.h"
#include "Particles/Module/ParticleModuleSpawn.h"
#include "Particles/Module/ParticleModuleLifetime.h"
#include "Particles/Module/ParticleModuleSize.h"
#include "Particles/Module/ParticleModuleLocation.h"
#include "Particles/Module/ParticleModuleColor.h"
#include "Particles/Module/ParticleModuleSubUV.h"
#include "Render/Material.h"
#include "Render/Texture2D.h"

namespace
{
	// 경로별로 한 번만 읽는다.
	TMap<FString, FSpriteAnimationSheet*>& SheetCache()
	{
		static TMap<FString, FSpriteAnimationSheet*> Cache;
		return Cache;
	}

	// (시트 경로 | 클립 | 배율) 조합별 파티클 시스템.
	TMap<FString, UParticleSystem*>& FlipbookCache()
	{
		static TMap<FString, UParticleSystem*> Cache;
		return Cache;
	}

	FString DirectoryOf(const FString& Path)
	{
		const size_t Slash = Path.find_last_of("/\\");
		return Slash == FString::npos ? FString() : Path.substr(0, Slash + 1);
	}

	// 아틀라스 텍스처를 쓰는 파티클 머티리얼. 도트가 뭉개지지 않게 점 샘플링한다.
	UMaterial* MakeSpriteMaterial(UTexture2D* Texture, bool bAdditive)
	{
		UMaterial* Base = UAssetManager::GetAssetByPath<UMaterial>(
		    bAdditive ? "ParticleSpriteAdditive" : "ParticleSpriteAlphaBlend");
		if (!Base && bAdditive)
			Base = UAssetManager::GetAssetByPath<UMaterial>("ParticleSpriteAlphaBlend");
		if (!Base)
			return nullptr;
		UMaterial* Instance = UMaterial::CreateInstance(Base);
		if (!Instance)
			return nullptr;
		if (Texture)
			Instance->SetTexture(0, Texture);
		Instance->SamplerState = ESamplerState::PointClamp;
		return Instance;
	}
} // namespace

const FSpriteAnimationSheet* SpriteAnimation::LoadSheet(const FString& JsonPath)
{
	const FString ResolvedJson = FPaths::ResolveContentPath(JsonPath);
	if (FSpriteAnimationSheet** Cached = SheetCache().Find(ResolvedJson))
		return *Cached;

	std::ifstream File(ResolvedJson);
	if (!File.is_open())
	{
		KRS_LOG(Warning, "SpriteAnimation: sprite.json을 열 수 없습니다: {}", ResolvedJson);
		return nullptr;
	}

	nlohmann::json Json;
	try
	{
		File >> Json;
		auto Sheet = std::make_unique<FSpriteAnimationSheet>();
		Sheet->Path = ResolvedJson;
		Sheet->CellWidth = Json.value("cellWidth", 1);
		Sheet->CellHeight = Json.value("cellHeight", 1);
		Sheet->Cols = Json.value("cols", 1);
		Sheet->Rows = Json.value("rows", 1);
		if (Sheet->CellWidth <= 0 || Sheet->CellHeight <= 0 || Sheet->Cols <= 0 || Sheet->Rows <= 0)
			throw std::runtime_error("Sprite dimensions must be positive");
		Sheet->PivotX = Json.value("pivotX", Sheet->CellWidth / 2);
		Sheet->PivotY = Json.value("pivotY", Sheet->CellHeight);
		if (Json.contains("bounds"))
		{
			const auto& B = Json["bounds"];
			Sheet->BoundsLeft = B.value("left", 0);
			Sheet->BoundsTop = B.value("top", 0);
			Sheet->BoundsRight = B.value("right", 0);
			Sheet->BoundsBottom = B.value("bottom", 0);
		}
	
		// 텍스처는 sprite.json과 같은 폴더에 있다.
		const FString TextureName = Json.value("texture", FString("sprite.png"));
		const FString TexturePath = DirectoryOf(ResolvedJson) + TextureName;
		Sheet->Texture = UAssetManager::Get().LoadTexture(TexturePath, false);
		if (!Sheet->Texture)
		{
			KRS_LOG(Warning, "SpriteAnimation: 텍스처를 열 수 없습니다: {}", TexturePath);
			return nullptr;
		}
	
		if (Json.contains("animations"))
		{
			for (auto It = Json["animations"].begin(); It != Json["animations"].end(); ++It)
			{
				FSpriteAnimationClip Clip;
				Clip.Name = It.key();
				Clip.bLoop = It.value().value("loop", true);
				for (const auto& F : It.value()["frames"])
				{
					FSpriteAnimationFrame Frame;
					Frame.FrameIndex = F.value("frame", 0);
					Frame.Duration = F.value("delay", 100.0f) / 1000.0f;
					if (Frame.FrameIndex < 0 || static_cast<int64>(Frame.FrameIndex) >= static_cast<int64>(Sheet->Cols) * Sheet->Rows
					    || !std::isfinite(Frame.Duration) || Frame.Duration <= 0)
						throw std::runtime_error("Invalid sprite frame index or delay");
					Clip.Frames.Add(Frame);
				}
				if (Clip.Frames.Num() > 0)
					Sheet->Clips.Add(Clip.Name, Clip);
			}
		}
	
		FSpriteAnimationSheet* Loaded = Sheet.release();
		SheetCache().Add(ResolvedJson, Loaded);
		return Loaded;
	}
	catch (const std::exception& Ex)
	{
		KRS_LOG(Error, "SpriteAnimation: invalid sheet ({}): {}", ResolvedJson, Ex.what());
		return nullptr;
	}
}

UParticleSystem* SpriteAnimation::GetFlipbook(const FSpriteAnimationSheet& Sheet, const FString& ClipName, float PixelScale, bool bHoldLastFrame, bool bAdditive)
{
	const FSpriteAnimationClip* Clip = Sheet.FindClip(ClipName);
	if (!Clip || Clip->Frames.Num() == 0 || !Sheet.Texture || !std::isfinite(PixelScale) || PixelScale <= 0)
		return nullptr;

	char ScaleKey[32];
	std::snprintf(ScaleKey, sizeof(ScaleKey), "%.9g", PixelScale);
	// 반복 클립은 끝 프레임 유지가 필요 없다. 일반 단발 재생과 유지 재생은 캐시에서 구분한다.
	bHoldLastFrame = bHoldLastFrame && !Clip->bLoop;
	const FString Key = Sheet.Path + "|" + ClipName + "|" + ScaleKey + (bHoldLastFrame ? "|hold" : "") + (bAdditive ? "|add" : "");
	if (UParticleSystem** Cached = FlipbookCache().Find(Key))
		return *Cached;

	const float Duration = std::max(0.01f, Clip->TotalDuration());
	const bool bPersistent = Clip->bLoop || bHoldLastFrame;

	UParticleSystem* System = NewObject<UParticleSystem>();
	System->bSpriteFlipbook = true;
	UParticleEmitter* Emitter = NewObject<UParticleEmitter>(System);
	UParticleLODLevel* LOD = NewObject<UParticleLODLevel>(Emitter);
	LOD->SetLevel(0);

	// 반복하거나 마지막 프레임을 유지할 때는 에미터를 다시 시작하지 않고 한 파티클의 프레임만 바꾼다.
	UParticleModuleRequired* Required = NewObject<UParticleModuleRequired>(LOD);
	Required->SetSubUV(EParticleSubUVInterpMethod::Linear, Sheet.Cols, Sheet.Rows, 0.0f);
	Required->SetMaterial(MakeSpriteMaterial(Sheet.Texture, bAdditive));
	Required->SetSortMode(EParticleSortMode::None);
	Required->SetEmitterDuration(bPersistent ? 0.0f : Duration);
	Required->SetEmitterLoops(Clip->bLoop ? 0 : 1);
	Required->SetUseLocalSpace(true); // 파티클이 액터를 따라다닌다
	LOD->SetRequiredModule(Required);

	// 빌보드를 시작할 때 한 번만 생성해 반복 경계에서 두 파티클이 겹치지 않게 한다.
	UParticleModuleSpawn* Spawn = NewObject<UParticleModuleSpawn>(LOD);
	Spawn->GetRate().Mode = EDistributionMode::Constant;
	Spawn->GetRate().Constant = 0.0f;
	Spawn->GetRateScale().Mode = EDistributionMode::Constant;
	Spawn->GetRateScale().Constant = 1.0f;
	Spawn->ClearBursts();
	{
		FParticleBurst Burst;
		Burst.Count = 1;
		Burst.CountLow = -1;
		Burst.Time = 0.0f;
		Spawn->AddBurst(Burst);
	}
	LOD->SetSpawnModule(Spawn);

	// 일반 단발 클립은 클립 길이에 맞춰 소멸하고, 반복·유지 모드는 다음 클립으로 교체할 때까지 남는다.
	UParticleModuleLifetime* Lifetime = NewObject<UParticleModuleLifetime>(LOD);
	Lifetime->GetLifetime().Mode = EDistributionMode::Constant;
	Lifetime->GetLifetime().Constant = bPersistent ? 0.0f : Duration;
	LOD->AddModule(Lifetime);

	// 한 칸 크기 그대로.
	UParticleModuleSize* Size = NewObject<UParticleModuleSize>(LOD);
	Size->GetStartSize().Mode = EDistributionMode::Constant;
	Size->GetStartSize().Constant = FVector(Sheet.CellWidth * PixelScale, Sheet.CellHeight * PixelScale, 0.0f);
	LOD->AddModule(Size);

	// Pivot offset is applied in camera axes by PlaySpriteClip and the sprite renderer.
	UParticleModuleLocation* Location = NewObject<UParticleModuleLocation>(LOD);
	Location->GetStartLocation().Mode = EDistributionMode::Constant;
	Location->GetStartLocation().Constant = FVector(0.0f);
	LOD->AddModule(Location);

	// 원본 색 그대로.
	UParticleModuleColor* Color = NewObject<UParticleModuleColor>(LOD);
	Color->GetStartColor().Mode = EDistributionMode::Constant;
	Color->GetStartColor().Constant = FVector(1.0f, 1.0f, 1.0f);
	Color->GetStartAlpha().Mode = EDistributionMode::Constant;
	Color->GetStartAlpha().Constant = 1.0f;
	LOD->AddModule(Color);

	// 프레임마다 delay가 다르므로, 진행도 → 칸 번호 커브를 계단(Constant)으로 만든다.
	UParticleModuleSubUV* SubUV = NewObject<UParticleModuleSubUV>(LOD);
	// 계속 살아 있는 파티클은 에미터 시간으로 프레임을 고른다. 반복 클립만 주기 끝에서 처음으로 돌아간다.
	SubUV->SetFlipbookTiming(bPersistent ? Duration : 0.0f, Clip->bLoop);
	{
		FFloatDistribution& Index = SubUV->GetSubImageIndex();
		Index.Mode = EDistributionMode::Curve;
		Index.CurveKeys.Empty();
		float Elapsed = 0.0f;
		for (int32 i = 0; i < static_cast<int32>(Clip->Frames.Num()); ++i)
		{
			FFloatCurveKey KeyFrame;
			KeyFrame.Time = Elapsed / Duration;
			KeyFrame.Value = static_cast<float>(Clip->Frames[i].FrameIndex);
			KeyFrame.InterpMode = ECurveInterpMode::Constant; // 다음 키까지 같은 칸을 유지
			Index.CurveKeys.Add(KeyFrame);
			Elapsed += Clip->Frames[i].Duration;
		}
		// 마지막 칸이 끝까지 보이도록 1.0에도 키를 둔다.
		FFloatCurveKey LastKey;
		LastKey.Time = 1.0f;
		LastKey.Value = static_cast<float>(Clip->Frames[Clip->Frames.Num() - 1].FrameIndex);
		LastKey.InterpMode = ECurveInterpMode::Constant;
		Index.CurveKeys.Add(LastKey);
	}
	LOD->AddModule(SubUV);

	Emitter->AddLODLevel(LOD);
	System->AddEmitter(Emitter);
	System->BuildEmitters();

	FlipbookCache().Add(Key, System);
	return System;
}
