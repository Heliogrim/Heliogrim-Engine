#include "Tangents.hpp"

#include "../../Diagnostic/Codes.hpp"
#include "GeometrySettings.hpp"
#include "VertexRemap.hpp"

extern "C" {
#include <mikktspace.h>
}

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	struct Input {
		ptr<const f32> pos;
		ptr<const f32> nor;
		ptr<const f32> uv;
		std::size_t posStride;
		std::size_t norStride;
		std::size_t uvStride;
		ptr<const u32> indices;
		std::size_t triangles;
		/** x, y, z, sign per corner. */
		Vector<std::array<f32, 4>> out;
	};

	ref<Input> input(ptr<const SMikkTSpaceContext> ctx_);
	std::size_t cornerVertex(ptr<const SMikkTSpaceContext> ctx_, const int face_, const int vert_);
	int faceCount(ptr<const SMikkTSpaceContext> ctx_);
	int faceSize(ptr<const SMikkTSpaceContext>, const int);
	void position(ptr<const SMikkTSpaceContext> ctx_, float out_[], const int face_, const int vert_);
	void normal(ptr<const SMikkTSpaceContext> ctx_, float out_[], const int face_, const int vert_);
	void texCoord(ptr<const SMikkTSpaceContext> ctx_, float out_[], const int face_, const int vert_);
	void setTangent(ptr<const SMikkTSpaceContext> ctx_, const float tangent_[], const float sign_, const int face_, const int vert_);
	ptr<const Stream> f32Stream(ref<const Mesh::Primitive> p_, const Attribute a_, const u8 minComponents_);
	String invalidReason(ref<const Mesh::Primitive> p_);
	bool recompute(ref<Mesh::Primitive> p_);
	void run(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext> ctx_);
}

ImportStep hg::editor::import::makeTangentsStep() {
	return ImportStep { "tangents", stepOrder::tangents, &run };
}

/**/

namespace {
	/** The C callbacks carry their state as `void*`; this is the only place it is cast back. */
	ref<Input> input(ptr<const SMikkTSpaceContext> ctx_) {
		return *static_cast<ptr<Input>>(ctx_->m_pUserData);
	}

	std::size_t cornerVertex(ptr<const SMikkTSpaceContext> ctx_, const int face_, const int vert_) {
		return input(ctx_).indices[static_cast<std::size_t>(face_) * 3 + static_cast<std::size_t>(vert_)];
	}

	int faceCount(ptr<const SMikkTSpaceContext> ctx_) { return static_cast<int>(input(ctx_).triangles); }

	int faceSize(ptr<const SMikkTSpaceContext>, const int) { return 3; }

	void position(ptr<const SMikkTSpaceContext> ctx_, float out_[], const int face_, const int vert_) {
		const auto& in = input(ctx_);
		const auto* p = in.pos + cornerVertex(ctx_, face_, vert_) * in.posStride;
		std::copy_n(p, 3, out_);
	}

	void normal(ptr<const SMikkTSpaceContext> ctx_, float out_[], const int face_, const int vert_) {
		const auto& in = input(ctx_);
		std::copy_n(in.nor + cornerVertex(ctx_, face_, vert_) * in.norStride, 3, out_);
	}

	void texCoord(ptr<const SMikkTSpaceContext> ctx_, float out_[], const int face_, const int vert_) {
		const auto& in = input(ctx_);
		std::copy_n(in.uv + cornerVertex(ctx_, face_, vert_) * in.uvStride, 2, out_);
	}

	void setTangent(ptr<const SMikkTSpaceContext> ctx_, const float tangent_[], const float sign_, const int face_, const int vert_) {
		input(ctx_).out[static_cast<std::size_t>(face_) * 3 + static_cast<std::size_t>(vert_)] = { tangent_[0], tangent_[1], tangent_[2], sign_ };
	}

	ptr<const Stream> f32Stream(ref<const Mesh::Primitive> p_, const Attribute a_, const u8 minComponents_) {
		const auto it = p_.streams.find(a_);
		if (it == p_.streams.end() || it->second.components < minComponents_ || not std::holds_alternative<Vector<f32>>(it->second.data)) {
			return nullptr;
		}

		return &it->second;
	}

