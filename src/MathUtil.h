#pragma once

// Small vector / rotation helpers on top of NiPoint3 / NiMatrix3.
// Rotation matrices map local vectors to parent / world vectors: world = R * local (column vectors).
namespace MathUtil
{
	using RE::NiMatrix3;
	using RE::NiPoint3;
	using RE::NiTransform;

	inline float Clamp01(float a_value) { return std::clamp(a_value, 0.0f, 1.0f); }

	// 0..1 -> 0..1, eased at both ends
	inline float Smooth(float a_t)
	{
		const float t = Clamp01(a_t);
		return t * t * (3.0f - 2.0f * t);
	}

	// slower at both ends than Smooth (no speed and no acceleration at the start and the end): camera moves
	inline float Smoother(float a_t)
	{
		const float t = Clamp01(a_t);
		return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
	}

	// A value on its way to another in a given time, eased at both ends (from rest: Smoother). Sent somewhere else half way it
	// goes on with the speed and the change of speed it has: no jerk.
	class Glide
	{
	public:
		float x{ 0.0f };

		void Set(float a_x)
		{
			*this = {};
			x = to = a_x;
		}
		void Go(float a_to, float a_time)
		{
			const float T = std::max(a_time, 0.05f);
			const float h = a_to - x;
			c = { x, v, a * 0.5f, (20.0f * h - 12.0f * v * T - 3.0f * a * T * T) / (2.0f * T * T * T),
				(-30.0f * h + 16.0f * v * T + 3.0f * a * T * T) / (2.0f * T * T * T * T),
				(12.0f * h - 6.0f * v * T - a * T * T) / (2.0f * T * T * T * T * T) };
			t = 0.0f;
			time = T;
			to = a_to;
			moving = true;
		}
		void Step(float a_delta)
		{
			if (!moving) {
				return;
			}
			t += a_delta;
			if (t >= time) {
				Set(to);
				return;
			}
			x = c[0] + t * (c[1] + t * (c[2] + t * (c[3] + t * (c[4] + t * c[5]))));
			v = c[1] + t * (2.0f * c[2] + t * (3.0f * c[3] + t * (4.0f * c[4] + t * 5.0f * c[5])));
			a = 2.0f * c[2] + t * (6.0f * c[3] + t * (12.0f * c[4] + t * 20.0f * c[5]));
		}
		bool  Moving() const { return moving; }
		float To() const { return to; }

	private:
		std::array<float, 6> c{};
		float                v{ 0.0f };
		float                a{ 0.0f };
		float                t{ 0.0f };
		float                time{ 0.0f };
		float                to{ 0.0f };
		bool                 moving{ false };
	};

	// a_x where it is above 0, 0 where it is below, without a corner between the two (a_soft: how wide the bend is)
	inline float Above(float a_x, float a_soft) { return a_x > 10.0f * a_soft ? a_x : a_soft * std::log1p(std::exp(a_x / a_soft)); }

	// follows a point like a damped spring: no jerk when the point jumps (a_rate: about two of its times a second behind)
	inline void Follow(NiPoint3& a_at, NiPoint3& a_speed, const NiPoint3& a_target, float a_rate, float a_delta)
	{
		const NiPoint3 off = a_at - a_target;
		const NiPoint3 step = (a_speed + off * a_rate) * a_delta;
		const float    left = std::exp(-a_rate * a_delta);
		a_at = a_target + (off + step) * left;
		a_speed = (a_speed - step * a_rate) * left;
	}

	inline NiPoint3 Lerp(const NiPoint3& a_from, const NiPoint3& a_to, float a_t) { return a_from + (a_to - a_from) * a_t; }

	inline NiPoint3 Normalized(const NiPoint3& a_vector, const NiPoint3& a_fallback = { 0.0f, 0.0f, 1.0f })
	{
		const float length = a_vector.Length();
		return length > 1e-5f ? a_vector / length : a_fallback;
	}

	// matrix with the given vectors as columns
	inline NiMatrix3 FromColumns(const NiPoint3& a_x, const NiPoint3& a_y, const NiPoint3& a_z)
	{
		NiMatrix3 m;
		for (int row = 0; row < 3; ++row) {
			m.entry[row][0] = a_x[row];
			m.entry[row][1] = a_y[row];
			m.entry[row][2] = a_z[row];
		}
		return m;
	}

	inline NiPoint3 Column(const NiMatrix3& a_matrix, int a_column)
	{
		return { a_matrix.entry[0][a_column], a_matrix.entry[1][a_column], a_matrix.entry[2][a_column] };
	}

