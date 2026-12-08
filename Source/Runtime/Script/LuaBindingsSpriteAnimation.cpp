#include "EnginePCH.h"
#include "LuaBindingsInternal.h"
#include "Script/LuaActorRef.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Actor/ParticleSystemActor.h"
#include "GameFramework/Actor/BillboardActor.h"
#include "Components/ParticleSystemComponent.h"
#include "Components/SpriteBatchComponent.h"
#include "Components/BlobShadowComponent.h"
#include "Particles/SpriteAnimationSheet.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Asset/AssetManager.h"
#include "Render/Texture.h"
#include "Render/Material.h"
#include <algorithm>
#include <cmath>

namespace
{
	UParticleSystemComponent& SpriteComponent(const FLuaActorRef& Ref)
	{
		for (UActorComponent* Component : Deref(Ref).GetComponents())
			if (auto* Sprite = Cast<UParticleSystemComponent>(Component))
				return *Sprite;
		throw sol::error("Sprite animation needs a ParticleSystemComponent.");
	}

	USpriteBatchComponent& BatchComponent(const FLuaActorRef& Ref)
	{
		for (UActorComponent* Component : Deref(Ref).GetComponents())
			if (auto* Batch = Cast<USpriteBatchComponent>(Component))
				return *Batch;
		throw sol::error("Batch sprite functions need a SpriteBatchComponent (SpawnSpriteBatch).");
	}

	// Lua slots are 1-based like Horde slots; the component is 0-based.
	int32 BatchSlot(int32 LuaSlot)
	{
		if (LuaSlot < 1 || LuaSlot > USpriteBatchComponent::MaxSlots)
			throw sol::error("Batch sprite slot must be 1.." + std::to_string(USpriteBatchComponent::MaxSlots));
		return LuaSlot - 1;
	}

	float NumberAt(const sol::table& Table, int32 Index, float Fallback)
	{
		const sol::optional<float> Value = Table.raw_get<sol::optional<float>>(Index);
		return Value ? *Value : Fallback;
	}
}

