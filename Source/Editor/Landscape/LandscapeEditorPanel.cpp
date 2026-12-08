#include "EnginePCH.h"
#include "LandscapeEditorPanel.h"
#include "Landscape/Landscape.h"
#include "Landscape/LandscapeComponent.h"
#include "Collision/Ray.h"
#include "Engine/Level.h"
#include "Render/ImageLoader.h"
#include "Landscape/LandscapeFileFormatPng.h"
#include "Asset/AssetManager.h"
#include "Asset/AssetUtils.h"
#include "Render/Material.h"
#include "Render/LineBatcher.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Core/Misc/Paths.h"
#include <commdlg.h>
#include <cmath>
#include <algorithm>

namespace
{
	constexpr ImVec4 LandscapeAccent{0.77f, 0.38f, 0.52f, 1.0f};

	bool LandscapeButton(const char* Label, bool bSelected, ImVec2 Size)
	{
		if (bSelected)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, LandscapeAccent);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.86f, 0.46f, 0.60f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, LandscapeAccent);
		}
		const bool bPressed = ImGui::Button(Label, Size);
		if (bSelected) ImGui::PopStyleColor(3);
		return bPressed;
	}

	struct FLandscapeToolTile { const char* Label; const char* Mark; int32 Id; };

	void DrawLandscapeToolTiles(const FLandscapeToolTile* Tiles, int32 Count, int32& Selected)
	{
		const float Spacing = ImGui::GetStyle().ItemSpacing.x;
		const int32 Columns = std::clamp(int32((ImGui::GetContentRegionAvail().x + Spacing) / EditorStyle::Scale(66.0f)), 1, 5);
		const float Width = (ImGui::GetContentRegionAvail().x - (Columns - 1) * Spacing) / Columns;
		for (int32 I = 0; I < Count; ++I)
		{
			if (I % Columns != 0) ImGui::SameLine();
			ImGui::PushID(Tiles[I].Id);
			const FString Label = FString(Tiles[I].Mark) + "\n" + Tiles[I].Label;
			if (LandscapeButton(Label.c_str(), Selected == Tiles[I].Id, ImVec2(Width, EditorStyle::Scale(55.0f))))
				Selected = Tiles[I].Id;
			ImGui::PopID();
		}
	}
}

bool FLandscapeEditorPanel::GetSize(int32& X, int32& Y) const
{
	const int64 Q = GetConfig().GetComponentSizeQuads();
	const int64 SX = Q * Counts[0] + 1, SY = Q * Counts[1] + 1;
	if (Counts[0] < 1 || Counts[1] < 1 || SX > 16384 || SY > 16384) return false;
	X = int32(SX); Y = int32(SY);
	if (!ALandscapeProxy::ValidateSize(X, Y, GetConfig())) return false;
	if (bImportMode && (!Imported.IsValid() || Imported.SizeX != X || Imported.SizeY != Y)) return false;
	for (int I = 0; I < 3; ++I)
		if (!std::isfinite(Location[I]) || !std::isfinite(Scale[I]) || Scale[I] <= 0) return false;
	return true;
}

void FLandscapeEditorPanel::PickHeightmap()
{
	wchar_t Path[32768] = {};
	OPENFILENAMEW Dialog{};
	Dialog.lStructSize = sizeof(Dialog);
	Dialog.hwndOwner = GetActiveWindow();
	Dialog.lpstrFile = Path; Dialog.nMaxFile = DWORD(std::size(Path));
	Dialog.lpstrFilter = L"16-bit grayscale PNG (*.png)\0*.png\0";
	Dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
	if (!GetOpenFileNameW(&Dialog)) return;
	Filename = FPaths::ToUtf8(std::filesystem::path(Path));
	// Never associate a failed new filename with the previous heightfield.
	Imported = {};
	if (!LandscapeFileFormatPng::Import(Filename, Imported))
	{
		Status = "Cannot import: use a 16-bit, single-channel PNG (up to 4194304 samples / 64 MiB).";
		return;
	}
	FitToData();
}

void FLandscapeEditorPanel::FitToData()
{
	if (!Imported.IsValid()) { Status = "Choose a valid heightmap first."; return; }
	// Prefer the user's current configuration, then larger sections with fewer components.
	for (int32 Pass = -1; Pass < 12; ++Pass)
	{
		const int32 S = Pass < 0 ? SizeIndex : 5 - Pass / 2;
		const int32 N = Pass < 0 ? SubsectionIndex : Pass % 2;
		FLandscapeGridConfig Config{(1 << (S + 3)) - 1, N + 1};
		if (!ALandscapeProxy::ValidateSize(Imported.SizeX, Imported.SizeY, Config)) continue;
		SizeIndex = S; SubsectionIndex = N;
		Counts[0] = (Imported.SizeX - 1) / Config.GetComponentSizeQuads();
		Counts[1] = (Imported.SizeY - 1) / Config.GetComponentSizeQuads();
		Status = "Heightmap loaded. Original resolution is preserved.";
		return;
	}
	Status = "No supported grid fits this resolution within the component limit. No resampling is performed.";
}