	// rotation by a_angle radians around a unit axis (right hand rule)
	inline NiMatrix3 AxisAngle(const NiPoint3& a_axis, float a_angle)
	{
		const float c = std::cos(a_angle);
		const float s = std::sin(a_angle);
		const float t = 1.0f - c;
		const float x = a_axis.x, y = a_axis.y, z = a_axis.z;
		NiMatrix3   m;
		m.entry[0][0] = t * x * x + c;
		m.entry[0][1] = t * x * y - s * z;
		m.entry[0][2] = t * x * z + s * y;
		m.entry[1][0] = t * x * y + s * z;
		m.entry[1][1] = t * y * y + c;
		m.entry[1][2] = t * y * z - s * x;
		m.entry[2][0] = t * x * z - s * y;
		m.entry[2][1] = t * y * z + s * x;
		m.entry[2][2] = t * z * z + c;
		return m;
	}

	struct Quat
	{
		float w{ 1.0f }, x{ 0.0f }, y{ 0.0f }, z{ 0.0f };
	};

	inline Quat ToQuat(const NiMatrix3& a_m)
	{
		const auto& e = a_m.entry;
		Quat        q;
		const float trace = e[0][0] + e[1][1] + e[2][2];
		if (trace > 0.0f) {
			const float s = std::sqrt(trace + 1.0f) * 2.0f;
			q = { 0.25f * s, (e[2][1] - e[1][2]) / s, (e[0][2] - e[2][0]) / s, (e[1][0] - e[0][1]) / s };
		} else if (e[0][0] > e[1][1] && e[0][0] > e[2][2]) {
			const float s = std::sqrt(1.0f + e[0][0] - e[1][1] - e[2][2]) * 2.0f;
			q = { (e[2][1] - e[1][2]) / s, 0.25f * s, (e[0][1] + e[1][0]) / s, (e[0][2] + e[2][0]) / s };
		} else if (e[1][1] > e[2][2]) {
			const float s = std::sqrt(1.0f + e[1][1] - e[0][0] - e[2][2]) * 2.0f;
			q = { (e[0][2] - e[2][0]) / s, (e[0][1] + e[1][0]) / s, 0.25f * s, (e[1][2] + e[2][1]) / s };
		} else {
			const float s = std::sqrt(1.0f + e[2][2] - e[0][0] - e[1][1]) * 2.0f;
			q = { (e[1][0] - e[0][1]) / s, (e[0][2] + e[2][0]) / s, (e[1][2] + e[2][1]) / s, 0.25f * s };
		}
		return q;
	}

	// (of any length)
	inline NiMatrix3 ToMatrix(const Quat& a_q)
	{
		const float length = std::sqrt(a_q.w * a_q.w + a_q.x * a_q.x + a_q.y * a_q.y + a_q.z * a_q.z);
		const float one = length > 1e-8f ? 1.0f / length : 1.0f;
		const float w = a_q.w * one, x = a_q.x * one, y = a_q.y * one, z = a_q.z * one;
		NiMatrix3   m;
		m.entry[0][0] = 1.0f - 2.0f * (y * y + z * z);
		m.entry[0][1] = 2.0f * (x * y - z * w);
		m.entry[0][2] = 2.0f * (x * z + y * w);
		m.entry[1][0] = 2.0f * (x * y + z * w);
		m.entry[1][1] = 1.0f - 2.0f * (x * x + z * z);
		m.entry[1][2] = 2.0f * (y * z - x * w);
		m.entry[2][0] = 2.0f * (x * z - y * w);
		m.entry[2][1] = 2.0f * (y * z + x * w);
		m.entry[2][2] = 1.0f - 2.0f * (x * x + y * y);
		return m;
	}

	inline Quat Slerp(Quat a_from, const Quat& a_to, float a_t)
	{
		float cosine = a_from.w * a_to.w + a_from.x * a_to.x + a_from.y * a_to.y + a_from.z * a_to.z;
		if (cosine < 0.0f) {
			a_from = { -a_from.w, -a_from.x, -a_from.y, -a_from.z };
			cosine = -cosine;
		}
		float k0 = 1.0f - a_t;
		float k1 = a_t;
		if (cosine < 0.9995f) {
			const float angle = std::acos(cosine);
			const float s = std::sin(angle);
			k0 = std::sin((1.0f - a_t) * angle) / s;
			k1 = std::sin(a_t * angle) / s;
		}
		return { k0 * a_from.w + k1 * a_to.w, k0 * a_from.x + k1 * a_to.x, k0 * a_from.y + k1 * a_to.y, k0 * a_from.z + k1 * a_to.z };
	}

	inline NiMatrix3 Slerp(const NiMatrix3& a_from, const NiMatrix3& a_to, float a_t)
	{
		if (a_t <= 0.0f) {
			return a_from;
		}
		if (a_t >= 1.0f) {
			return a_to;
		}
		return ToMatrix(Slerp(ToQuat(a_from), ToQuat(a_to), a_t));
	}

