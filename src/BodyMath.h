#pragma once

#include "MathUtil.h"

// What posing a body needs on top of MathUtil: directions, limits, twists.
namespace M
{
	using RE::NiMatrix3;
	using RE::NiPoint3;

	using MathUtil::AxisAngle;
	using MathUtil::Clamp01;
	using MathUtil::Column;
	using MathUtil::FromColumns;
	using MathUtil::Lerp;
	using MathUtil::Normalized;
	using MathUtil::Quat;
	using MathUtil::Slerp;
	using MathUtil::Smooth;
	using MathUtil::ToMatrix;
	using MathUtil::ToQuat;

	inline constexpr float kPi = std::numbers::pi_v<float>;
	inline constexpr float kDegrees = kPi / 180.0f;

	inline float Dot(const NiPoint3& a, const NiPoint3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline NiPoint3 Cross(const NiPoint3& a, const NiPoint3& b)
	{
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}

	inline float Length(const NiPoint3& a) { return std::sqrt(Dot(a, a)); }

	// part of a perpendicular to the unit vector a_axis
	inline NiPoint3 Perpendicular(const NiPoint3& a, const NiPoint3& a_axis) { return a - a_axis * Dot(a, a_axis); }

	inline NiMatrix3 Identity() { return FromColumns({ 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }); }

	// smallest rotation turning the direction a into the direction b
	inline NiMatrix3 Between(const NiPoint3& a_from, const NiPoint3& a_to)
	{
		const NiPoint3 a = Normalized(a_from);
		const NiPoint3 b = Normalized(a_to);
		const NiPoint3 axis = Cross(a, b);
		const float    sine = Length(axis);
		const float    cosine = std::clamp(Dot(a, b), -1.0f, 1.0f);
		if (sine < 1e-6f) {
			if (cosine > 0.0f) {
				return Identity();
			}
			NiPoint3 other = std::abs(a.x) < 0.9f ? NiPoint3{ 1, 0, 0 } : NiPoint3{ 0, 1, 0 };
			return AxisAngle(Normalized(Cross(a, other)), kPi);
		}
		return AxisAngle(axis * (1.0f / sine), std::atan2(sine, cosine));
	}

	// orthonormal frame: x = a, y = b made perpendicular to a, z = x * y
	inline NiMatrix3 Frame(const NiPoint3& a, const NiPoint3& b)
	{
		const NiPoint3 x = Normalized(a);
		NiPoint3       y = Perpendicular(b, x);
		if (Length(y) < 1e-5f) {
			y = Perpendicular(std::abs(x.z) < 0.9f ? NiPoint3{ 0, 0, 1 } : NiPoint3{ 1, 0, 0 }, x);
		}
		y = Normalized(y);
		return FromColumns(x, y, Cross(x, y));
	}

	// rotation that turns the local directions a, b into the world directions a, b (a exactly, b as close as it can)
	inline NiMatrix3 Align(const NiPoint3& a_localA, const NiPoint3& a_localB, const NiPoint3& a_worldA, const NiPoint3& a_worldB)
	{
		return Frame(a_worldA, a_worldB) * Frame(a_localA, a_localB).Transpose();
	}

	// rotation angle of a rotation matrix (0..pi)
	inline float Angle(const NiMatrix3& r)
	{
		const float trace = r.entry[0][0] + r.entry[1][1] + r.entry[2][2];
		return std::acos(std::clamp((trace - 1.0f) * 0.5f, -1.0f, 1.0f));
	}

	// the same rotation, but at most a_max radians
	inline NiMatrix3 Limit(const NiMatrix3& r, float a_max)
	{
		const float angle = Angle(r);
		return angle > a_max ? Slerp(Identity(), r, a_max / angle) : r;
	}

	// twist part (radians) of the rotation r about the unit vector a_axis
	inline float Twist(const NiMatrix3& r, const NiPoint3& a_axis)
	{
		const Quat q = ToQuat(r);
		float      along = q.x * a_axis.x + q.y * a_axis.y + q.z * a_axis.z;
		float      w = q.w;
		if (w < 0.0f) {
			w = -w;
			along = -along;
		}
		return 2.0f * std::atan2(along, w);
	}

	inline bool Same(const NiMatrix3& a, const NiMatrix3& b)
	{
		return std::memcmp(&a, &b, sizeof(NiMatrix3)) == 0;
	}
}