void FLandscapeEditorPanel::CreateLandscape()
{
	UWorld* World = GetWorld ? GetWorld() : nullptr;
	int32 X = 0, Y = 0;
	if (!World || !CanEdit || !CanEdit() || !GetSize(X, Y)) return;
	UMaterial* Material = MaterialPath.empty() ? nullptr : UAssetManager::GetAssetByPath<UMaterial>(MaterialPath);
	if (!MaterialPath.empty() && !Material) { Status = "Selected material is unavailable."; return; }
	if (Material && (Material->MaterialDomain != EMaterialDomain::Surface || Material->IsTranslucent()))
	{ Status = "Choose an opaque or masked Surface material."; return; }
	FLandscapeHeightfieldData Data;
	if (bImportMode) Data = Imported;
	else
	{
		Data.SizeX = X; Data.SizeY = Y; Data.Heights.SetNum(X * Y);
		for (int32 Row = 0; Row < Y; ++Row)
			for (int32 Col = 0; Col < X; ++Col)
			{
				const int32 Offset = HeightPattern == 1 ? Col * 16 : HeightPattern == 2 ? int32(1800.0f * std::sin(Col * 0.11f) * std::cos(Row * 0.09f)) : 0;
				Data.Heights[Row * X + Col] = uint16(std::clamp(32768 + Offset, 0, 65535));
			}
	}
	if (bImportMode && bFlipY)
		for (int32 Row = 0; Row < Y / 2; ++Row)
			for (int32 Col = 0; Col < X; ++Col)
				std::swap(Data.Heights[Row * X + Col], Data.Heights[(Y - 1 - Row) * X + Col]);
	ALandscape* Actor = World->SpawnActor<ALandscape>();
	if (!Actor) { Status = "Could not create Landscape actor."; return; }
	auto* Root = Actor->GetRootComponent();
	Root->SetMobility(EComponentMobility::Static);
	Root->SetRelativeLocation(FVector(Location[0], Location[1], Location[2]));
	Root->SetRelativeScale3D(FVector(Scale[0], Scale[1], Scale[2]));
	Actor->SetLandscapeMaterial(Material);
	if (!Actor->Initialize(Data, GetConfig()))
	{
		World->DestroyActor(Actor);
		Status = "Landscape creation failed. See Output Log.";
		return;
	}
	int32 Index = 0;
	for (auto* C : Actor->GetLandscapeComponents())
		C->SetForcedLOD(bMixedLOD ? ((Index++ % 2) ? GetConfig().GetNumLODs() - 1 : 0) : ForcedLOD);
	if (OnCreated) OnCreated(Actor);
	Status = "Landscape created.";
	bPreview = false;
}

void FLandscapeEditorPanel::DrawPreview(UWorld* World) const
{
	if (EditMode != 0)
	{
		if (!bBrushHit || !World || !World->LineBatcher) return;
		for (int32 I = 0; I < 48; ++I)
		{
			const float A = I * 6.2831853f / 48, B = (I + 1) * 6.2831853f / 48;
			const auto Point = [&](float Angle)
			{
				const float X = std::cos(Angle), Y = std::sin(Angle);
				const float Scale = BrushShape == 1 ? BrushRadius / std::max(std::abs(X), std::abs(Y)) : BrushRadius;
				return BrushHit + FVector(X * Scale, Y * Scale, 25);
			};
			World->LineBatcher->AddLine(Point(A), Point(B), FVector4(1, 0.55f, 0.75f, 1));
		}
		return;
	}
	int32 X = 0, Y = 0;
	if (!IsOpen() || !bPreview || !World || !World->LineBatcher || !CanEdit || !CanEdit() || !GetSize(X, Y)) return;
	const FVector Origin(Location[0], Location[1], Location[2]);
	const float Q = float(GetConfig().GetComponentSizeQuads());
	const FVector4 Color(0.2f, 0.9f, 0.35f, 1.0f);
	for (int32 I = 0; I <= Counts[0]; ++I)
	{
		const FVector A = Origin + FVector(I * Q * Scale[0], 0, 0);
		World->LineBatcher->AddLine(A, A + FVector(0, (Y - 1) * Scale[1], 0), Color);
	}
	for (int32 I = 0; I <= Counts[1]; ++I)
	{
		const FVector A = Origin + FVector(0, I * Q * Scale[1], 0);
		World->LineBatcher->AddLine(A, A + FVector((X - 1) * Scale[0], 0, 0), Color);
	}
}