	/** Structural faults only, a missing input is a skip. Checks the index range itself, the step set may run without `Validate`. */
	String invalidReason(ref<const Mesh::Primitive> p_) {
		const auto* pos = f32Stream(p_, Attribute::ePosition, 3);
		if (pos == nullptr) {
			return "tangents need positions";
		}

		if (not p_.faceSizes.empty() || p_.indices.size() % 3 != 0) {
			return "not a triangle list";
		}

		const auto vertices = std::get<Vector<f32>>(pos->data).size() / pos->components;
		if (std::ranges::any_of(p_.indices, [&](const u32 i_) { return i_ >= vertices; })) {
			return "corner index out of range";
		}

		for (const auto a_ : { Attribute::eNormal, Attribute::eUv0 }) {
			const auto* s = f32Stream(p_, a_, 0);
			if (s != nullptr && std::get<Vector<f32>>(s->data).size() / s->components < vertices) {
				return "stream lengths differ";
			}
		}
		return {};
	}

	/** True when the tangents were solved. */
	bool recompute(ref<Mesh::Primitive> p_) {
		const auto* pos = f32Stream(p_, Attribute::ePosition, 3);
		const auto* nor = f32Stream(p_, Attribute::eNormal, 3);
		const auto* uv = f32Stream(p_, Attribute::eUv0, 2);
		auto source0 = p_.indices;
		if (source0.empty()) {
			source0.resize(std::get<Vector<f32>>(pos->data).size() / pos->components);
			std::ranges::iota(source0, 0u);
		}
		auto in = Input {
			std::get<Vector<f32>>(pos->data).data(), std::get<Vector<f32>>(nor->data).data(), std::get<Vector<f32>>(uv->data).data(),
			pos->components, nor->components, uv->components, source0.data(), source0.size() / 3, {}
		};
		in.out.resize(source0.size());

		auto iface = SMikkTSpaceInterface {};
		iface.m_getNumFaces = &faceCount;
		iface.m_getNumVerticesOfFace = &faceSize;
		iface.m_getPosition = &position;
		iface.m_getNormal = &normal;
		iface.m_getTexCoord = &texCoord;
		iface.m_setTSpaceBasic = &setTangent;
		auto ctx = SMikkTSpaceContext { &iface, &in };
		if (genTangSpaceDefault(&ctx) == 0) {
			return false;
		}

		// one output vertex per (source vertex, tangent): mirrored islands split their shared vertices
		auto lookup = DenseMap<std::array<u32, 5>, u32, ArrayHash<5>> {};
		auto source = Vector<u32> {};
		auto tangents = Vector<f32> {};
		auto indices = Vector<u32>(source0.size());
		for (auto c = 0uz; c < indices.size(); ++c) {
			const auto& t = in.out[c];
			const auto key = std::array<u32, 5> {
				source0[c], std::bit_cast<u32>(t[0]), std::bit_cast<u32>(t[1]), std::bit_cast<u32>(t[2]), std::bit_cast<u32>(t[3])
			};
			const auto [it, fresh] = lookup.try_emplace(key, static_cast<u32>(source.size()));
			if (fresh) {
				source.push_back(source0[c]);
				tangents.insert(tangents.end(), t.begin(), t.end());
			}
			indices[c] = it->second;
		}
		dropMorphShading(p_);
		remapVertices(p_, source, std::move(indices));
		p_.streams.insert_or_assign(Attribute::eTangent, Stream { 4, std::move(tangents) });
		return true;
	}

	void run(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext> ctx_) {
		const auto schema = makeGeometrySchema();
		if (settings_.get(schema, "tangents").as<String>() != "recompute") {
			return;
		}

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
				if ((bad = invalidReason(*p)).size() > 0) {
					break;
				}
			}
			if (not bad.empty()) {
				reject(ctx_, mesh.key, engine::diag::Diagnostic::error(codes::imp("part-invalid"), std::format("{}: {}", mesh.key, bad)));
				continue;
			}

			auto skipped = 0uz;
			for (auto* p : all) {
				if (f32Stream(*p, Attribute::eNormal, 3) == nullptr || f32Stream(*p, Attribute::eUv0, 2) == nullptr || not recompute(*p)) {
					++skipped;
				}
			}
			if (skipped > 0) {
				ctx_.sink.emit(engine::diag::Diagnostic::warning(
					codes::imp("tangents-skipped"),
					std::format("{}: {} primitives keep no tangents (missing normals or uv0, or the solve failed)", mesh.key, skipped)
				));
			}
		}
	}
}