namespace LuaBindingsDetail
{
	void RegisterSpriteAnimation(sol::state& Lua)
	{
		Lua.set_function("SetSpriteAnimationPaused", [](sol::this_environment Env, bool bPaused)
		{
			WorldFromEnv(Env, "SetSpriteAnimationPaused")->SetSpriteAnimationPaused(bPaused);
		});
		Lua.set_function("IsSpriteAnimationPaused", [](sol::this_environment Env)
		{
			return WorldFromEnv(Env, "IsSpriteAnimationPaused")->IsSpriteAnimationPaused();
		});
		// 정적 배경용 빌보드. 폭과 높이는 월드 단위(cm), 회전은 Z축을 세운 채 카메라를 따른다.
		Lua.set_function("SpawnBillboard", [](sol::this_environment Env, const FString& TexturePath,
		    const FVector& Position, float Width, float Height) -> FLuaActorRef
		{
			if (!std::isfinite(Position.X) || !std::isfinite(Position.Y) || !std::isfinite(Position.Z)
			    || !std::isfinite(Width) || !std::isfinite(Height) || Width <= 0 || Height <= 0)
				throw sol::error("SpawnBillboard needs a finite position and positive finite dimensions.");
			UTexture2D* Texture = UAssetManager::GetAssetByPath<UTexture2D>(TexturePath);
			UMaterial* Base = UAssetManager::GetAssetByPath<UMaterial>("BillboardMaterial");
			if (!Texture || !Base)
				throw sol::error("SpawnBillboard: missing texture or BillboardMaterial: " + TexturePath);
			// 회전한 빌보드의 폭도 컬링 경계에 들어오도록 수평 두 축에 같은 크기를 준다.
			const FTransform Transform(FRotator(0, 0, 0), Position, FVector(Width / 100.0f, Width / 100.0f, Height / 100.0f));
			auto* Actor = WorldForSpawn(Env, "SpawnBillboard")->SpawnActor<ABillboardActor>(NAME_None, &Transform);
			if (!Actor) throw sol::error("SpawnBillboard failed.");
			UMaterial* Material = UMaterial::CreateInstance(Base);
			Material->SetBaseColorTexture(Texture);
			UBillboardComponent* Billboard = Actor->GetBillboardComponent();
			Billboard->SetMaterial(0, Material);
			Billboard->bLockToZAxis = true;
			Billboard->SetMobility(EComponentMobility::Movable);
			Billboard->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Billboard->SetCastShadow(false);
			Actor->SetActorEnableCollision(false);
			return FLuaActorRef::Make(Actor);
		});

		// Generic scene actor; resource selection and animation state remain in Lua.
		Lua.set_function("SpawnSprite", [](sol::this_environment Env, const FVector& Position) -> FLuaActorRef
		{
			const FTransform Transform(FRotator(0, 0, 0), Position, FVector(1, 1, 1));
			auto* Actor = WorldForSpawn(Env, "SpawnSprite")->SpawnActor<AParticleSystemActor>(NAME_None, &Transform);
			if (!Actor)
				throw sol::error("SpawnSprite failed.");
			Actor->GetParticleSystemComponent()->SetTemplate(nullptr);
			return FLuaActorRef::Make(Actor);
		});

		// One actor that draws many sprites (a horde). Slots are addressed by index; see the
		// batch functions on Actor below. Drawn as instanced billboards that write depth.
		Lua.set_function("SpawnSpriteBatch", [](sol::this_environment Env) -> FLuaActorRef
		{
			const FTransform Transform(FRotator(0, 0, 0), FVector(0, 0, 0), FVector(1, 1, 1));
			auto* Actor = WorldForSpawn(Env, "SpawnSpriteBatch")->SpawnActor<AActor>(NAME_None, &Transform);
			if (!Actor)
				throw sol::error("SpawnSpriteBatch failed.");
			auto* Batch = Cast<USpriteBatchComponent>(Actor->AddComponent(USpriteBatchComponent::StaticClass(), NAME_None));
			if (!Batch)
				throw sol::error("SpawnSpriteBatch could not add its component.");
			Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			return FLuaActorRef::Make(Actor);
		});

		Lua.set_function("SetPlayerOcclusionFoliage", [](sol::this_environment Env, const sol::table& TexturePaths)
		{
			const UWorld* World = WorldForSpawn(Env, "SetPlayerOcclusionFoliage");
			TArray<const UTexture2D*> Foliage;
			for (size_t Index = 1; Index <= TexturePaths.size(); ++Index)
				if (const auto* Texture = UAssetManager::GetAssetByPath<UTexture2D>(TexturePaths.get<FString>(Index)))
					Foliage.Add(Texture);
			for (AActor* Actor : World->GetCurrentLevel()->GetActors())
			{
				if (!Actor)
					continue;
				for (UActorComponent* Component : Actor->GetComponents())
					if (auto* Billboard = Cast<UBillboardComponent>(Component))
						if (const auto* Material = Billboard->GetMaterial(0))
							Billboard->SetFadeForPlayer(Foliage.Contains(Material->GetBaseColorTexture()));
			}
		});

		Lua.set_function("GetSpriteClipInfo", [](sol::this_state State, const FString& Path, const FString& Name) -> sol::object
		{
			sol::state_view View(State);
			const FSpriteAnimationSheet* Sheet = SpriteAnimation::LoadSheet(Path);
			const FSpriteAnimationClip* Clip = Sheet ? Sheet->FindClip(Name) : nullptr;
			if (!Clip)
				return sol::make_object(View, sol::lua_nil);
			sol::table Info = View.create_table();
			Info["loop"] = Clip->bLoop;
			Info["duration"] = Clip->TotalDuration();
			return sol::make_object(View, Info);
		});

		sol::usertype<FLuaActorRef> ActorType = Lua["Actor"];
		ActorType["SetPlayerOcclusionSprite"] = [](const FLuaActorRef& Ref, bool bEnabled)
		{
			SpriteComponent(Ref).SetPlayerOcclusionSprite(bEnabled);
		};
		ActorType["SetPlayerOccluder"] = [](const FLuaActorRef& Ref, bool bEnabled)
		{
			BatchComponent(Ref).SetPlayerOccluder(bEnabled);
		};
		// 선택 인자로 반복 클립의 이어갈 시간, 단발 클립의 마지막 프레임 유지 여부, 가산 블렌딩 여부를 받는다.
		ActorType["PlaySpriteClip"] = [](const FLuaActorRef& Ref, const FString& Path, const FString& Name, sol::optional<float> Scale,
		                                  sol::optional<float> LoopElapsed, sol::optional<bool> HoldLastFrame, sol::optional<bool> Additive)
		{
			UParticleSystemComponent& Sprite = SpriteComponent(Ref);
			const FSpriteAnimationSheet* Sheet = SpriteAnimation::LoadSheet(Path);
			UParticleSystem* System = Sheet
				? SpriteAnimation::GetFlipbook(*Sheet, Name, Scale.value_or(1.0f), HoldLastFrame.value_or(false), Additive.value_or(false)) : nullptr;
			if (!System)
				return false;
			const FSpriteAnimationClip* Clip = Sheet->FindClip(Name);
			const float Elapsed = LoopElapsed.value_or(0.0f);
			// 반복 클립은 한 주기 안의 위치로 시작한다. 단발 클립과 유효하지 않은 시간은 첫 프레임부터 시작한다.
			const float Phase = Clip->bLoop && std::isfinite(Elapsed) && Elapsed > 0.0f
				? std::fmod(Elapsed, std::max(0.01f, Clip->TotalDuration())) : 0.0f;
			Sprite.SetTemplate(System);
			const float PixelScale = Scale.value_or(1.0f);
			Sprite.SetSpritePivotOffset(FVector2((Sheet->CellWidth * 0.5f - Sheet->PivotX) * PixelScale,
			    (Sheet->PivotY - Sheet->CellHeight * 0.5f) * PixelScale));
			Sprite.Activate(true);
			// Lua가 파티클 갱신 뒤에 실행돼도 이번 렌더링에서 새 시작 프레임을 표시하도록 즉시 반영한다.
			Sprite.AdvanceParticles(Phase);
			return true;
		};
		ActorType["CopySpritePose"] = [](const FLuaActorRef& Ref, const FLuaActorRef& Source)
		{
			return SpriteComponent(Ref).CopySpritePose(SpriteComponent(Source));
		};
		ActorType["StopParticleEmission"] = [](const FLuaActorRef& Ref)
		{
			SpriteComponent(Ref).DeactivateSystem();
		};
		// Plays a .particle asset on a sprite actor (SpawnSprite). With bManual the component stops
		// ticking and only moves when Lua calls AdvanceParticles, so the effect can follow gameplay time.
		ActorType["PlayParticleSystem"] = [](const FLuaActorRef& Ref, const FString& Path, sol::optional<bool> bManual)
		{
			UParticleSystemComponent& Particles = SpriteComponent(Ref);
			UParticleSystem* System = UAssetManager::LoadParticleSystem(Path);
			if (!System)
				return false;
			Particles.SetTemplate(System);
			Particles.Activate(true);
			if (bManual.value_or(false))
				Particles.SetComponentTickEnabled(false);
			// Fires time-zero bursts now so the first visible frame already holds the particles.
			Particles.AdvanceParticles(0.0f);
			return true;
		};
		ActorType["AdvanceParticles"] = [](const FLuaActorRef& Ref, float DeltaTime)
		{
			if (!std::isfinite(DeltaTime) || DeltaTime < 0.0f)
				throw sol::error("AdvanceParticles needs a finite, non-negative time.");
			SpriteComponent(Ref).AdvanceParticles(DeltaTime);
		};
		ActorType["HasSpriteCompleted"] = [](const FLuaActorRef& Ref) { return SpriteComponent(Ref).HasCompleted(); };
		ActorType["SetSpritePivotOffset"] = [](const FLuaActorRef& Ref, float X, float Y)
		{
			if (!std::isfinite(X) || !std::isfinite(Y)) throw sol::error("Sprite pivot must be finite.");
			SpriteComponent(Ref).SetSpritePivotOffset(FVector2(X, Y));
		};
		ActorType["SetSpriteDirection"] = [](const FLuaActorRef& Ref, const FVector& Direction)
		{
			if (!std::isfinite(Direction.X) || !std::isfinite(Direction.Y) || !std::isfinite(Direction.Z))
				throw sol::error("SetSpriteDirection needs a finite world direction.");
			SpriteComponent(Ref).SetSpriteDirection(Direction);
		};
		ActorType["StopSprite"] = [](const FLuaActorRef& Ref) { SpriteComponent(Ref).SetTemplate(nullptr); };

		// Batch slot counterparts of PlaySpriteClip / HasSpriteCompleted / StopSprite.
		ActorType["PlayBatchSprite"] = [](const FLuaActorRef& Ref, int32 Slot, const FString& Path, const FString& Name, sol::optional<float> Scale)
		{ return BatchComponent(Ref).Play(BatchSlot(Slot), Path, Name, Scale.value_or(1.0f)); };
		ActorType["HasBatchSpriteCompleted"] = [](const FLuaActorRef& Ref, int32 Slot)
		{ return BatchComponent(Ref).HasCompleted(BatchSlot(Slot)); };
		ActorType["SetBatchSpriteTint"] = [](const FLuaActorRef& Ref, int32 Slot, float R, float G, float B, sol::optional<float> A)
		{
			const float Alpha = A.value_or(1.0f);
			if (!std::isfinite(R) || !std::isfinite(G) || !std::isfinite(B) || !std::isfinite(Alpha))
				throw sol::error("SetBatchSpriteTint needs finite color values.");
			BatchComponent(Ref).SetTint(BatchSlot(Slot), FVector4(R, G, B, Alpha));
		};
		ActorType["SetBatchSpriteFlash"] = [](const FLuaActorRef& Ref, int32 Slot, float Amount)
		{
			if (!std::isfinite(Amount))
				throw sol::error("SetBatchSpriteFlash needs a finite amount.");
			BatchComponent(Ref).SetFlash(BatchSlot(Slot), std::clamp(Amount, 0.0f, 1.0f));
		};
		ActorType["SetBatchSpriteSquash"] = [](const FLuaActorRef& Ref, int32 Slot, float Amount)
		{
			if (!std::isfinite(Amount))
				throw sol::error("SetBatchSpriteSquash needs a finite amount.");
			BatchComponent(Ref).SetSquash(BatchSlot(Slot), std::clamp(Amount, -1.0f, 2.0f));
		};
		ActorType["StopBatchSprite"] = [](const FLuaActorRef& Ref, int32 Slot) { BatchComponent(Ref).Stop(BatchSlot(Slot)); };
		ActorType["ConfigureBatchRenderLOD"] = [](const FLuaActorRef& Ref, bool bCullOutsideView, float Distance, float Interval)
		{
			if (!std::isfinite(Distance) || !std::isfinite(Interval) || Distance < 0.0f || Interval < 0.0f)
				throw sol::error("Batch animation LOD needs a finite, non-negative distance and interval.");
			BatchComponent(Ref).ConfigureRenderLOD(bCullOutsideView, Distance, Interval);
		};
		ActorType["SetBatchSpriteFullDetail"] = [](const FLuaActorRef& Ref, int32 Slot)
		{ BatchComponent(Ref).SetFullDetail(BatchSlot(Slot)); };
		ActorType["GetBatchRenderLODStats"] = [](const FLuaActorRef& Ref) -> std::tuple<int32, int32>
		{
			const auto& Batch = BatchComponent(Ref);
			return {Batch.GetLastSubmittedSprites(), Batch.GetLastAnimationSamples()};
		};
		// One call per frame for the whole horde: for every playing slot i, the pivot becomes
		// (X[i], Y[i], Z[i] + ZOffset) and, when (VX[i], VY[i]) is not zero, the facing follows it.
		// The arrays are Horde's SoA view, read directly so no per-monster call crosses into C++.
		ActorType["UpdateBatchSprites"] = [](const FLuaActorRef& Ref, const sol::table& X, const sol::table& Y, const sol::table& Z,
		                                     const sol::table& VX, const sol::table& VY, sol::optional<float> ZOffset,
		                                     sol::optional<FVector> LODOrigin)
		{
			USpriteBatchComponent& Batch = BatchComponent(Ref);
			if (LODOrigin)
				Batch.SetAnimationLODOrigin(*LODOrigin);
			const float Offset = ZOffset.value_or(0.0f);
			for (int32 Slot = 0; Slot < Batch.GetSlotCount(); ++Slot)
			{
				if (!Batch.IsPlaying(Slot))
					continue;
				const int32 LuaIndex = Slot + 1;
				const sol::optional<float> PX = X.raw_get<sol::optional<float>>(LuaIndex);
				const sol::optional<float> PY = Y.raw_get<sol::optional<float>>(LuaIndex);
				const sol::optional<float> PZ = Z.raw_get<sol::optional<float>>(LuaIndex);
				if (!PX || !PY || !PZ)
					continue;
				Batch.SetPosition(Slot, FVector(*PX, *PY, *PZ + Offset));
				Batch.SetFacing(Slot, NumberAt(VX, LuaIndex, 0.0f), NumberAt(VY, LuaIndex, 0.0f));
			}
		};
		// Round ground shadow for one character. Point is the ground under it in world space;
		// the first call adds the component. Radius in cm (default 40), opacity 0..1 (default 0.35).
		ActorType["SetBlobShadow"] = [](const FLuaActorRef& Ref, const FVector& Point, sol::optional<float> Radius, sol::optional<float> Opacity)
		{
			AActor& Actor = Deref(Ref);
			UBlobShadowComponent* Shadow = nullptr;
			for (UActorComponent* Component : Actor.GetComponents())
				if ((Shadow = Cast<UBlobShadowComponent>(Component)) != nullptr)
					break;
			if (!Shadow)
			{
				Shadow = Cast<UBlobShadowComponent>(Actor.AddComponent(UBlobShadowComponent::StaticClass(), NAME_None));
				if (!Shadow)
					throw sol::error("SetBlobShadow could not add its component.");
				Shadow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			if (Radius && std::isfinite(*Radius))
				Shadow->Radius = std::max(*Radius, 0.0f);
			if (Opacity && std::isfinite(*Opacity))
				Shadow->Opacity = std::clamp(*Opacity, 0.0f, 1.0f);
			Shadow->SetGroundPoint(Point);
		};
		ActorType["SetSpriteFlipped"] = [](const FLuaActorRef& Ref, bool bFlipX)
		{
			auto& Sprite = SpriteComponent(Ref);
			Sprite.SetSpriteAppearance(bFlipX, Sprite.GetSpriteTint(), Sprite.GetSpriteDepthOffset());
		};
		ActorType["SetSpriteTint"] = [](const FLuaActorRef& Ref, float R, float G, float B, sol::optional<float> A)
		{
			const float Alpha = A.value_or(1.0f);
			if (!std::isfinite(R) || !std::isfinite(G) || !std::isfinite(B) || !std::isfinite(Alpha))
				throw sol::error("SetSpriteTint needs finite color values.");
			auto& Sprite = SpriteComponent(Ref);
			Sprite.SetSpriteAppearance(Sprite.IsSpriteFlipped(), FVector4(std::clamp(R, 0.0f, 1.0f),
			    std::clamp(G, 0.0f, 1.0f), std::clamp(B, 0.0f, 1.0f), std::clamp(Alpha, 0.0f, 1.0f)), Sprite.GetSpriteDepthOffset());
		};
		ActorType["SetSpriteDepthOffset"] = [](const FLuaActorRef& Ref, float Offset)
		{
			if (!std::isfinite(Offset)) throw sol::error("SetSpriteDepthOffset needs a finite offset.");
			auto& Sprite = SpriteComponent(Ref);
			Sprite.SetSpriteAppearance(Sprite.IsSpriteFlipped(), Sprite.GetSpriteTint(), Offset);
		};
	}
}
