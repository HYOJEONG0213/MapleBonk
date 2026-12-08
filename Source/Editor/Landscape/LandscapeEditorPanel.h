#pragma once
#include "Editor/EditorUI/EditorPanel.h"
#include "Landscape/LandscapeDataAccess.h"
#include "Landscape/LandscapeRender.h"
class UWorld;
class AActor;
class ALandscapeProxy;
struct FRay;

class FLandscapeEditorPanel : public IEditorPanel
{
public:
	bool Init() override { SetOpen(false); bFocusRequested = true; return true; }
	void Tick(float) override {}
	void OnRender() override;
	const char* GetPanelName() const override { return "Landscape"; }
	bool IsFocused() const override { return bFocused; }
	void SetBindings(std::function<UWorld*()> InWorld, std::function<bool()> InCanEdit, std::function<void(AActor*)> InCreated)
	{ GetWorld = std::move(InWorld); CanEdit = std::move(InCanEdit); OnCreated = std::move(InCreated); }
	void Open() { SetOpen(true); bFocusRequested = true; }
	void OpenImport() { bImportMode = true; Status.clear(); Open(); }
	void DrawPreview(UWorld* World) const;
	void UpdateBrush(const FRay* Ray, bool bPressed, bool bDown, bool bInvert, float DeltaTime);
	std::function<void()> OnBrushApplied;
private:
	void FinishBrush();
	bool ApplyPendingBrush(ALandscapeProxy& Terrain);
	bool BeginPaint(ALandscapeProxy& Terrain);
	void Dab(ALandscapeProxy& Terrain, const FVector& Local, bool bInvert, float DeltaTime);
	void PickHeightmap();
	void FitToData();
	void CreateLandscape();
	bool GetSize(int32& X, int32& Y) const;
	FLandscapeGridConfig GetConfig() const { return {(1 << (SizeIndex + 3)) - 1, SubsectionIndex + 1}; }
	std::function<UWorld*()> GetWorld;
	std::function<bool()> CanEdit;
	std::function<void(AActor*)> OnCreated;
	FLandscapeHeightfieldData Imported;
	FString Filename, MaterialPath, Status;
	int32 HeightPattern = 0, ForcedLOD = -1;
	bool bMixedLOD = false;
	int32 SizeIndex = 3, SubsectionIndex = 0, Counts[2] = {2, 2};
	float Location[3] = {0, 0, 0}, Scale[3] = {100, 100, 100};
	int32 EditMode = 0, BrushTool = 0, PaintTool = 0, PaintLayer = 0;
	float BrushRadius = 600.0f, BrushFalloff = 0.55f, BrushStrength = 0.4f;
	int32 BrushShape = 0, FalloffProfile = 0;
	bool bApplyWithoutMoving = true;
	float BrushPreviewTime = 0.0f;
	bool bBrushHit = false, bBrushChanged = false;
	FVector BrushHit{0, 0, 0}, LastDab{0, 0, 0};
	uint32 StrokeActor = 0;
	UWorld* StrokeWorld = nullptr;
	uint32 RampActor = 0;
	UWorld* RampWorld = nullptr;
	FVector RampStart{0, 0, 0};
	float RampWidth = 1200.0f;
	int32 MirrorDirection = 0;
	float ErosionThreshold = 64.0f, HydroRain = 128.0f;
	FLandscapeHeightfieldData StrokeHeight;
	TArray<uint8> StrokePaint;
	int32 PaintWidth = 0, PaintHeight = 0;
	int32 EditMinX = 0, EditMinY = 0, EditMaxX = 0, EditMaxY = 0;
	float FlattenHeight = 0.0f, FlattenPaint[4] = {};
	bool bImportMode = false, bFlipY = false, bFocused = false, bFocusRequested = false, bPreview = true;
};
