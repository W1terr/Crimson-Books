#include "AnimFiles.h"

#include "Clips.h"

#include <nlohmann/json.hpp>

namespace AnimFiles
{
	namespace
	{
		using json = nlohmann::json;
		using RE::NiMatrix3;
		using RE::NiPoint3;

		// a joint's matrix: 3x3 with any scale, and where it is
		struct Affine
		{
			double m[3][3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
			double t[3]{};
		};

		Affine operator*(const Affine& a, const Affine& b)
		{
			Affine r;
			for (int i = 0; i < 3; ++i) {
				r.t[i] = a.t[i];
				for (int j = 0; j < 3; ++j) {
					r.t[i] += a.m[i][j] * b.t[j];
					r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
				}
			}
			return r;
		}

		Affine Inverse(const Affine& a)
		{
			const auto&  m = a.m;
			const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
			                   m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
			if (std::abs(det) < 1e-18) {
				throw std::runtime_error("a bone has no size");
			}
			Affine r;
			for (int i = 0; i < 3; ++i) {
				for (int j = 0; j < 3; ++j) {
					const int a1 = (j + 1) % 3, a2 = (j + 2) % 3, b1 = (i + 1) % 3, b2 = (i + 2) % 3;
					r.m[i][j] = (m[a1][b1] * m[a2][b2] - m[a1][b2] * m[a2][b1]) / det;
				}
			}
			for (int i = 0; i < 3; ++i) {
				r.t[i] = -(r.m[i][0] * a.t[0] + r.m[i][1] * a.t[1] + r.m[i][2] * a.t[2]);
			}
			return r;
		}

