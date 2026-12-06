#include "PartsMode.hpp"

#include "GeometrySettings.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	struct Affine {
		std::array<f32, 9> m { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
		std::array<f32, 3> t { 0, 0, 0 };

		[[nodiscard]] std::array<f32, 3> point(ref<const std::array<f32, 3>> v_) const {
			return { dir(v_)[0] + t[0], dir(v_)[1] + t[1], dir(v_)[2] + t[2] };
		}

		[[nodiscard]] std::array<f32, 3> dir(ref<const std::array<f32, 3>> v_) const {
			return {
				m[0] * v_[0] + m[1] * v_[1] + m[2] * v_[2],
				m[3] * v_[0] + m[4] * v_[1] + m[5] * v_[2],
				m[6] * v_[0] + m[7] * v_[1] + m[8] * v_[2]
			};
		}

		[[nodiscard]] f32 determinant() const {
			return m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
		}
	};

	Affine compose(ref<const Affine> p_, ref<const Affine> c_);
	Affine local(ref<const Node> n_);
	Affine world(ref<const NeutralScene> scene_, const u32 node_);
	u32 rootOf(ref<const NeutralScene> scene_, u32 node_);
	void bake(ref<Mesh::Primitive> p_, ref<const Affine> a_);
	String rootSegment(ref<const Node> root_);
	void bakeAll(ref<Mesh> mesh_, ref<const Affine> a_);
	void merge(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext>);
}

ImportStep hg::editor::import::makePartsModeStep() {
	return ImportStep { "partsMode", stepOrder::partsMode, &merge };
}

/**/

namespace {
	Affine compose(ref<const Affine> p_, ref<const Affine> c_) {
		auto out = Affine {};
		for (auto r = 0uz; r < 3; ++r) {
			for (auto c = 0uz; c < 3; ++c) {
				out.m[r * 3 + c] = p_.m[r * 3] * c_.m[c] + p_.m[r * 3 + 1] * c_.m[3 + c] + p_.m[r * 3 + 2] * c_.m[6 + c];
			}
		}
		out.t = p_.point(c_.t);
		return out;
	}