void FLandscapeEditorPanel::OnRender()
{
	if (bFocusRequested)
	{
		ImGui::SetNextWindowFocus();
		// On first open, dock alongside the level viewport without resetting existing panels.
		const ImGuiWindow* Existing = ImGui::FindWindowByName("Landscape");
		if (!Existing || !Existing->DockId)
		{
			const ImGuiID DockSpace = ImHashStr("EngineDockingSpace", 0, ImHashStr("DockingSpace"));
			if (auto* Central = ImGui::DockBuilderGetCentralNode(DockSpace))
			{
				const float Ratio = std::clamp(EditorStyle::Scale(370.0f) / Central->Size.x, 0.2f, 0.45f);
				const ImGuiID Left = ImGui::DockBuilderSplitNode(Central->ID, ImGuiDir_Left, Ratio, nullptr, nullptr);
				ImGui::DockBuilderDockWindow("Landscape", Left);
				ImGui::DockBuilderFinish(DockSpace);
			}
		}
		bFocusRequested = false;
	}
	ImGui::SetNextWindowSize(ImVec2(390, 680), ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Landscape", GetOpenFlag())) { ImGui::End(); return; }
	bFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	const bool bEnabled = CanEdit && CanEdit() && GetWorld && GetWorld();
	ImGui::BeginDisabled(!bEnabled);
	const char* Modes[] = {"Manage", "Sculpt", "Paint"};
	const float ModeWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
	for (int32 Mode = 0; Mode < 3; ++Mode)
	{
		if (Mode) ImGui::SameLine();
		const bool bSelected = EditMode == Mode;
		if (LandscapeButton(Modes[Mode], bSelected, ImVec2(ModeWidth, EditorStyle::Scale(28.0f))) && !bSelected)
		{
			FinishBrush();
			EditMode = Mode;
			Status.clear();
		}
	}
	if (EditMode != 0)
	{
		static constexpr FLandscapeToolTile SculptTools[] = {
			{"Sculpt", "+", 0}, {"Erase", "-", 8}, {"Smooth", "~", 1}, {"Flatten", "=", 2}, {"Ramp", "/", 4},
			{"Erosion", "::", 5}, {"Hydro", "~~~", 6}, {"Noise", "*", 3}, {"Mirror", "|", 7}};
		static constexpr FLandscapeToolTile PaintTools[] = {
			{"Paint", "+", 0}, {"Smooth", "~", 1}, {"Flatten", "=", 2}, {"Noise", "*", 3}};
		ImGui::Spacing();
		if (EditMode == 1) DrawLandscapeToolTiles(SculptTools, IM_ARRAYSIZE(SculptTools), BrushTool);
		else DrawLandscapeToolTiles(PaintTools, IM_ARRAYSIZE(PaintTools), PaintTool);
		ImGui::TextWrapped(EditMode == 1 ? "LMB: sculpt   Shift+LMB: lower   RMB: camera" : "LMB: paint   Shift+LMB: erase   RMB: camera");

		if (ImGui::CollapsingHeader("Landscape Editor", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Combo("Brush Type", &BrushShape, "Circle\0Square\0");
			ImGui::Combo("Falloff Profile", &FalloffProfile, "Smooth\0Linear\0Round\0Sharp\0");
		}
		if (ImGui::CollapsingHeader("Tool Settings", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat("Tool Strength", &BrushStrength, 0.0f, 1.0f);
			if (EditMode == 1 && BrushTool == 4)
			{
				ImGui::DragFloat("Ramp width (cm)", &RampWidth, 20, 100, 20000, "%.0f", ImGuiSliderFlags_AlwaysClamp);
				ImGui::TextWrapped("Click two points on the same terrain to build a ramp.");
				if (ImGui::Button("Clear Ramp Points")) RampActor = 0;
			}
			else if (EditMode == 1 && BrushTool == 7)
			{
				ImGui::Combo("Direction", &MirrorDirection, "-X to +X\0+X to -X\0-Y to +Y\0+Y to -Y\0");
				ImGui::TextWrapped("Click the terrain to set the mirror axis and apply.");
			}
			else
			{
				if (EditMode == 1 && BrushTool == 5) ImGui::DragFloat("Slope threshold", &ErosionThreshold, 1, 0, 512, "%.0f", ImGuiSliderFlags_AlwaysClamp);
				if (EditMode == 1 && BrushTool == 6) ImGui::DragFloat("Rain amount", &HydroRain, 1, 1, 1024, "%.0f", ImGuiSliderFlags_AlwaysClamp);
			}
		}
		if (ImGui::CollapsingHeader("Brush Settings", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::DragFloat("Brush Radius (cm)", &BrushRadius, 10, 25, 20000, "%.0f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderFloat("Brush Falloff", &BrushFalloff, 0.0f, 1.0f);
			ImGui::Checkbox("Apply Without Moving", &bApplyWithoutMoving);
		}
		if (ImGui::CollapsingHeader("Target Layers", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (EditMode == 1) LandscapeButton("Heightmap", true, ImVec2(-1.0f, EditorStyle::Scale(45.0f)));
			else
			{
				const char* Labels[] = {"Layer 0 (R)", "Layer 1 (G)", "Layer 2 (B)", "Layer 3 (A)"};
				for (int32 I = 0; I < 4; ++I)
				{
					if (LandscapeButton(Labels[I], PaintLayer == I, ImVec2(-1.0f, EditorStyle::Scale(28.0f)))) PaintLayer = I;
				}
			}
		}
		if (!Status.empty()) ImGui::TextWrapped("%s", Status.c_str());
		ImGui::EndDisabled();
		ImGui::End();
		return;
	}
	ImGui::SeparatorText("New Landscape");
	if (ImGui::RadioButton("Create New", !bImportMode)) { bImportMode = false; Status.clear(); }
	ImGui::SameLine();
	if (ImGui::RadioButton("Import from File", bImportMode)) { bImportMode = true; Status.clear(); }
	ImGui::SeparatorText("Heightmap");
	if (bImportMode)
	{
		if (ImGui::Button("Choose PNG...")) PickHeightmap();
		ImGui::TextWrapped("%s", Filename.empty() ? "16-bit grayscale PNG" : Filename.c_str());
		if (Imported.IsValid()) ImGui::Text("File resolution: %d x %d", Imported.SizeX, Imported.SizeY);
		ImGui::Checkbox("Flip Y", &bFlipY);
		if (ImGui::Button("Fit Grid to Data")) FitToData();
	}
	else ImGui::TextUnformatted(HeightPattern == 0 ? "Flat surface at local height 0." : "Procedural debug height pattern.");
	ImGui::SeparatorText("Material");
	ImGui::SetNextItemWidth(-FLT_MIN);
	if (ImGui::BeginCombo("##Material", MaterialPath.empty() ? "DefaultMaterial" : MaterialPath.c_str()))
	{
		if (ImGui::Selectable("DefaultMaterial", MaterialPath.empty())) MaterialPath.clear();
		for (const auto& Path : UAssetManager::GetAllMaterialAssetPaths())
			if (ImGui::Selectable(Path.c_str(), Path == MaterialPath)) MaterialPath = Path;
		ImGui::EndCombo();
	}
	ImGui::SeparatorText("Transform");
	if (ImGui::BeginTable("TransformFields", 2, ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Name", 0, 0.38f); ImGui::TableSetupColumn("Value", 0, 0.62f);
		ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted("Location");
		ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputFloat3("##Location", Location);
		ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted("Scale");
		ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputFloat3("##Scale", Scale);
		ImGui::EndTable();
	}
	ImGui::TextWrapped("Origin: first sample (corner). Rotation: 0 for heightfield collision. Scale must be positive.");
	ImGui::SeparatorText("Grid");
	if (ImGui::BeginTable("GridFields", 2, ImGuiTableFlags_SizingStretchProp))
	{
		ImGui::TableSetupColumn("Name", 0, 0.46f); ImGui::TableSetupColumn("Value", 0, 0.54f);
		ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextWrapped("Section quads");
		ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::Combo("##SectionQuads", &SizeIndex, "7\0" "15\0" "31\0" "63\0" "127\0" "255\0");
		ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextWrapped("Sections per component");
		ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN);
		ImGui::Combo("##Sections", &SubsectionIndex, "1 x 1\0" "2 x 2\0");
		ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextWrapped("Components X / Y");
		ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-FLT_MIN); ImGui::InputInt2("##Counts", Counts);
		ImGui::EndTable();
	}
	const int64 Q = GetConfig().GetComponentSizeQuads();
	ImGui::Text("Resolution: %lld x %lld", Q * Counts[0] + 1, Q * Counts[1] + 1);
	ImGui::Text("Total components: %lld", int64(Counts[0]) * Counts[1]);
	ImGui::Text("World size: %.1f x %.1f", double(Q * Counts[0]) * Scale[0], double(Q * Counts[1]) * Scale[1]);
	ImGui::TextDisabled("Limits: 4194304 samples, 1024 components.");
	ImGui::Checkbox("Preview component grid", &bPreview);
	int32 X = 0, Y = 0;
	const bool bValid = GetSize(X, Y);
	if (!bValid) ImGui::TextWrapped("Invalid grid, transform, or resolution mismatch. Import requires an exact fit.");
	ImGui::BeginDisabled(!bValid);
	if (ImGui::Button(bImportMode ? "Import Landscape" : "Create Landscape")) CreateLandscape();
	ImGui::EndDisabled();
	if (ImGui::CollapsingHeader("Debug"))
	{
		ImGui::BeginDisabled(bImportMode);
		ImGui::Combo("Height pattern", &HeightPattern, "Flat\0Slope\0Hills\0");
		ImGui::EndDisabled();
		ImGui::SliderInt("Forced LOD", &ForcedLOD, -1, 7);
		ImGui::TextDisabled("-1: automatic distance selection");
		ImGui::Checkbox("Alternate LOD 0 / coarsest", &bMixedLOD);
		if (ImGui::Button("Apply LOD to Existing Landscapes"))
			for (auto* Level : GetWorld()->GetLevels())
				for (auto* A : Level->GetActors())
					if (auto* L = Cast<ALandscapeProxy>(A))
					{
						int32 Index = 0;
						for (auto* C : L->GetLandscapeComponents())
							C->SetForcedLOD(bMixedLOD ? ((Index++ % 2) ? L->GetGridConfig().GetNumLODs() - 1 : 0) : ForcedLOD);
					}
	}
	ImGui::EndDisabled();
	if (!bEnabled) ImGui::TextWrapped("Landscape creation is available in the editor world outside Play mode.");
	if (!Status.empty()) ImGui::TextWrapped("%s", Status.c_str());
	ImGui::End();
}

namespace
{
	ALandscapeProxy* FindStrokeTerrain(UWorld* World, uint32 Id)
	{
		if (!World || !Id) return nullptr;
		for (ULevel* Level : World->GetLevels())
			for (AActor* Actor : Level->GetActors())
				if (auto* Terrain = Cast<ALandscapeProxy>(Actor); Terrain && Terrain->GetUUID() == Id)
					return Terrain;
		return nullptr;
	}
}

void FLandscapeEditorPanel::UpdateBrush(const FRay* Ray, bool bPressed, bool bDown, bool bInvert, float DeltaTime)
{
	bBrushHit = false;
	if (!IsOpen() || !CanEdit || !CanEdit() || EditMode == 0)
	{
		StrokeHeight = {};
		StrokePaint.Reset();
		StrokeActor = 0;
		StrokeWorld = nullptr;
		RampActor = 0;
		RampWorld = nullptr;
		return;
	}
	if (!bDown) FinishBrush();
	UWorld* World = GetWorld ? GetWorld() : nullptr;
	if (!Ray || !World) return;

	ALandscapeProxy* HitTerrain = nullptr;
	float T = FLT_MAX;
	for (ULevel* Level : World->GetLevels())
	{
		for (AActor* Actor : Level->GetActors())
		{
			auto* Terrain = Cast<ALandscapeProxy>(Actor);
			if (!Terrain || (StrokeActor && (World != StrokeWorld || Terrain->GetUUID() != StrokeActor))) continue;
			for (ULandscapeComponent* Component : Terrain->GetLandscapeComponents())
			{
				const FRay LocalRay = ToLocalRay(*Ray, Component->GetWorldMatrix());
				if (Component->LineTraceComponentForPickingLocal(LocalRay, T))
					HitTerrain = Terrain;
			}
		}
	}
	if (!HitTerrain) return;
	bBrushHit = true;
	BrushHit = Ray->PointAt(T);
	const FVector Local = HitTerrain->GetRootComponent()->GetWorldMatrix().Inverse().TransformPosition(BrushHit);
	if (EditMode == 1 && BrushTool == 7)
	{
		if (!bPressed) return;
		auto Data = HitTerrain->GetHeightfieldData();
		const bool bAlongX = MirrorDirection < 2;
		const int32 Axis = int32(std::lround(bAlongX ? Local.X : Local.Y));
		const int32 Limit = bAlongX ? Data.SizeX : Data.SizeY;
		for (int32 Y = 0; Y < Data.SizeY; ++Y)
			for (int32 X = 0; X < Data.SizeX; ++X)
			{
				const int32 At = bAlongX ? X : Y, From = 2 * Axis - At;
				if (From < 0 || From >= Limit || ((MirrorDirection & 1) ? At >= Axis : At <= Axis)) continue;
				Data.Heights[Y * Data.SizeX + X] = Data.GetRawHeight(bAlongX ? From : X, bAlongX ? Y : From);
			}
		const bool bApplied = HitTerrain->ApplyHeightfieldEdit(Data, 0, 0, Data.SizeX - 1, Data.SizeY - 1);
		Status = bApplied ? "Terrain mirrored. Save the scene to keep it." : "Could not mirror the terrain.";
		if (bApplied && OnBrushApplied) OnBrushApplied();
		return;
	}
	if (EditMode == 1 && BrushTool == 4)
	{
		if (!bPressed) return;
		if (RampWorld != World || RampActor != HitTerrain->GetUUID())
		{
			RampWorld = World;
			RampActor = HitTerrain->GetUUID();
			RampStart = Local;
			Status = "Choose the other end of the ramp.";
			return;
		}
		RampActor = 0;
		const FVector Scale = HitTerrain->GetRootComponent()->GetWorldScale3D();
		const float DX = (Local.X - RampStart.X) * Scale.X, DY = (Local.Y - RampStart.Y) * Scale.Y;
		const float LengthSquared = DX * DX + DY * DY;
		if (LengthSquared < 1.0f) return;
		auto Data = HitTerrain->GetHeightfieldData();
		const float Radius = RampWidth * 0.5f;
		const int32 MinX = std::max(0, int32(std::floor(std::min(Local.X, RampStart.X) - Radius / Scale.X)));
		const int32 MinY = std::max(0, int32(std::floor(std::min(Local.Y, RampStart.Y) - Radius / Scale.Y)));
		const int32 MaxX = std::min(Data.SizeX - 1, int32(std::ceil(std::max(Local.X, RampStart.X) + Radius / Scale.X)));
		const int32 MaxY = std::min(Data.SizeY - 1, int32(std::ceil(std::max(Local.Y, RampStart.Y) + Radius / Scale.Y)));
		for (int32 Y = MinY; Y <= MaxY; ++Y)
			for (int32 X = MinX; X <= MaxX; ++X)
			{
				const float PX = (X - RampStart.X) * Scale.X, PY = (Y - RampStart.Y) * Scale.Y;
				const float Along = (PX * DX + PY * DY) / LengthSquared;
				if (Along < 0.0f || Along > 1.0f) continue;
				const float Distance = std::hypot(PX - Along * DX, PY - Along * DY);
				const float Blend = std::clamp((Radius - Distance) / std::max(1.0f, Radius * BrushFalloff), 0.0f, 1.0f);
				const float Target = 32768.0f + 128.0f * (RampStart.Z + Along * (Local.Z - RampStart.Z));
				uint16& Sample = Data.Heights[Y * Data.SizeX + X];
				Sample = uint16(std::clamp(std::lround(Sample + (Target - Sample) * Blend), 0l, 65535l));
			}
		const bool bApplied = HitTerrain->ApplyHeightfieldEdit(Data, MinX, MinY, MaxX, MaxY);
		Status = bApplied ? "Ramp applied. Save the scene to keep it." : "Could not apply the ramp.";
		if (bApplied && OnBrushApplied) OnBrushApplied();
		return;
	}

	if (bPressed)
	{
		Status.clear();
		if (EditMode == 2 && !BeginPaint(*HitTerrain))
		{
			Status = "Could not read the assigned SplatMap. Use an RGBA PNG.";
			return;
		}
		StrokeActor = HitTerrain->GetUUID();
		StrokeWorld = World;
		bBrushChanged = false;
		BrushPreviewTime = EditMode == 2 ? 0.065f : 0.0f;
		EditMinX = EditMinY = INT_MAX;
		EditMaxX = EditMaxY = -1;
		const auto& Source = HitTerrain->GetHeightfieldData();
		if (EditMode == 1)
		{
			StrokeHeight = Source;
			FlattenHeight = Source.GetRawHeight(std::clamp(int32(std::lround(Local.X)), 0, Source.SizeX - 1),
				std::clamp(int32(std::lround(Local.Y)), 0, Source.SizeY - 1));
		}
		else
		{
			const float V = Local.Y / (Source.SizeY - 1);
			const int32 X = std::clamp(int32(std::lround(Local.X / (Source.SizeX - 1) * (PaintWidth - 1))), 0, PaintWidth - 1);
			const int32 Y = std::clamp(int32(std::lround((HitTerrain->IsSplatVFlipped() ? 1 - V : V) * (PaintHeight - 1))), 0, PaintHeight - 1);
			for (int32 C = 0; C < 4; ++C) FlattenPaint[C] = StrokePaint[(Y * PaintWidth + X) * 4 + C] / 255.0f;
		}
		LastDab = Local;
	}
	if (!bDown || !StrokeActor) return;
	const FVector Scale = HitTerrain->GetRootComponent()->GetWorldScale3D();
	const float Distance = std::hypot((Local.X - LastDab.X) * Scale.X, (Local.Y - LastDab.Y) * Scale.Y);
	if (bPressed || bApplyWithoutMoving || Distance >= 0.5f)
	{
		const int32 Steps = std::clamp(int32(std::ceil(Distance / (BrushRadius * 0.25f))), 1, 64);
		const float StepTime = std::clamp(DeltaTime, 1.0f / 120, 0.1f) / Steps;
		for (int32 I = 1; I <= Steps; ++I)
			Dab(*HitTerrain, LastDab + (Local - LastDab) * (float(I) / Steps), bInvert, StepTime);
		LastDab = Local;
	}
	// Batch dabs before uploading the mask or rebuilding heightfield collision.
	BrushPreviewTime += DeltaTime;
	if (bBrushChanged && BrushPreviewTime >= (EditMode == 2 ? 0.065f : 0.15f))
	{
		BrushPreviewTime = 0.0f;
		ApplyPendingBrush(*HitTerrain);
	}
}

void FLandscapeEditorPanel::Dab(ALandscapeProxy& Terrain, const FVector& Local, bool bInvert, float DeltaTime)
{
	const bool bPaint = EditMode == 2;
	const auto& Source = Terrain.GetHeightfieldData();
	const int32 Width = bPaint ? PaintWidth : Source.SizeX, Height = bPaint ? PaintHeight : Source.SizeY;
	const FVector Scale = Terrain.GetRootComponent()->GetWorldScale3D();
	const float CellX = Scale.X * (Source.SizeX - 1) / (Width - 1);
	const float CellY = Scale.Y * (Source.SizeY - 1) / (Height - 1);
	const float CenterX = Local.X * Scale.X / CellX;
	float CenterY = Local.Y * Scale.Y / CellY;
	if (bPaint && Terrain.IsSplatVFlipped()) CenterY = Height - 1 - CenterY;
	const int32 MinX = std::max(0, int32(std::floor(CenterX - BrushRadius / CellX)));
	const int32 MaxX = std::min(Width - 1, int32(std::ceil(CenterX + BrushRadius / CellX)));
	const int32 MinY = std::max(0, int32(std::floor(CenterY - BrushRadius / CellY)));
	const int32 MaxY = std::min(Height - 1, int32(std::ceil(CenterY + BrushRadius / CellY)));
	const int32 Tool = bPaint ? PaintTool : BrushTool;
	const float Direction = (bInvert || (!bPaint && Tool == 8)) ? -1.0f : 1.0f;
	const auto Weight = [&](int32 X, int32 Y)
	{
		const float DX = std::abs((X - CenterX) * CellX), DY = std::abs((Y - CenterY) * CellY);
		const float D = (BrushShape == 1 ? std::max(DX, DY) : std::hypot(DX, DY)) / BrushRadius;
		const float Edge = std::clamp((1.0f - D) / std::max(0.001f, BrushFalloff), 0.0f, 1.0f);
		if (FalloffProfile == 1) return Edge;
		if (FalloffProfile == 2) return std::sqrt(Edge * (2.0f - Edge));
		if (FalloffProfile == 3) return Edge * Edge;
		return Edge * Edge * (3.0f - 2.0f * Edge);
	};
	if (!bPaint && (Tool == 5 || Tool == 6))
	{
		const int32 W = MaxX - MinX + 1, H = MaxY - MinY + 1;
		if (W < 2 || H < 2 || BrushStrength <= 0) return;
		struct FCell { float Ground, Water, Sediment, Weight; };
		std::vector<FCell> Cells(W * H);
		for (int32 Y = 0; Y < H; ++Y)
			for (int32 X = 0; X < W; ++X)
			{
				const float Falloff = Weight(MinX + X, MinY + Y);
				Cells[Y * W + X] = {float(StrokeHeight.GetRawHeight(MinX + X, MinY + Y)), HydroRain * Falloff, 0.0f, Falloff};
			}
		const bool bHydro = Tool == 6;
		const int32 Iterations = std::clamp(120000 / (W * H), 1, bHydro ? 12 : 6);
		constexpr int32 NeighborX[] = {-1, 1, 0, 0}, NeighborY[] = {0, 0, -1, 1};
		for (int32 Iteration = 0; Iteration < Iterations; ++Iteration)
		{
			for (int32 I = 0; I < W * H; ++I)
			{
				const int32 Index = Iteration & 1 ? W * H - 1 - I : I;
				FCell& Cell = Cells[Index];
				if (Cell.Weight <= 0) continue;
				const auto Surface = [bHydro](const FCell& C) { return C.Ground + (bHydro ? C.Water : 0.0f); };
				FCell* Low = nullptr;
				float Drop = bHydro ? 0.0f : ErosionThreshold;
				for (int32 N = 0; N < 4; ++N)
				{
					const int32 X = Index % W + NeighborX[N], Y = Index / W + NeighborY[N];
					if (X < 0 || X >= W || Y < 0 || Y >= H) continue;
					FCell& Neighbor = Cells[Y * W + X];
					const float Difference = Surface(Cell) - Surface(Neighbor);
					if (Neighbor.Weight > 0 && Difference > Drop) { Low = &Neighbor; Drop = Difference; }
				}
				if (!Low) continue;
				if (!bHydro)
				{
					const float Transfer = std::min((Drop - ErosionThreshold) * 0.25f, 16.0f);
					Cell.Ground -= Transfer; Low->Ground += Transfer;
				}
				else if (Cell.Water > 0.001f)
				{
					const float Dissolved = std::min(Cell.Water * 0.08f, std::max(0.0f, Cell.Water * 0.3f - Cell.Sediment));
					Cell.Ground -= Dissolved; Cell.Sediment += Dissolved;
					const float Water = std::min(Cell.Water, Drop * 0.35f);
					const float Sediment = Cell.Sediment * Water / Cell.Water;
					Cell.Water -= Water; Low->Water += Water;
					Cell.Sediment -= Sediment; Low->Sediment += Sediment;
				}
			}
			if (bHydro)
				for (FCell& Cell : Cells)
				{
					Cell.Water *= 0.96f;
					const float Deposited = std::max(0.0f, Cell.Sediment - Cell.Water * 0.3f);
					Cell.Sediment -= Deposited; Cell.Ground += Deposited;
				}
		}
		for (int32 Y = 0; Y < H; ++Y)
			for (int32 X = 0; X < W; ++X)
			{
				const FCell& Cell = Cells[Y * W + X];
				uint16& Sample = StrokeHeight.Heights[(MinY + Y) * Width + MinX + X];
				const float Blend = std::min(1.0f, Cell.Weight * BrushStrength * DeltaTime * 16.0f);
				const uint16 Next = uint16(std::clamp(std::lround(Sample + (Cell.Ground + Cell.Sediment - Sample) * Blend), 0l, 65535l));
				bBrushChanged |= Next != Sample;
				Sample = Next;
			}
		EditMinX = std::min(EditMinX, MinX); EditMinY = std::min(EditMinY, MinY);
		EditMaxX = std::max(EditMaxX, MaxX); EditMaxY = std::max(EditMaxY, MaxY);
		return;
	}
	for (int32 Y = MinY; Y <= MaxY; ++Y)
	{
		for (int32 X = MinX; X <= MaxX; ++X)
		{
			const float Amount = Weight(X, Y) * BrushStrength * DeltaTime;
			if (Amount <= 0) continue;
			const int32 I = Y * Width + X;
			const int32 L = std::max(0, X - 1), R = std::min(Width - 1, X + 1);
			const int32 U = std::max(0, Y - 1), B = std::min(Height - 1, Y + 1);
			const float Noise = std::sin(X * 0.197f + Y * 0.113f) * std::cos(Y * 0.231f - X * 0.081f);
			if (!bPaint)
			{
				const float Old = StrokeHeight.Heights[I];
				float Value = Old + Direction * Amount * 768.0f;
				if (Tool == 1)
				{
					const float Mean = (Source.GetRawHeight(L, Y) + Source.GetRawHeight(R, Y) +
						Source.GetRawHeight(X, U) + Source.GetRawHeight(X, B)) * 0.25f;
					Value = Old + (Mean - Old) * std::min(1.0f, Amount * 12);
				}
				else if (Tool == 2) Value = Old + (FlattenHeight - Old) * std::min(1.0f, Amount * 12);
				else if (Tool == 3) Value = Old + Direction * Noise * Amount * 768;
				const uint16 NewHeight = uint16(std::clamp(std::lround(Value), 0l, 65535l));
				if (NewHeight == StrokeHeight.Heights[I]) continue;
				StrokeHeight.Heights[I] = NewHeight;
			}
			else
			{
				uint8* Pixel = &StrokePaint[I * 4];
				const float Old = Pixel[PaintLayer] / 255.0f;
				float Target = Old + Direction * Amount * 4;
				if (Tool == 1)
				{
					const float Mean = (StrokePaint[(Y * Width + L) * 4 + PaintLayer] +
						StrokePaint[(Y * Width + R) * 4 + PaintLayer] + StrokePaint[(U * Width + X) * 4 + PaintLayer] +
						StrokePaint[(B * Width + X) * 4 + PaintLayer]) / 1020.0f;
					Target = Old + (Mean - Old) * std::min(1.0f, Amount * 12);
				}
				else if (Tool == 2) Target = Old + (FlattenPaint[PaintLayer] - Old) * std::min(1.0f, Amount * 12);
				else if (Tool == 3) Target = Old + Direction * Noise * Amount * 4;
				const int32 NewWeight = int32(std::lround(std::clamp(Target, 0.0f, 1.0f) * 255));
				if (NewWeight == Pixel[PaintLayer]) continue;
				int32 Sum = 0, Largest = PaintLayer == 0 ? 1 : 0, Assigned = 0;
				for (int32 C = 0; C < 4; ++C)
					if (C != PaintLayer) { Sum += Pixel[C]; if (Pixel[C] > Pixel[Largest]) Largest = C; }
				for (int32 C = 0; C < 4; ++C)
				{
					if (C == PaintLayer) continue;
					Pixel[C] = uint8(Sum > 0 ? Pixel[C] * (255 - NewWeight) / Sum : 0);
					Assigned += Pixel[C];
				}
				Pixel[Largest] += uint8(255 - NewWeight - Assigned);
				Pixel[PaintLayer] = uint8(NewWeight);
			}
			bBrushChanged = true;
			EditMinX = std::min(EditMinX, X); EditMinY = std::min(EditMinY, Y);
			EditMaxX = std::max(EditMaxX, X); EditMaxY = std::max(EditMaxY, Y);
		}
	}
}

bool FLandscapeEditorPanel::BeginPaint(ALandscapeProxy& Terrain)
{
	const FImageData& Painted = Terrain.GetPaintedSplat();
	if (Painted.IsValid())
	{
		PaintWidth = int32(Painted.Width);
		PaintHeight = int32(Painted.Height);
		StrokePaint = Painted.Pixels;
		return true;
	}
	const auto& Grid = Terrain.GetHeightfieldData();
	if (UTexture2D* Texture = Terrain.GetSplatMap())
	{
		FImageData Image = ImageLoader::LoadAuto(FAssetUtils::ResolveAssetFilePath(Texture->GetPath()));
		if (!Image.IsValid() || Image.Format != DXGI_FORMAT_R8G8B8A8_UNORM || Image.Width < 2 || Image.Height < 2 ||
		    uint64(Image.Width) * Image.Height > ALandscapeProxy::MaxSamples || Image.GetRowPitch() != Image.Width * 4)
			return false;
		PaintWidth = int32(Image.Width); PaintHeight = int32(Image.Height);
		StrokePaint = std::move(Image.Pixels);
		return true;
	}
	PaintWidth = Grid.SizeX; PaintHeight = Grid.SizeY;
	StrokePaint.SetNum(PaintWidth * PaintHeight * 4);
	for (int32 I = 0; I < StrokePaint.Num(); ++I) StrokePaint[I] = I % 4 == 0 ? 255 : 0;
	return true;
}

bool FLandscapeEditorPanel::ApplyPendingBrush(ALandscapeProxy& Terrain)
{
	const bool bApplied = EditMode == 2 ? Terrain.ApplySplatPaint(PaintWidth, PaintHeight, StrokePaint) :
		Terrain.ApplyHeightfieldEdit(StrokeHeight, EditMinX, EditMinY, EditMaxX, EditMaxY);
	if (bApplied)
	{
		bBrushChanged = false;
		EditMinX = EditMinY = INT_MAX;
		EditMaxX = EditMaxY = -1;
		if (OnBrushApplied) OnBrushApplied();
	}
	return bApplied;
}

void FLandscapeEditorPanel::FinishBrush()
{
	if (bBrushChanged && StrokeActor && GetWorld && GetWorld() == StrokeWorld)
	{
		if (auto* Terrain = FindStrokeTerrain(GetWorld ? GetWorld() : nullptr, StrokeActor))
		{
			const bool bApplied = ApplyPendingBrush(*Terrain);
			Status = bApplied ? "Stroke applied. Save the scene to keep it." : "Could not apply the brush stroke.";
		}
	}
	bBrushChanged = false;
	StrokeActor = 0;
	StrokeWorld = nullptr;
	StrokeHeight = {};
	StrokePaint.Reset();
}