		Affine Trs(const std::array<double, 3>& t, const std::array<double, 4>& q, const std::array<double, 3>& s)
		{
			const auto [x, y, z, w] = q;
			Affine r;
			const double e[3][3] = { { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w) },
				{ 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w) }, { 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y) } };
			for (int i = 0; i < 3; ++i) {
				r.t[i] = t[i];
				for (int j = 0; j < 3; ++j) {
					r.m[i][j] = e[i][j] * s[j];
				}
			}
			return r;
		}

		Affine Rest(const Skeleton::Bone& a_bone)
		{
			const auto& r = a_bone.rest;
			return Trs({ r[0], r[1], r[2] }, { r[3], r[4], r[5], r[6] }, { 1, 1, 1 });
		}

		// without its scale
		NiMatrix3 Rotation(const Affine& a)
		{
			NiMatrix3 r;
			for (int j = 0; j < 3; ++j) {
				const double length = std::sqrt(a.m[0][j] * a.m[0][j] + a.m[1][j] * a.m[1][j] + a.m[2][j] * a.m[2][j]);
				for (int i = 0; i < 3; ++i) {
					r.entry[i][j] = static_cast<float>(a.m[i][j] / std::max(length, 1e-12));
				}
			}
			return r;
		}
		NiPoint3 Place(const Affine& a) { return { static_cast<float>(a.t[0]), static_cast<float>(a.t[1]), static_cast<float>(a.t[2]) }; }
		double   Size(const Affine& a) { return std::sqrt(a.m[0][0] * a.m[0][0] + a.m[1][0] * a.m[1][0] + a.m[2][0] * a.m[2][0]); }

		// a_point (in the matrix's own axes, its scale left out) out of it, and back
		NiPoint3 Out(const Affine& a, const NiPoint3& a_point) { return Place(a) + Rotation(a) * a_point; }
		NiPoint3 In(const Affine& a, const NiPoint3& a_point) { return Rotation(a).Transpose() * (a_point - Place(a)); }

		// ---- a glTF binary

		struct Document
		{
			json                      root;
			std::vector<std::uint8_t> data;

			explicit Document(const std::filesystem::path& a_path)
			{
				std::ifstream file(a_path, std::ios::binary);
				if (!file) {
					throw std::runtime_error("not found");
				}
				const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
				const auto                      word = [&](std::size_t a_at) {
					std::uint32_t value = 0;
					if (a_at + 4 > bytes.size()) {
						throw std::runtime_error("cut off");
					}
					std::memcpy(&value, bytes.data() + a_at, 4);
					return value;
				};
				if (word(0) != 0x46546C67 || word(4) != 2) {
					throw std::runtime_error("not a glTF 2 binary (.glb)");
				}
				for (std::size_t at = 12; at + 8 <= bytes.size();) {
					const std::size_t size = word(at);
					const auto        kind = word(at + 4);
					at += 8;
					if (size > bytes.size() - at) {
						throw std::runtime_error("cut off");
					}
					if (kind == 0x4E4F534A) {
						root = json::parse(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin() + static_cast<std::ptrdiff_t>(at + size));
					} else if (kind == 0x004E4942 && data.empty()) {
						data.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin() + static_cast<std::ptrdiff_t>(at + size));
					}
					at += size;
				}
			}

			// an accessor's numbers (a_width of them in each element)
			std::vector<double> Numbers(int a_accessor, std::size_t a_width) const
			{
				const auto& accessor = root.at("accessors").at(a_accessor);
				const auto  type = accessor.at("type").get<std::string>();
				const auto  width = type == "SCALAR" ? 1u : type == "VEC3" ? 3u : type == "VEC4" ? 4u : type == "MAT4" ? 16u : 0u;
				if (width != a_width || accessor.contains("sparse") || !accessor.contains("bufferView")) {
					throw std::runtime_error("numbers stored in a way the mod doesn't read");
				}
				const auto&       view = root.at("bufferViews").at(accessor.at("bufferView").get<int>());
				const int         component = accessor.at("componentType");
				const std::size_t bytes = component == 5126 ? 4 : component == 5122 || component == 5123 ? 2 : component == 5120 || component == 5121 ? 1 : 0;
				const std::size_t count = accessor.at("count");
				const std::size_t stride = view.value("byteStride", bytes * width);
				const std::size_t from = view.value("byteOffset", std::size_t{ 0 }) + accessor.value("byteOffset", std::size_t{ 0 });
				if (bytes == 0 || count == 0 || count > 1'000'000 || view.value("buffer", 0) != 0 || from + (count - 1) * stride + bytes * width > data.size()) {
					throw std::runtime_error("cut off");
				}
				std::vector<double> numbers(count * width);
				for (std::size_t i = 0; i < count; ++i) {
					for (std::size_t k = 0; k < width; ++k) {
						const auto* at = data.data() + from + i * stride + k * bytes;
						const auto  read = [at]<class T>(T a_value, double a_most) {
							std::memcpy(&a_value, at, sizeof a_value);
							return std::max(static_cast<double>(a_value) / a_most, -1.0);
						};
						auto& number = numbers[i * width + k];
						if (component == 5126) {
							float value = 0.0f;
							std::memcpy(&value, at, 4);
							number = value;
						} else {
							number = component == 5122 ? read(std::int16_t{}, 32767.0) : component == 5123 ? read(std::uint16_t{}, 65535.0) :
							         component == 5120 ? read(std::int8_t{}, 127.0) : read(std::uint8_t{}, 255.0);
						}
						if (!std::isfinite(number)) {
							throw std::runtime_error("broken numbers");
						}
					}
				}
				return numbers;
			}
		};

		struct Channel
		{
			std::vector<double> times;
			std::vector<double> values;
			std::size_t         width{ 3 };
			bool                step{ false };
			bool                cubic{ false };

			void At(double a_time, double* a_out) const
			{
				const auto        next = std::ranges::upper_bound(times, a_time);
				const std::size_t b = std::min<std::size_t>(static_cast<std::size_t>(next - times.begin()), times.size() - 1);
				const std::size_t a = next == times.begin() ? 0 : static_cast<std::size_t>(next - times.begin()) - 1;
				const double      span = times[b] - times[a];
				const double      f = b == a || span <= 0.0 ? 0.0 : (a_time - times[a]) / span;
				const auto        key = [&](std::size_t a_key, int a_part) { return values.data() + (cubic ? a_key * 3 + a_part : a_key) * width; };
				const auto*       from = key(a, 1);
				const auto*       to = key(b, 1);
				if (step || f <= 0.0) {
					// (a whole key within a thousandth of a frame of the next one is that one)
					std::copy_n(f > 0.999 ? to : from, width, a_out);
				} else if (cubic) {
					const auto*  out = key(a, 2);
					const auto*  in = key(b, 0);
					const double f2 = f * f, f3 = f2 * f;
					for (std::size_t i = 0; i < width; ++i) {
						a_out[i] = (2 * f3 - 3 * f2 + 1) * from[i] + (f3 - 2 * f2 + f) * span * out[i] + (3 * f2 - 2 * f3) * to[i] + (f3 - f2) * span * in[i];
					}
				} else {
					double kf = 1.0 - f, kt = f;
					if (width == 4) {
						double cosine = from[0] * to[0] + from[1] * to[1] + from[2] * to[2] + from[3] * to[3];
						const double sign = cosine < 0.0 ? -1.0 : 1.0;
						cosine = std::abs(cosine);
						if (cosine < 0.99999) {
							const double angle = std::acos(cosine);
							kf = std::sin((1.0 - f) * angle) / std::sin(angle);
							kt = std::sin(f * angle) / std::sin(angle);
						}
						kt *= sign;
					}
					for (std::size_t i = 0; i < width; ++i) {
						a_out[i] = from[i] * kf + to[i] * kt;
					}
				}
				if (width == 4) {
					const double length = std::sqrt(a_out[0] * a_out[0] + a_out[1] * a_out[1] + a_out[2] * a_out[2] + a_out[3] * a_out[3]);
					for (std::size_t i = 0; i < 4 && length > 1e-9; ++i) {
						a_out[i] /= length;
					}
				}
			}
		};

		struct Node
		{
			int                   parent{ -1 };
			std::array<double, 3> t{ 0, 0, 0 };
			std::array<double, 4> q{ 0, 0, 0, 1 };
			std::array<double, 3> s{ 1, 1, 1 };
			std::optional<Affine> matrix;
			std::array<int, 3>    channels{ -1, -1, -1 };
		};

		// Where every bone is at each frame (Skyrim's axes): however the file's bones are turned, a bone went from its place at
		// rest (Skeleton.h) as its joint did.
		using Poses = std::vector<std::vector<std::optional<Affine>>>;  // frames x bones

		Poses Read(const std::filesystem::path& a_path, const std::vector<const Skeleton::Bone*>& a_bones, std::size_t a_needed)
		{
			const Document document(a_path);
			const auto&    root = document.root;
			if (root.value("skins", json::array()).empty()) {
				throw std::runtime_error("no figure with bones in it (the mesh has to be exported with the armature)");
			}
			if (root.value("animations", json::array()).empty()) {
				throw std::runtime_error("no animation in it");
			}

			std::vector<Node> nodes(root.at("nodes").size());
			for (std::size_t i = 0; i < nodes.size(); ++i) {
				const auto& from = root["nodes"][i];
				auto&       node = nodes[i];
				node.t = from.value("translation", node.t);
				node.q = from.value("rotation", node.q);
				node.s = from.value("scale", node.s);
				if (from.contains("matrix")) {
					const auto m = from["matrix"].get<std::array<double, 16>>();
					auto&      matrix = node.matrix.emplace();
					for (int r = 0; r < 3; ++r) {
						matrix.t[r] = m[12 + r];
						for (int c = 0; c < 3; ++c) {
							matrix.m[r][c] = m[c * 4 + r];
						}
					}
				}
				for (const int child : from.value("children", std::vector<int>{})) {
					nodes.at(child).parent = static_cast<int>(i);
				}
			}

			// the animation named like the file, else the one that moves the most
			const auto  stem = a_path.stem().string();
			const json* animation = nullptr;
			for (const auto& one : root["animations"]) {
				if (one.value("name", std::string{}).starts_with(stem)) {
					animation = &one;
					break;
				}
				if (!animation || one.at("channels").size() > animation->at("channels").size()) {
					animation = &one;
				}
			}
			std::vector<Channel> channels;
			double               first = 1e30, last = -1e30;
			for (const auto& from : animation->at("channels")) {
				const auto& target = from.at("target");
				const auto  path = target.at("path").get<std::string>();
				const int   part = path == "translation" ? 0 : path == "rotation" ? 1 : path == "scale" ? 2 : -1;
				if (part < 0 || !target.contains("node")) {
					continue;
				}
				const auto& sampler = animation->at("samplers").at(from.at("sampler").get<int>());
				const auto  how = sampler.value("interpolation", std::string("LINEAR"));
				Channel     channel;
				channel.width = part == 1 ? 4 : 3;
				channel.step = how == "STEP";
				channel.cubic = how == "CUBICSPLINE";
				channel.times = document.Numbers(sampler.at("input"), 1);
				channel.values = document.Numbers(sampler.at("output"), channel.width);
				if (channel.values.size() != channel.times.size() * channel.width * (channel.cubic ? 3 : 1) || !std::ranges::is_sorted(channel.times)) {
					throw std::runtime_error("broken keys");
				}
				first = std::min(first, channel.times.front());
				last = std::max(last, channel.times.back());
				nodes.at(target["node"].get<int>()).channels[static_cast<std::size_t>(part)] = static_cast<int>(channels.size());
				channels.push_back(std::move(channel));
			}
			if (channels.empty()) {
				throw std::runtime_error("no animation in it");
			}
			const double frames = std::round((last - first) * Clips::kFps) + 1.0;
			if (frames > 30.0 * Clips::kFps) {
				throw std::runtime_error("longer than 30 seconds");
			}

			// the bones among the figure's joints, how they were bound to it
			Affine upright;  // glTF: y up
			const double turned[3][3] = { { 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } };
			std::memcpy(upright.m, turned, sizeof turned);
			struct Bound
			{
				int    node{ -1 };
				Affine inverse;
			};
			std::vector<Bound> bound(a_bones.size());
			for (const auto& skin : root["skins"]) {
				const auto joints = skin.at("joints").get<std::vector<int>>();
				const auto inverse = document.Numbers(skin.at("inverseBindMatrices"), 16);
				for (std::size_t i = 0; i < joints.size() && i * 16 < inverse.size(); ++i) {
					const auto name = root["nodes"].at(joints[i]).value("name", std::string{});
					const auto bone = std::ranges::find_if(a_bones, [&](const auto* a_bone) { return name == a_bone->name; });
					if (bone == a_bones.end() || bound[static_cast<std::size_t>(bone - a_bones.begin())].node >= 0) {
						continue;
					}
					auto& entry = bound[static_cast<std::size_t>(bone - a_bones.begin())];
					entry.node = joints[i];
					for (int r = 0; r < 3; ++r) {
						entry.inverse.t[r] = inverse[i * 16 + 12 + static_cast<std::size_t>(r)];
						for (int c = 0; c < 3; ++c) {
							entry.inverse.m[r][c] = inverse[i * 16 + static_cast<std::size_t>(c * 4 + r)];
						}
					}
				}
			}
			for (std::size_t i = 0; i < a_needed; ++i) {
				if (bound[i].node < 0) {
					throw std::runtime_error(std::format("the bone '{}' is missing", a_bones[i]->name));
				}
			}
			// where the figure was when its bones were bound to it: each program has its own idea, moving or turning the whole
			// figure changes it too. Three bones far from each other tell.
			std::vector<std::pair<NiPoint3, NiPoint3>> places;  // here, in the file
			for (std::size_t i = 0; i < a_bones.size(); ++i) {
				if (bound[i].node >= 0) {
					places.emplace_back(Place(Rest(*a_bones[i])), Place(Inverse(bound[i].inverse)));
				}
			}
			const auto& one = places.front();
			const auto  apart = [&](const auto& a_place) { return M::Length(a_place.first - one.first); };
			const auto  two = *std::ranges::max_element(places, {}, apart);
			const auto  along = M::Normalized(two.first - one.first);
			const auto  aside = [&](const auto& a_place) { return M::Length(M::Perpendicular(a_place.first - one.first, along)); };
			const auto  three = *std::ranges::max_element(places, {}, aside);
			const auto  turn = M::Align(two.first - one.first, three.first - one.first, two.second - one.second, three.second - one.second);
			const float size = M::Length(two.second - one.second) / std::max(apart(two), 1e-6f);
			Affine      bindSpace;
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) {
					bindSpace.m[r][c] = turn.entry[r][c] * size;
				}
			}
			const auto moved = one.second - turn * one.first * size;
			bindSpace.t[0] = moved.x;
			bindSpace.t[1] = moved.y;
			bindSpace.t[2] = moved.z;
			float off = 0.0f;
			for (const auto& [here, there] : places) {
				off = std::max(off, M::Length(turn * here * size + moved - there) / std::max(size, 1e-6f));
			}
			if (off > 0.5) {
				throw std::runtime_error(std::format("its bones at rest are {:.1f} units away from where they were (only the pose may change, in Pose Mode)", off));
			}

			const Affine       down = Inverse(upright);
			std::vector<Affine> toRest(a_bones.size());
			for (std::size_t i = 0; i < a_bones.size(); ++i) {
				toRest[i] = bound[i].inverse * bindSpace * Rest(*a_bones[i]);
			}
			Poses                      poses(static_cast<std::size_t>(frames));
			std::vector<std::uint32_t> done(nodes.size(), 0);
			std::vector<Affine>        world(nodes.size());
			for (std::size_t f = 0; f < poses.size(); ++f) {
				const double                   time = std::min(first + static_cast<double>(f) / Clips::kFps, last);
				const auto                     stamp = static_cast<std::uint32_t>(f + 1);
				std::function<const Affine&(int, int)> worldOf = [&](int a_node, int a_depth) -> const Affine& {
					const auto i = static_cast<std::size_t>(a_node);
					if (done[i] == stamp) {
						return world[i];
					}
					if (a_depth > 200) {
						throw std::runtime_error("broken bones");
					}
					auto node = nodes[i];
					for (std::size_t part = 0; part < 3; ++part) {
						if (node.channels[part] >= 0) {
							channels[static_cast<std::size_t>(node.channels[part])].At(time, part == 0 ? node.t.data() : part == 1 ? node.q.data() : node.s.data());
						}
					}
					const Affine local = node.matrix ? *node.matrix : Trs(node.t, node.q, node.s);
					world[i] = node.parent >= 0 ? worldOf(node.parent, a_depth + 1) * local : local;
					done[i] = stamp;
					return world[i];
				};
				poses[f].resize(a_bones.size());
				for (std::size_t i = 0; i < a_bones.size(); ++i) {
					if (bound[i].node >= 0) {
						poses[f][i] = down * worldOf(bound[i].node, 0) * toRest[i];
					}
				}
			}
			return poses;
		}

		// ---- the clips

		enum Extra : std::size_t  // Skeleton::kItem's order, after the body's bones
		{
			kItem = std::size(Skeleton::kBody),
			kHoldsRight,
			kHoldsLeft,
			kCover,
			kOpened,
			kTime,
			kBehind,
			kAll
		};
		static_assert(kAll == std::size(Skeleton::kBody) + std::size(Skeleton::kItem));
		constexpr float kSliderRise = 10.0f;

		constexpr std::size_t kFirstLeg = 1;
		constexpr std::size_t kFirstBone = 1 + Clips::kLegCount;

		std::vector<const Skeleton::Bone*> BodyBones()
		{
			std::vector<const Skeleton::Bone*> bones;
			for (const auto& bone : Skeleton::kBody) {
				bones.push_back(&bone);
			}
			for (const auto& bone : Skeleton::kItem) {
				bones.push_back(&bone);
			}
			return bones;
		}

		float Slider(const std::vector<std::optional<Affine>>& a_pose, Extra a_slider)
		{
			const auto& at = a_pose[a_slider];
			return at ? M::Clamp01((static_cast<float>(at->t[2]) - Skeleton::kItem[a_slider - kItem].rest[2]) / kSliderRise) : 0.0f;
		}

		// where the thumb and the next two fingers touch the item, between them (each pad in its last finger bone's axes)
		NiPoint3 Fingertips(const std::vector<std::optional<Affine>>& a_pose, int a_side)
		{
			static constexpr NiPoint3 pads[2][3] = { { { 0.093f, -0.012f, 1.889f }, { -0.002f, 0.026f, 1.726f }, { -0.003f, 0.025f, 1.451f } },
				{ { -0.110f, -0.026f, 1.926f }, { -0.180f, 0.129f, 1.584f }, { 0.237f, -0.058f, 1.604f } } };
			const auto hand = kFirstBone + static_cast<std::size_t>(a_side == 1 ? Clips::kRightHand : Clips::kLeftHand);
			const auto pad = [&](std::size_t a_finger) { return Out(*a_pose[hand + a_finger * 3 + 3], pads[a_side][a_finger]); };
			return pad(0) * 0.5f + pad(1) * 0.25f + pad(2) * 0.25f;
		}

		// the clip; a letter turned over: a_away 1 when its front turns away from the eyes, -1 when it comes back
		void ReadClip(const std::filesystem::path& a_folder, const char* a_name, Clips::Clip& a_clip, bool a_book, float a_away = 0.0f)
		{
			static const auto bones = BodyBones();
			const auto        poses = Read(a_folder / std::format("{}.glb", a_name), bones, a_book ? kAll : kHoldsLeft + 1);
			Clips::Clip       clip;
			clip.duration = static_cast<float>(poses.size() - 1) / Clips::kFps;
			std::optional<float> before;
			for (std::size_t f = 0; f < poses.size(); ++f) {
				const auto& pose = poses[f];
				auto&       frame = clip.frames.emplace_back();
				const auto& chest = *pose[kFirstBone + Clips::kChest];
				for (std::size_t i = 0; i < Clips::kBoneCount; ++i) {
					const auto rotation = Rotation(*pose[kFirstBone + i]);
					frame.bones[i] = M::ToQuat(Clips::Side(static_cast<int>(i)) < 0 ? rotation : Rotation(chest).Transpose() * rotation);
				}
				for (std::size_t i = 0; i < Clips::kLegCount; ++i) {
					const auto& parent = *pose[static_cast<std::size_t>(Clips::kLegs[i].parent)];
					frame.legs[i] = M::ToQuat(Rotation(parent).Transpose() * Rotation(*pose[kFirstLeg + i]));
				}
				frame.hips = Place(*pose[kFirstLeg]) - Place(*pose[0]);

				const auto& item = *pose[kItem];
				frame.shown = Size(item) > 0.5;
				frame.opened = a_book ? Slider(pose, kOpened) : 0.0f;
				frame.time = a_book ? Slider(pose, kTime) : 0.0f;
				for (int side = 0; side < 2; ++side) {
					const auto& bone = *pose[kFirstBone + static_cast<std::size_t>(side == 1 ? Clips::kRightHand : Clips::kLeftHand)];
					auto&       hand = frame.hands[static_cast<std::size_t>(side)];
					hand.wrist = In(item, Place(bone));
					hand.rotate = M::ToQuat(Rotation(item).Transpose() * Rotation(bone));
					hand.grip = In(item, Fingertips(pose, side));
					hand.holds = Slider(pose, side == 1 ? kHoldsRight : kHoldsLeft);
					hand.behind = !a_book ? 0.0f : side == 1 ? Slider(pose, kBehind) : hand.holds * frame.opened;
				}
				if (a_book) {
					const auto  hinge = Rotation(item).Transpose() * Rotation(*pose[kCover]);
					const float turn = std::atan2(hinge.entry[0][2], hinge.entry[0][0]);  // 0 open, half a turn closed
					frame.cover = 1.0f - std::clamp(turn < -0.5f * M::kPi ? turn + 2.0f * M::kPi : turn, 0.0f, M::kPi) / M::kPi;
					// the page starts to turn
					if (clip.turnAt < 0.0f && f > 0 && frame.time > 0.004f && clip.frames[0].time <= 0.004f) {
						clip.turnAt = static_cast<float>(f - 1) / Clips::kFps;
					}
				} else if (a_away != 0.0f) {
					const auto  eye = Place(*pose[kFirstBone + 4]) + NiPoint3{ 0.0f, 5.0f, 6.0f };
					const float side = M::Dot(M::Column(Rotation(item), 2), eye - Place(item)) * a_away;
					if (clip.turnAt < 0.0f && before && side < 0.0f) {
						clip.turnAt = (static_cast<float>(f) - 1.0f + *before / (*before - side)) / Clips::kFps;
					}
					before = side;
				}

			}
			const bool turns = a_away != 0.0f || &a_clip == &Clips::bookNext || &a_clip == &Clips::bookPrev;
			if (turns && clip.turnAt < 0.0f) {
				throw std::runtime_error(a_book ? "the page never turns (the slider 'Slider Book Time' stays down)" : "the letter is never turned over");
			}
			if (!turns) {
				clip.turnAt = -1.0f;
			}
			a_clip = std::move(clip);
		}

		// the free hand's way with a sheet, and the same way back
		void ReadSheets(const std::filesystem::path& a_folder, const char* a_name, Clips::Clip& a_next, Clips::Clip& a_prev)
		{
			ReadClip(a_folder, a_name, a_next, false);
			const auto has = [](const Clips::Frame& a_frame) { return a_frame.hands[0].holds > 0.998f; };
			const auto first = std::ranges::find_if(a_next.frames, has);
			const auto last = std::ranges::find_if(a_next.frames | std::views::reverse, has);
			const auto from = first - a_next.frames.begin();
			const auto to = a_next.frames.rend() - last - 1;
			if (first == a_next.frames.end() || to - from < 5) {
				a_next = a_prev = {};
				throw std::runtime_error("the left hand never has the sheet (the slider 'Slider Holds L')");
			}
			a_next.takeAt = static_cast<float>(from) / Clips::kFps;
			a_next.letAt = static_cast<float>(to) / Clips::kFps;
			a_prev = a_next;
			std::ranges::reverse(a_prev.frames);
		}

		NiPoint3 RotationVector(const NiMatrix3& a_turn)
		{
			auto q = M::ToQuat(a_turn);
			if (q.w < 0.0f) {
				q = { -q.w, -q.x, -q.y, -q.z };
			}
			const NiPoint3 axis{ q.x, q.y, q.z };
			const float    sine = M::Length(axis);
			return sine < 1e-7f ? NiPoint3{} : axis * (2.0f * std::atan2(sine, q.w) / sine);
		}

		// four poses, a second apart: the ordinary book open, this one open, the ordinary book closed, this one closed
		void ReadGrips(const std::filesystem::path& a_folder, const char* a_name, Clips::Grips& a_grips)
		{
			static const auto bones = BodyBones();
			const auto        poses = Read(a_folder / std::format("{}.glb", a_name), bones, kItem + 1);
			constexpr auto second = static_cast<std::size_t>(Clips::kFps);
			if (poses.size() < 3 * second + 1) {
				throw std::runtime_error("it needs four poses, a second apart: an ordinary book open, this one open, an ordinary book closed, this one closed");
			}
			const auto grip = [&](std::size_t a_pose, int a_side) {
				const auto  before = a_pose * second;
				const auto  after = before + second;
				const auto  hand = kFirstBone + static_cast<std::size_t>(a_side == 1 ? Clips::kRightHand : Clips::kLeftHand);
				const auto  rotation = [&](std::size_t a_at, std::size_t a_bone, std::size_t a_in) {
					return Rotation(*poses[a_at][a_in]).Transpose() * Rotation(*poses[a_at][a_bone]);
				};
				Clips::Grip result;
				result.shift = In(*poses[after][kItem], Place(*poses[after][hand])) - In(*poses[before][kItem], Place(*poses[before][hand]));
				result.turn = RotationVector(rotation(after, hand, kItem) * rotation(before, hand, kItem).Transpose());
				for (std::size_t i = 0; i < 15; ++i) {
					result.fingers[i] = RotationVector(rotation(after, hand + 1 + i, hand) * rotation(before, hand + 1 + i, hand).Transpose());
				}
				return result;
			};
			a_grips = { grip(0, 1), grip(2, 1), grip(0, 0) };
		}

		// a_held: the last bone goes into a track of its own
		void ReadTrack(const std::filesystem::path& a_folder, const char* a_name, std::span<const Skeleton::Bone> a_bones, Clips::Track& a_track,
			Clips::Track* a_held = nullptr)
		{
			std::vector<const Skeleton::Bone*> bones;
			for (const auto& bone : a_bones) {
				bones.push_back(&bone);
			}
			const auto poses = Read(a_folder / std::format("{}.glb", a_name), bones, bones.size());
			if (poses.size() < 2) {
				throw std::runtime_error("no animation in it");
			}
			const auto fill = [&](Clips::Track& a_out, std::size_t a_from, std::size_t a_count) {
				Clips::Track track;
				track.bones = a_bones.subspan(a_from, a_count);
				track.frames = static_cast<int>(poses.size());
				track.duration = static_cast<float>(poses.size() - 1) / Clips::kFps;
				for (const auto& pose : poses) {
					for (std::size_t i = a_from; i < a_from + a_count; ++i) {
						const int  parent = a_bones[i].parent;
						const auto local = parent < 0 ? *pose[i] : Inverse(*pose[static_cast<std::size_t>(parent)]) * *pose[i];
						track.places.push_back({ Place(local), M::ToQuat(Rotation(local)) });
					}
				}
				a_out = std::move(track);
			};
			const std::size_t held = a_held ? 1 : 0;
			fill(a_track, 0, a_bones.size() - held);
			if (a_held) {
				fill(*a_held, a_bones.size() - 1, 1);
			}
		}

		std::mutex        lock;
		std::string       problem;
		std::atomic<bool> ready{ false };
	}

	bool Load(const std::filesystem::path& a_folder)
	{
		const auto  start = std::chrono::steady_clock::now();
		std::string wrong;
		int         count = 0;
		const auto  read = [&](const char* a_name, auto&& a_read) {
			try {
				a_read(a_name);
				++count;
			} catch (const std::exception& e) {
				const auto text = std::format("{}.glb: {}", a_name, e.what());
				logs::error("Animation {}", text);
				wrong += (wrong.empty() ? "" : "\n") + text;
			}
		};
		const auto book = [&](Clips::Clip& a_clip) { return [&](const char* a_name) { ReadClip(a_folder, a_name, a_clip, true); }; };
		const auto note = [&](Clips::Clip& a_clip, float a_away = 0.0f) {
			return [&, a_away](const char* a_name) { ReadClip(a_folder, a_name, a_clip, false, a_away); };
		};
		const auto grips = [&](Clips::Grips& a_grips) { return [&](const char* a_name) { ReadGrips(a_folder, a_name, a_grips); }; };
		const auto track = [&](Clips::Track& a_track) { return [&](const char* a_name) { ReadTrack(a_folder, a_name, Skeleton::kBook, a_track); }; };
		read("BookOut", book(Clips::bookOut));
		read("BookOpen", book(Clips::bookOpen));
		read("BookRead", book(Clips::bookRead));
		read("BookNext", book(Clips::bookNext));
		read("BookPrev", book(Clips::bookPrev));
		read("BookClose", book(Clips::bookClose));
		read("BookIn", book(Clips::bookIn));
		read("NoteOut", note(Clips::noteOut));
		read("NoteRead", note(Clips::noteRead));
		read("NoteFlip", note(Clips::noteFlip, 1.0f));
		read("NoteBack", note(Clips::noteBack));
		read("NoteUnflip", note(Clips::noteUnflip, -1.0f));
		read("NoteIn", note(Clips::noteIn));
		read("BookGripThin", grips(Clips::thinBook));
		read("BookGripThick", grips(Clips::thickBook));
		read("ModelBookOpen", track(Clips::bookOpens));
		read("ModelBookClose", track(Clips::bookCloses));
		read("ModelPageForward", track(Clips::pageForward));
		read("ModelPageBack", track(Clips::pageBack));
		read("ModelNoteOpen", [&](const char* a_name) { ReadTrack(a_folder, a_name, Skeleton::kLetter, Clips::noteOpens, &Clips::noteHeld); });
		// (without these a letter of many pages is one sheet, as before)
		const auto sheets = [&](const char* a_name, Clips::Clip& a_next, Clips::Clip& a_prev) {
			try {
				ReadSheets(a_folder, a_name, a_next, a_prev);
				++count;
			} catch (const std::exception& e) {
				logs::warn("Animation {}.glb: {}; long letters stay on one sheet", a_name, e.what());
			}
		};
		sheets("NoteNext", Clips::noteNext, Clips::notePrev);
		sheets("NoteNextBack", Clips::noteNextBack, Clips::notePrevBack);
		// (without these the maps of the lakes are held like letters, as before)
		for (const auto& [name, clip] : { std::pair{ "MapOut", &Clips::mapOut }, std::pair{ "MapRead", &Clips::mapRead }, std::pair{ "MapIn", &Clips::mapIn } }) {
			try {
				ReadClip(a_folder, name, *clip, false);
				++count;
			} catch (const std::exception& e) {
				logs::warn("Animation {}.glb: {}; the maps of the lakes are held like letters", name, e.what());
			}
		}
		// (without this one spell tomes are used the game's way)
		try {
			ReadClip(a_folder, "TomeFloat", Clips::tomeFloat, true);
			++count;
		} catch (const std::exception& e) {
			logs::warn("Animation TomeFloat.glb: {}; spell tomes are used the game's way", e.what());
		}
		// (without these there is no light for what they are for)
		for (const auto& [name, clip, isBook] : { std::tuple{ "BookLight", &Clips::bookLight, true }, std::tuple{ "NoteLight", &Clips::noteLight, false },
				 std::tuple{ "NoteLightBack", &Clips::noteLightBack, false }, std::tuple{ "MapLight", &Clips::mapLight, false } }) {
			try {
				ReadClip(a_folder, name, *clip, isBook);
				++count;
			} catch (const std::exception& e) {
				logs::warn("Animation {}.glb: {}; no light spell for that", name, e.what());
			}
		}
		if (wrong.empty()) {
			ready = true;
		}
		logs::info("{} animation files read in {:.0f} ms", count,
			std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count());
		std::scoped_lock guard(lock);
		problem = wrong;
		return wrong.empty();
	}

	bool Ready() { return ready; }

	std::string Problem()
	{
		std::scoped_lock guard(lock);
		return problem;
	}
}
