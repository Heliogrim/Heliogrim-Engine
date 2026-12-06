#include "ConvertSpace.hpp"

#include "GeometrySettings.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	using V3 = std::array<f32, 3>;

	enum class Up : u8 {
		eKeep,
		eX,
		eZ
	};

	V3 rotate(const Up up_, const V3 v_);
	V3 permute(const Up up_, const V3 v_);
	void mapVec3(ref<Vector<f32>> data_, const u32 stride_, auto&& fn_);
	void convertStreams(ref<DenseMap<Attribute, Stream>> streams_, const Up up_, const f32 scale_);
	void convertPrimitive(ref<Mesh::Primitive> p_, const Up up_, const f32 scale_);
	template <typename Fn_>
	void forEachPrimitive(ref<NeutralScene> scene_, ptr<const Vector<bool>> skip_, Fn_&& fn_);
	void convertAnimations(ref<NeutralScene> scene_, const Up up_, const f32 scale_);
	void convertSkins(ref<NeutralScene> scene_, const Up up_, const f32 scale_);
	void convert(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext>);
}

ImportStep hg::editor::import::makeConvertSpaceStep() {
	return ImportStep { "convertSpace", stepOrder::convertSpace, &convert };
}

/**/

namespace {
	/** Right-handed rotation taking the source up axis onto +Y. */
	V3 rotate(const Up up_, const V3 v_) {
		switch (up_) {
			case Up::eZ: return { v_[0], v_[2], -v_[1] };
			case Up::eX: return { -v_[1], v_[0], v_[2] };
			default: return v_;
		}
	}

	/** Scale lives in the node's own frame, so the axes swap but never change sign. */
	V3 permute(const Up up_, const V3 v_) {
		switch (up_) {
			case Up::eZ: return { v_[0], v_[2], v_[1] };
			case Up::eX: return { v_[1], v_[0], v_[2] };
			default: return v_;
		}
	}

	void mapVec3(ref<Vector<f32>> data_, const u32 stride_, auto&& fn_) {
		for (auto i = 0uz; i + 3 <= data_.size(); i += stride_) {
			const auto out = fn_(V3 { data_[i], data_[i + 1], data_[i + 2] });
			std::ranges::copy(out, data_.begin() + static_cast<std::ptrdiff_t>(i));
		}
	}

	void convertStreams(ref<DenseMap<Attribute, Stream>> streams_, const Up up_, const f32 scale_) {
		for (auto& [attribute, stream] : streams_) {
			auto* data = std::get_if<Vector<f32>>(&stream.data);
			if (data == nullptr || stream.components < 3) {
				continue;
			}
			if (attribute == Attribute::ePosition) {
				mapVec3(*data, stream.components, [&](const V3 v_) {
					const auto r = rotate(up_, v_);
					return V3 { r[0] * scale_, r[1] * scale_, r[2] * scale_ };
				});

			} else if (attribute == Attribute::eNormal || attribute == Attribute::eTangent) {
				mapVec3(*data, stream.components, [&](const V3 v_) { return rotate(up_, v_); });
			}
		}
	}

	void convertPrimitive(ref<Mesh::Primitive> p_, const Up up_, const f32 scale_) {
		convertStreams(p_.streams, up_, scale_);
		for (auto& morph : p_.morphs) {
			// morph streams are deltas: same linear map as the base streams
			convertStreams(morph.streams, up_, scale_);
		}
	}

	template <typename Fn_>
	void forEachPrimitive(ref<NeutralScene> scene_, ptr<const Vector<bool>> skip_, Fn_&& fn_) {
		for (auto m = 0uz; m < scene_.meshes.size(); ++m) {
			auto& mesh = scene_.meshes[m];
			if (skip_ != nullptr && (*skip_)[m]) {
				continue;
			}
			for (auto& p : mesh.primitives) {
				fn_(p);
			}
			for (auto& set : mesh.collision) {
				for (auto& p : set) {
					fn_(p);
				}
			}
			for (auto& [level, set] : mesh.lods) {
				for (auto& p : set) {
					fn_(p);
				}
			}
		}
	}

	void convertAnimations(ref<NeutralScene> scene_, const Up up_, const f32 scale_) {
		for (auto& animation : scene_.animations) {
			for (auto& channel : animation.channels) {
				// cubic channels interleave tangents in the same stride, so every triple maps alike
				if (channel.path == AnimationPath::eTranslation) {
					mapVec3(channel.values, 3, [&](const V3 v_) {
						const auto r = rotate(up_, v_);
						return V3 { r[0] * scale_, r[1] * scale_, r[2] * scale_ };
					});

				} else if (channel.path == AnimationPath::eRotation) {
					mapVec3(channel.values, 4, [&](const V3 v_) { return rotate(up_, v_); });

				} else if (channel.path == AnimationPath::eScale) {
					mapVec3(channel.values, 3, [&](const V3 v_) { return permute(up_, v_); });
				}
			}
		}
	}

