#include "Optimize.hpp"

#include <meshoptimizer.h>

#include "../../Diagnostic/Codes.hpp"
#include "VertexRemap.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	std::size_t vertexCount(ref<const Mesh::Primitive> p_);
	String invalidReason(ref<const Mesh::Primitive> p_);
	void optimise(ref<Mesh::Primitive> p_);
	void run(ref<NeutralScene> scene_, ref<const ImportSettings>, ref<StepContext> ctx_);
}

ImportStep hg::editor::import::makeOptimizeStep() {
	return ImportStep { "optimize", stepOrder::optimize, &run };
}

/**/

namespace {
	/** Vertex count of the primitive, 0 when it has no usable positions. */
	std::size_t vertexCount(ref<const Mesh::Primitive> p_) {
		const auto it = p_.streams.find(Attribute::ePosition);
		const auto* data = it == p_.streams.end() ? nullptr : std::get_if<Vector<f32>>(&it->second.data);
		return data == nullptr || it->second.components == 0 ? 0uz : data->size() / it->second.components;
	}

	/** Why the primitive cannot be optimised; empty when it can. `Validate` and `Triangulate` should make this unreachable. */
	String invalidReason(ref<const Mesh::Primitive> p_) {
		const auto vertices = vertexCount(p_);
		if (not p_.faceSizes.empty() || p_.indices.size() % 3 != 0 || (p_.indices.empty() && vertices % 3 != 0)) {
			return "not a triangle list";
		}

		if (std::ranges::any_of(p_.indices, [&](const u32 i_) { return i_ >= vertices; })) {
			return "corner index out of range";
		}

		return {};
	}

	void optimise(ref<Mesh::Primitive> p_) {
		const auto vertices = vertexCount(p_);
		auto indices = p_.indices;
		if (indices.empty()) {
			indices.resize(vertices);
			std::ranges::iota(indices, 0u);
		}

		auto cached = Vector<u32>(indices.size());
		meshopt_optimizeVertexCache(cached.data(), indices.data(), indices.size(), vertices);

		// fetch order only: the streams are separate, so use the remap form instead of the interleaved one
		auto remap = Vector<u32>(vertices);
		const auto unique = meshopt_optimizeVertexFetchRemap(remap.data(), cached.data(), cached.size(), vertices);
		auto fetched = Vector<u32>(cached.size());
		meshopt_remapIndexBuffer(fetched.data(), cached.data(), cached.size(), remap.data());

		auto source = Vector<u32>(unique);
		for (auto v = 0uz; v < vertices; ++v) {
			if (remap[v] != ~0u) {
				source[remap[v]] = static_cast<u32>(v);
			}
		}
		remapVertices(p_, source, std::move(fetched));
	}

	void run(ref<NeutralScene> scene_, ref<const ImportSettings>, ref<StepContext> ctx_) {
		for (auto& mesh : scene_.meshes) {
			auto all = Vector<ptr<Mesh::Primitive>> {};
			for (auto& p : mesh.primitives) {
				all.push_back(&p);
			}
			for (auto& [level, set] : mesh.lods) {
				for (auto& p : set) {
					all.push_back(&p);
				}
			}

			auto bad = String {};
			for (const auto* p : all) {
				if (vertexCount(*p) > 0 && (bad = invalidReason(*p)).size() > 0) {
					break;
				}
			}
			if (not bad.empty()) {
				reject(ctx_, mesh.key, engine::diag::Diagnostic::error(codes::imp("part-invalid"), std::format("{}: {}", mesh.key, bad)));
				continue;
			}

			for (auto* p : all) {
				if (vertexCount(*p) > 0) {
					optimise(*p);
				}
			}
		}
	}
}