	// How far up a point has to go to lie on a thigh (hip joint to knee, as thick as a_radius) it is in; nothing beside it or
	// at the hip, where a hand goes to the pocket
	inline float LiftOver(const NiPoint3& a_point, const NiPoint3& a_hip, const NiPoint3& a_knee, float a_radius)
	{
		const NiPoint3 along = a_knee - a_hip;
		const float    length = along.Length();
		if (length < 1.0f) {
			return 0.0f;
		}
		const NiPoint3 axis = along / length;
		const NiPoint3 up = NiPoint3{ 0.0f, 0.0f, 1.0f } - axis * axis.z;
		const float    steep = up.Length();
		if (steep < 0.5f) {
			return 0.0f;  // (the thigh hangs down or stands up)
		}
		const NiPoint3 off = a_point - a_hip;
		const float    at = off.Dot(axis) / length;
		const float    high = off.Dot(up / steep);
		const float    side = off.Dot(axis.Cross(up / steep));
		if (at <= 0.0f || at >= 1.15f || std::abs(side) >= a_radius || high < -1.5f * a_radius) {
			return 0.0f;
		}
		const float ends = Smooth(at / 0.2f) * Smooth((1.15f - at) / 0.15f);
		return std::max(std::sqrt(a_radius * a_radius - side * side) - high, 0.0f) / steep * ends;
	}

	// a hand lying on a thigh: where its palm is, how the hand bone is turned (+z the fingers, -y out of the palm). a_tilt
	// (radians): the palm rolled to the left as you sit
	inline std::pair<NiPoint3, NiMatrix3> RestOn(const NiPoint3& a_hip, const NiPoint3& a_knee, float a_radius, float a_tilt)
	{
		const NiPoint3 axis = Normalized(a_knee - a_hip, { 0.0f, 1.0f, 0.0f });
		const NiPoint3 above = Normalized(NiPoint3{ 0.0f, 0.0f, 1.0f } - axis * axis.z);
		const NiPoint3 up = above * std::cos(a_tilt) + axis.Cross(above) * -std::sin(a_tilt);
		return { Lerp(a_hip, a_knee, 0.55f) + up * a_radius, FromColumns(up.Cross(axis), up, axis) };
	}

	// the angles of a reference (the game's: turned about Z first) that make a rotation
	inline NiPoint3 AnglesOf(const NiMatrix3& a_m)
	{
		const float x = std::asin(std::clamp(-a_m.entry[2][1], -1.0f, 1.0f));
		if (std::abs(std::cos(x)) > 1e-4f) {
			return { x, std::atan2(a_m.entry[2][0], a_m.entry[2][2]), std::atan2(a_m.entry[0][1], a_m.entry[1][1]) };
		}
		return { x, 0.0f, std::atan2(-a_m.entry[1][0], a_m.entry[0][0]) };
	}

	// parent * child
	inline NiTransform Combine(const NiTransform& a_parent, const NiTransform& a_child)
	{
		NiTransform result;
		result.rotate = a_parent.rotate * a_child.rotate;
		result.translate = a_parent.translate + a_parent.rotate * a_child.translate * a_parent.scale;
		result.scale = a_parent.scale * a_child.scale;
		return result;
	}

	// the local transform that puts a child of a_parent at a_world
	inline NiTransform ToLocal(const NiTransform& a_parent, const NiTransform& a_world)
	{
		const NiMatrix3 inverse = a_parent.rotate.Transpose();
		const float     scale = a_parent.scale != 0.0f ? a_parent.scale : 1.0f;
		NiTransform     result;
		result.rotate = inverse * a_world.rotate;
		result.translate = inverse * (a_world.translate - a_parent.translate) / scale;
		result.scale = a_world.scale / scale;
		return result;
	}

	inline bool SameRotation(const NiMatrix3& a_lhs, const NiMatrix3& a_rhs)
	{
		for (int row = 0; row < 3; ++row) {
			for (int column = 0; column < 3; ++column) {
				if (std::abs(a_lhs.entry[row][column] - a_rhs.entry[row][column]) > 1e-6f) {
					return false;
				}
			}
		}
		return true;
	}

	// The 1st person camera frame from the player's look angles: x = right, y = forward, z = up
	struct CameraFrame
	{
		NiPoint3  eye;
		NiPoint3  right;
		NiPoint3  forward;
		NiPoint3  up;
		NiMatrix3 basis;  // columns right, forward, up

		NiPoint3 ToWorld(const NiPoint3& a_local) const { return eye + right * a_local.x + forward * a_local.y + up * a_local.z; }
	};

	inline CameraFrame MakeCameraFrame(const NiPoint3& a_eye, float a_pitch, float a_yaw)
	{
		CameraFrame frame;
		frame.eye = a_eye;
		frame.forward = { std::sin(a_yaw) * std::cos(a_pitch), std::cos(a_yaw) * std::cos(a_pitch), -std::sin(a_pitch) };
		frame.right = { std::cos(a_yaw), -std::sin(a_yaw), 0.0f };
		frame.up = frame.right.Cross(frame.forward);
		frame.basis = FromColumns(frame.right, frame.forward, frame.up);
		return frame;
	}
}