	Affine local(ref<const Node> n_) {
		const auto& q = n_.rotation._quat;
		const auto x = q.x, y = q.y, z = q.z, w = q.w;
		auto a = Affine {};
		a.m = {
			1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
			2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
			2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)
		};
		const auto s = std::array<f32, 3> { n_.scale.x, n_.scale.y, n_.scale.z };
		for (auto r = 0uz; r < 3; ++r) {
			for (auto c = 0uz; c < 3; ++c) {
				a.m[r * 3 + c] *= s[c];
			}
		}
		a.t = { n_.translation.x, n_.translation.y, n_.translation.z };
		return a;
	}

	Affine world(ref<const NeutralScene> scene_, const u32 node_) {
		auto chain = Vector<u32> {};
		// the bound also stops parent cycles from file data
		for (auto at = node_; at < scene_.nodes.size() && chain.size() <= scene_.nodes.size(); at = scene_.nodes[at].parent) {
			chain.push_back(at);
		}
		auto out = Affine {};
		for (const auto at : chain | std::views::reverse) {
			out = compose(out, local(scene_.nodes[at]));
		}
		return out;
	}

	u32 rootOf(ref<const NeutralScene> scene_, u32 node_) {
		for (auto i = 0uz; i < scene_.nodes.size(); ++i) {
			const auto parent = scene_.nodes[node_].parent;
			if (parent >= scene_.nodes.size()) {
				break;
			}

			node_ = parent;
		}
		return node_;
	}

	/** shortcut: normals use the linear part as is, exact for uniform scale only; use the inverse transpose for shear */
	void bake(ref<Mesh::Primitive> p_, ref<const Affine> a_) {
		for (auto& [attribute, stream] : p_.streams) {
			auto* data = std::get_if<Vector<f32>>(&stream.data);
			const auto isPosition = attribute == Attribute::ePosition;
			if (data == nullptr || stream.components < 3 || not (isPosition || attribute == Attribute::eNormal || attribute == Attribute::eTangent)) {
				continue;
			}

			for (auto i = 0uz; i + 3 <= data->size(); i += stream.components) {
				const auto v = std::array<f32, 3> { (*data)[i], (*data)[i + 1], (*data)[i + 2] };
				auto r = isPosition ? a_.point(v) : a_.dir(v);
				if (not isPosition) {
					const auto len = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
					for (auto& c : r) {
						c = len > 0.F ? c / len : c;
					}
				}
				std::ranges::copy(r, data->begin() + static_cast<std::ptrdiff_t>(i));
			}
		}
		if (a_.determinant() < 0.F) {
			// mirrored: the bitangent flips with the handedness
			// shortcut: morph deltas not baked by the node transform, bake when W49.5 writes morphs
			if (const auto it = p_.streams.find(Attribute::eTangent); it != p_.streams.end() && it->second.components >= 4) {
				if (auto* data = std::get_if<Vector<f32>>(&it->second.data)) {
					for (auto i = 3uz; i < data->size(); i += it->second.components) {
						(*data)[i] = -(*data)[i];
					}
				}
			}
			if (p_.indices.empty()) {
				// unindexed: corner k is vertex k, make that explicit so the flip below applies
				const auto& pos = p_.streams.at(Attribute::ePosition);
				p_.indices.resize(std::get<Vector<f32>>(pos.data).size() / static_cast<std::size_t>(pos.components));
				std::ranges::iota(p_.indices, 0u);
			}
			// keep the faces front-facing: triangles swap, polygon faces keep the first corner and reverse the rest
			if (p_.faceSizes.empty()) {
				for (auto i = 0uz; i + 3 <= p_.indices.size(); i += 3) {
					std::swap(p_.indices[i + 1], p_.indices[i + 2]);
				}
			} else {
				auto at = 0uz;
				for (const auto size : p_.faceSizes) {
					if (size == 0 || at + size > p_.indices.size()) {
						break;// malformed sizes: Triangulate reports them
					}
					std::ranges::reverse(p_.indices.begin() + static_cast<std::ptrdiff_t>(at + 1), p_.indices.begin() + static_cast<std::ptrdiff_t>(at + size));
					at += size;
				}
			}
		}
	}

	/** Key segment of a root node, as `makePartKeys` built it (`#<index>` for repeated or empty names). */
	String rootSegment(ref<const Node> root_) {
		constexpr StringView prefix = "node:/";
		return root_.key.starts_with(prefix) ? root_.key.substr(prefix.size()) : root_.name;
	}

	void bakeAll(ref<Mesh> mesh_, ref<const Affine> a_) {
		for (auto& p : mesh_.primitives) {
			bake(p, a_);
		}
		for (auto& set : mesh_.collision) {
			for (auto& p : set) {
				bake(p, a_);
			}
		}
		for (auto& [level, set] : mesh_.lods) {
			for (auto& p : set) {
				bake(p, a_);
			}
		}
	}

	void merge(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext>) {
		const auto schema = makeGeometrySchema();
		const auto mode = settings_.get(schema, "partsMode").as<String>();
		if (mode != "merge" && mode != "byHierarchy") {
			return;
		}

		const auto bakeTransforms = settings_.get(schema, "bakeNodeTransform").as<bool>();

		struct Group {
			String segment;
			Mesh mesh;
		};
		// ordered groups keep the output stable
		auto groups = Vector<Group> {};
		auto groupOfRoot = DenseMap<u32, u32> {};
		auto kept = Vector<Mesh> {};
		auto keptIndex = DenseMap<u32, u32> {};
		auto referenced = Vector<bool>(scene_.meshes.size(), false);

		for (auto n = 0u; n < scene_.nodes.size(); ++n) {
			auto& node = scene_.nodes[n];
			if (node.mesh >= scene_.meshes.size()) {
				continue;
			}

			referenced[node.mesh] = true;
			if (node.skin != noIndex) {
				// skinned meshes stay parts of their own: their vertices follow the joints, not the node
				const auto [it, fresh] = keptIndex.try_emplace(node.mesh, static_cast<u32>(kept.size()));
				if (fresh) {
					kept.push_back(scene_.meshes[node.mesh]);
				}
				node.mesh = it->second;
				continue;
			}

			const auto root = mode == "merge" ? 0u : rootOf(scene_, n);
			const auto [git, freshGroup] = groupOfRoot.try_emplace(root, static_cast<u32>(groups.size()));
			if (freshGroup) {
				groups.push_back(Group { .segment = mode == "merge" ? String {} : rootSegment(scene_.nodes[root]), .mesh = {} });
				groups.back().mesh.name = (mode == "merge" ? scene_.meshes[node.mesh].name : scene_.nodes[root].name) + ".merged";
			}
			auto& group = groups[git->second];
			auto source = scene_.meshes[node.mesh];
			bakeAll(source, bakeTransforms ? world(scene_, n) : Affine {});
			std::ranges::move(source.primitives, std::back_inserter(group.mesh.primitives));
			std::ranges::move(source.collision, std::back_inserter(group.mesh.collision));
			for (auto& [level, set] : source.lods) {
				std::ranges::move(set, std::back_inserter(group.mesh.lods[level]));
			}
			node.mesh = noIndex;
		}
		// a mesh no node uses has no place to be merged into: keep it untouched
		auto unreferenced = Vector<u32> {};
		for (auto m = 0u; m < scene_.meshes.size(); ++m) {
			if (not referenced[m]) {
				unreferenced.push_back(m);
			}
		}

		auto meshes = Vector<Mesh> {};
		for (auto& group : groups) {
			const auto merged = group.segment.empty() ? String { "#merged" } : group.segment + "/#merged";
			group.mesh.key = "mesh:/" + merged;
			scene_.nodes.push_back(Node {
				.key = "node:/" + merged, .name = group.mesh.name, .mesh = static_cast<u32>(meshes.size())
			});
			meshes.push_back(std::move(group.mesh));
		}
		const auto base = static_cast<u32>(meshes.size());
		for (auto& node : scene_.nodes) {
			if (node.skin != noIndex && node.mesh < kept.size()) {
				node.mesh += base;
			}
		}
		std::ranges::move(kept, std::back_inserter(meshes));
		for (const auto m : unreferenced) {
			meshes.push_back(std::move(scene_.meshes[m]));
		}
		scene_.meshes = std::move(meshes);
	}
}
