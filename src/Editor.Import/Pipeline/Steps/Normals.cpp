#include "Normals.hpp"

#include <meshoptimizer.h>

#include "GeometrySettings.hpp"
#include "VertexRemap.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	using V3 = math::vec3;

	V3 normalise(const V3 v_);
	void recompute(ref<Mesh::Primitive> p_, const f32 cosLimit_);
	void run(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext>);
}

ImportStep hg::editor::import::makeNormalsStep() {
	return ImportStep { "normals", stepOrder::normals, &run };
}

/**/

namespace {
	/** Zero stays zero. */
	V3 normalise(const V3 v_) {
		const auto len = std::sqrt(v_.dot(v_));
		return len > 0.F ? V3 { v_.x / len, v_.y / len, v_.z / len } : v_;
	}

	/** Pre: positions exist, a triangle list, and every index is below the vertex count (`run` checks all three). */
	void recompute(ref<Mesh::Primitive> p_, const f32 cosLimit_) {
		const auto& pos = std::get<Vector<f32>>(p_.streams.at(Attribute::ePosition).data);
		const auto stride = static_cast<std::size_t>(p_.streams.at(Attribute::ePosition).components);
		const auto vertexCount = pos.size() / stride;
		const auto at = [&](const u32 v_) { return V3 { pos[v_ * stride], pos[v_ * stride + 1], pos[v_ * stride + 2] }; };

		auto indices = p_.indices;
		if (indices.empty()) {
			indices.resize(vertexCount);
			std::ranges::iota(indices, 0u);
		}
		const auto triangles = indices.size() / 3;

		// smoothing runs over welded positions, so a uv or material seam does not split the normal
		auto weld = Vector<u32>(indices.size());
		meshopt_generateShadowIndexBuffer(
			weld.data(), indices.data(), indices.size(), pos.data(), vertexCount, sizeof(f32) * 3, stride * sizeof(f32)
		);

		auto faceNormal = Vector<V3>(triangles);
		auto incident = Vector<Vector<u32>>(vertexCount);
		for (auto t = 0uz; t < triangles; ++t) {
			const auto a = at(indices[t * 3]);
			faceNormal[t] = normalise((at(indices[t * 3 + 1]) - a).crossed(at(indices[t * 3 + 2]) - a));
			for (auto c = 0uz; c < 3; ++c) {
				incident[weld[t * 3 + c]].push_back(static_cast<u32>(t * 3 + c));
			}
		}

		// corner angle at the vertex, the weight of its face in the vertex normal
		const auto cornerAngle = [&](const u32 corner_) {
			const auto t = corner_ / 3;
			const auto c = corner_ % 3;
			const auto o = at(indices[t * 3 + c]);
			const auto e0 = normalise(at(indices[t * 3 + (c + 1) % 3]) - o);
			const auto e1 = normalise(at(indices[t * 3 + (c + 2) % 3]) - o);
			return std::acos(std::clamp(e0.dot(e1), -1.F, 1.F));
		};

		auto lookup = DenseMap<std::array<u32, 4>, u32, ArrayHash<4>> {};
		auto source = Vector<u32> {};
		auto normals = Vector<f32> {};
		auto out = Vector<u32>(indices.size());
		for (auto corner = 0u; corner < indices.size(); ++corner) {
			const auto v = indices[corner];
			const auto own = faceNormal[corner / 3];
			auto sum = V3 {};
			for (const auto other : incident[weld[corner]]) {
				const auto n = faceNormal[other / 3];
				if (own.dot(n) >= cosLimit_) {
					const auto w = cornerAngle(other);
					sum = V3 { sum.x + n.x * w, sum.y + n.y * w, sum.z + n.z * w };
				}
			}
			sum = normalise(sum);
			if (sum.dot(sum) == 0.F) {
				sum = V3 { 0.F, 1.F, 0.F };
			}

			const auto key = std::array<u32, 4> {
				v, std::bit_cast<u32>(sum.x), std::bit_cast<u32>(sum.y), std::bit_cast<u32>(sum.z)
			};
			const auto [it, fresh] = lookup.try_emplace(key, static_cast<u32>(source.size()));
			if (fresh) {
				source.push_back(v);
				normals.insert(normals.end(), { sum.x, sum.y, sum.z });
			}
			out[corner] = it->second;
		}

		dropMorphShading(p_);
		remapVertices(p_, source, std::move(out));
		p_.streams.insert_or_assign(Attribute::eNormal, Stream { 3, std::move(normals) });
	}

	void run(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext>) {
		const auto schema = makeGeometrySchema();
		if (settings_.get(schema, "normals").as<String>() != "recompute") {
			return;
		}
		const auto angle = settings_.get(schema, "normalAngle").as<f64>();
		const auto cosLimit = static_cast<f32>(std::cos(angle * std::numbers::pi / 180.0));

		const auto apply = [&](ref<Mesh::Primitive> p_) {
			const auto it = p_.streams.find(Attribute::ePosition);
			if (it == p_.streams.end() || it->second.components < 3 || not std::holds_alternative<Vector<f32>>(it->second.data)) {
				return;
			}

			// own check, the step set may run without `Validate`; a malformed primitive keeps its normals and `Validate` reports it
			const auto vertices = std::get<Vector<f32>>(it->second.data).size() / it->second.components;
			if (not p_.faceSizes.empty() || p_.indices.size() % 3 != 0 || std::ranges::any_of(p_.indices, [&](const u32 i_) { return i_ >= vertices; })) {
				return;
			}
			recompute(p_, cosLimit);
		};
		for (auto& mesh : scene_.meshes) {
			for (auto& p : mesh.primitives) {
				apply(p);
			}
			for (auto& [level, set] : mesh.lods) {
				for (auto& p : set) {
					apply(p);
				}
			}
		}
	}
}