	/** IBM' = K * IBM * K^-1 with K = scale * C; C is a signed permutation, so the scale only reaches the translation. */
	void convertSkins(ref<NeutralScene> scene_, const Up up_, const f32 scale_) {
		auto c = std::array<std::array<f32, 3>, 3> {};
		for (auto col = 0uz; col < 3; ++col) {
			auto e = V3 { 0, 0, 0 };
			e[col] = 1.F;
			const auto r = rotate(up_, e);
			for (auto row = 0uz; row < 3; ++row) {
				c[row][col] = r[row];
			}
		}
		for (auto& skin : scene_.skins) {
			for (auto& m : skin.inverseBind) {
				// glm layout: m[column][row]
				auto a = std::array<std::array<f32, 3>, 3> {};
				for (auto i = 0uz; i < 3; ++i) {
					for (auto j = 0uz; j < 3; ++j) {
						for (auto k = 0uz; k < 3; ++k) {
							for (auto l = 0uz; l < 3; ++l) {
								a[i][j] += c[i][k] * m[l][k] * c[j][l];
							}
						}
					}
				}
				const auto b = V3 { m[3][0], m[3][1], m[3][2] };
				for (auto i = 0uz; i < 3; ++i) {
					for (auto j = 0uz; j < 3; ++j) {
						m[j][i] = a[i][j];
					}
					m[3][i] = scale_ * (c[i][0] * b[0] + c[i][1] * b[1] + c[i][2] * b[2]);
				}
			}
		}
	}

	void convert(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext>) {
		const auto schema = makeGeometrySchema();

		const auto axis = settings_.get(schema, "upAxis").as<String>();
		const auto up = axis == "+Z" ? Up::eZ : (axis == "+X" ? Up::eX : Up::eKeep);
		const auto scale = static_cast<f32>(settings_.get(schema, "unitScale").as<f64>());
		const auto pivot = settings_.get(schema, "pivot").as<String>();

		forEachPrimitive(scene_, nullptr, [&](ref<Mesh::Primitive> p_) { convertPrimitive(p_, up, scale); });
		convertAnimations(scene_, up, scale);

		for (auto& node : scene_.nodes) {
			const auto t = rotate(up, V3 { node.translation.x, node.translation.y, node.translation.z });
			node.translation = { t[0] * scale, t[1] * scale, t[2] * scale };

			auto& q = node.rotation._quat;
			const auto v = rotate(up, V3 { q.x, q.y, q.z });
			q.x = v[0];
			q.y = v[1];
			q.z = v[2];

			const auto s = permute(up, V3 { node.scale.x, node.scale.y, node.scale.z });
			node.scale = { s[0], s[1], s[2] };
		}
		convertSkins(scene_, up, scale);

		// pivot moves vertices but not joints or inverse-bind matrices, so skinned meshes keep their origin
		auto skinned = Vector<bool>(scene_.meshes.size(), false);
		for (const auto& node : scene_.nodes) {
			if (node.skin != noIndex && node.mesh < skinned.size()) {
				skinned[node.mesh] = true;
			}
		}

		if (pivot == "source") {
			return;
		}
		// shortcut: pivot uses mesh-local bounds and ignores node transforms, fine for one mesh per root
		auto lo = V3 { std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max(), std::numeric_limits<f32>::max() };
		auto hi = V3 { std::numeric_limits<f32>::lowest(), std::numeric_limits<f32>::lowest(), std::numeric_limits<f32>::lowest() };
		forEachPrimitive(scene_, &skinned, [&](ref<Mesh::Primitive> p_) {
			const auto it = p_.streams.find(Attribute::ePosition);
			const auto* data = it == p_.streams.end() ? nullptr : std::get_if<Vector<f32>>(&it->second.data);
			for (auto i = 0uz; data != nullptr && i + 3 <= data->size(); i += it->second.components) {
				for (auto a = 0uz; a < 3; ++a) {
					lo[a] = std::min(lo[a], (*data)[i + a]);
					hi[a] = std::max(hi[a], (*data)[i + a]);
				}
			}
		});
		if (lo[0] > hi[0]) {
			return;
		}
		const auto offset = V3 { (lo[0] + hi[0]) / 2.F, pivot == "bottom" ? lo[1] : (lo[1] + hi[1]) / 2.F, (lo[2] + hi[2]) / 2.F };
		forEachPrimitive(scene_, &skinned, [&](ref<Mesh::Primitive> p_) {
			if (const auto it = p_.streams.find(Attribute::ePosition); it != p_.streams.end()) {
				if (auto* data = std::get_if<Vector<f32>>(&it->second.data)) {
					mapVec3(*data, it->second.components, [&](const V3 v_) {
						return V3 { v_[0] - offset[0], v_[1] - offset[1], v_[2] - offset[2] };
					});
				}
			}
		});
	}
}
