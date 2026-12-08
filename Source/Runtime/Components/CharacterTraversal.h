#pragma once

#include <algorithm>
#include <cmath>

// Geometry rules shared by movement and the standalone traversal regression tests.
namespace CharacterTraversal
{
	inline constexpr float ContactTolerance = 0.3f; // cm

	inline float ClampAngle(float Angle)
	{
		return std::isfinite(Angle) ? std::clamp(Angle, 0.0f, 85.0f) : 0.0f;
	}

	inline bool SupportsJump(float NormalZ, float Angle)
	{
		constexpr float DegreesToRadians = 0.017453292519943295f;
		return NormalZ > 0.0f && NormalZ + 0.0001f >= std::cos(ClampAngle(Angle) * DegreesToRadians);
	}

	inline bool IsLowerContact(float ImpactZ, float CenterZ, float HalfHeight, float Radius)
	{
		return ImpactZ <= CenterZ - std::max(0.0f, HalfHeight - Radius) + ContactTolerance;
	}

	inline float FloorProbeExtension(float Radius, float ProbeRadius, float Angle)
	{
		constexpr float DegreesToRadians = 0.017453292519943295f;
		return std::max(0.0f, Radius - ProbeRadius) *
		    (1.0f / std::cos(ClampAngle(Angle) * DegreesToRadians) - 1.0f);
	}

	// A slope projection can turn horizontal displacement into extra height. Scale the
	// entire slide to keep it tangent while spending at most the existing upward budget.
	inline float AirSlideScale(float SlideZ, float RemainingDeltaZ)
	{
		const float MaxRise = std::max(0.0f, RemainingDeltaZ);
		return SlideZ > MaxRise ? MaxRise / SlideZ : 1.0f;
	}
}
