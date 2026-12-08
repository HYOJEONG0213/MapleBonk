#pragma once

#include <algorithm>
#include <cmath>

namespace SpringArmCollision
{
	// Interpolate distance on the newly swept ray, never a stale world-space endpoint.
	// Retraction must always win over smoothing, including a moving obstruction.
	inline float ResolveDistance(float Previous, float SafeDistance, float DeltaTime, float ReturnSpeed)
	{
		SafeDistance = std::max(0.0f, SafeDistance);
		if (Previous < 0.0f || SafeDistance <= Previous || ReturnSpeed <= 0.0f)
			return SafeDistance;
		const float Alpha = 1.0f - std::exp(-ReturnSpeed * std::max(0.0f, DeltaTime));
		return std::min(SafeDistance, Previous + (SafeDistance - Previous) * Alpha);
	}

	inline float PerspectiveProbeRadius(float NearZ, float VerticalFovRadians, float AspectRatio)
	{
		const float Near = std::max(0.0f, NearZ);
		const float HalfHeight = Near * std::tan(VerticalFovRadians * 0.5f);
		const float HalfWidth = HalfHeight * AspectRatio;
		return std::sqrt(Near * Near + HalfHeight * HalfHeight + HalfWidth * HalfWidth);
	}
}
