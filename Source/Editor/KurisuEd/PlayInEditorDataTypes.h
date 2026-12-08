#pragma once

#include "Core/Types.h"

// PIE를 어디에 띄울지 고른다. UE의 Play 버튼 옆 모드 선택에 해당한다.
enum class EPlayModeType : uint8
{
	InViewport,       // 선택한 패널 View에서 실행
	InEditorFloating, // 별도 OS 창에서 실행
};

enum class EPIEState : uint8
{
	Stopped,
	Playing,
	Paused,
	Simulating
};

// 에디터 뷰포트 안 PIE 화면의 비율 고정 프리셋. 0번은 고정하지 않고 뷰포트를 다 쓴다.
// 고른 값은 editor.ini에 인덱스로 저장하고, FGameViewportClient::SetConstrainedAspectRatio로 넘긴다.
struct FPIEAspectRatioPreset
{
	const char* Label;
	float AspectRatio; // 가로/세로. 0이면 고정하지 않음
};

inline constexpr FPIEAspectRatioPreset PIEAspectRatioPresets[] = {
    {"Free (Fill Viewport)", 0.0f},
    {"16:9", 16.0f / 9.0f},
    {"16:10", 16.0f / 10.0f},
    {"4:3", 4.0f / 3.0f},
    {"21:9", 21.0f / 9.0f},
    {"1:1", 1.0f},
    {"9:16 (Portrait)", 9.0f / 16.0f},
};
inline constexpr int32 PIEAspectRatioPresetCount =
    static_cast<int32>(sizeof(PIEAspectRatioPresets) / sizeof(PIEAspectRatioPresets[0]));

inline float GetPIEAspectRatioFromPreset(int32 PresetIndex)
{
	return PresetIndex > 0 && PresetIndex < PIEAspectRatioPresetCount ? PIEAspectRatioPresets[PresetIndex].AspectRatio : 0.0f;
}
