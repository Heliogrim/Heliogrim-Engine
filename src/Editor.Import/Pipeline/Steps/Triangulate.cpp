#include "Triangulate.hpp"

#include "../../Diagnostic/Codes.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	struct Counts {
		u64 polygons = 0;
		u64 triangles = 0;
	};

	String invalidReason(ref<const Mesh::Primitive> p_);
	void triangulate(ref<Mesh::Primitive> p_, ref<Counts> counts_);
	void run(ref<NeutralScene> scene_, ref<const ImportSettings>, ref<StepContext> ctx_);
}

ImportStep hg::editor::import::makeTriangulateStep() {
	return ImportStep { "triangulate", stepOrder::triangulate, &run };
}

/**/

namespace {
	/** Why a primitive cannot be triangulated; empty when it can. */
	String invalidReason(ref<const Mesh::Primitive> p_) {
		const auto it = p_.streams.find(Attribute::ePosition);
		const auto* data = it == p_.streams.end() ? nullptr : std::get_if<Vector<f32>>(&it->second.data);
		const auto vertices = data == nullptr || it->second.components == 0 ? 0uz : data->size() / it->second.components;
		if (std::ranges::any_of(p_.indices, [&](const u32 i_) { return i_ >= vertices; })) {
			return "corner index out of range";
		}

		auto corners = 0uz;
		for (const auto size : p_.faceSizes) {
			if (size < 3) {
				return "face with fewer than 3 corners";
			}

			corners += size;
		}
		if (corners != (p_.indices.empty() ? vertices : p_.indices.size())) {
			return "face sizes do not match the corner count";
		}

		return {};
	}

	/** Pre: `invalidReason` is empty. */
	void triangulate(ref<Mesh::Primitive> p_, ref<Counts> counts_) {
		const auto corner = [&](const u64 k_) { return p_.indices.empty() ? static_cast<u32>(k_) : p_.indices[k_]; };
		auto out = Vector<u32> {};
		auto at = u64 { 0 };
		for (const auto size : p_.faceSizes) {
			// shortcut: fan split, exact for convex polygons only; ear clipping at W49.3 when FBX/OBJ n-gons arrive
			for (auto i = 1u; i + 1 < size; ++i) {
				out.push_back(corner(at));
				out.push_back(corner(at + i));
				out.push_back(corner(at + i + 1));
			}
			counts_.polygons += size > 3 ? 1 : 0;
			counts_.triangles += size > 3 ? size - 2 : 0;
			at += size;
		}
		p_.indices = std::move(out);
		p_.faceSizes.clear();
	}

	void run(ref<NeutralScene> scene_, ref<const ImportSettings>, ref<StepContext> ctx_) {
		for (auto& mesh : scene_.meshes) {
			auto all = Vector<ptr<Mesh::Primitive>> {};
			for (auto& p : mesh.primitives) {
				all.push_back(&p);
			}
			for (auto& set : mesh.collision) {
				for (auto& p : set) {
					all.push_back(&p);
				}
			}
			for (auto& [level, set] : mesh.lods) {
				for (auto& p : set) {
					all.push_back(&p);
				}
			}

			// all or nothing per part: a bad primitive rejects the mesh before anything is rewritten
			auto bad = String {};
			for (const auto* p : all) {
				if (not p->faceSizes.empty() && (bad = invalidReason(*p)).size() > 0) {
					break;
				}
			}
			if (not bad.empty()) {
				reject(ctx_, mesh.key, engine::diag::Diagnostic::error(codes::imp("part-invalid"), std::format("{}: {}", mesh.key, bad)));
				continue;
			}

			auto counts = Counts {};
			for (auto* p : all) {
				if (not p->faceSizes.empty()) {
					triangulate(*p, counts);
				}
			}
			if (counts.polygons > 0) {
				ctx_.sink.emit(engine::diag::Diagnostic::note(
					codes::imp("polygons-triangulated"),
					std::format("{}: split {} polygons into {} triangles", mesh.key, counts.polygons, counts.triangles)
				));
			}
		}
	}
}
