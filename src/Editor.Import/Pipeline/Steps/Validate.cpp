#include "Validate.hpp"

#include "../../Diagnostic/Codes.hpp"

import Engine.Assets;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	constexpr auto weightTolerance = 1e-3F;
	constexpr auto noLimit = std::numeric_limits<u64>::max();
	constexpr auto maxVertices = u64 { 0xFFFFFFFFull };
	constexpr auto maxStreamBytes = u64 { 1ull << 31 };

	using Streams = DenseMap<Attribute, Stream>;

	[[nodiscard]] u64 elementsOf(ref<const Stream> s_);
	[[nodiscard]] u64 bytesOf(ref<const Stream> s_);
	String checkStreams(ref<const Streams> streams_, const u64 vertices_);
	String checkPrimitive(ref<Mesh::Primitive> p_, const u64 jointCount_, ref<u32> renormalised_);
	[[nodiscard]] engine::diag::Diagnostic invalid(ref<const PartKey> key_, ref<const String> why_);
	void validate(ref<NeutralScene> scene_, ref<const ImportSettings>, ref<StepContext> ctx_);
}

ImportStep hg::editor::import::makeValidateStep() {
	return ImportStep { "validate", stepOrder::validate, &validate };
}

/**/

namespace {
	[[nodiscard]] u64 elementsOf(ref<const Stream> s_) {
		return std::visit([](const auto& v_) { return static_cast<u64>(v_.size()); }, s_.data);
	}

	[[nodiscard]] u64 bytesOf(ref<const Stream> s_) {
		return std::visit([](const auto& v_) { return static_cast<u64>(v_.size() * sizeof(v_[0])); }, s_.data);
	}

	/** Empty on success, else the reason. Checks lengths, byte sizes and finite floats of every stream. */
	String checkStreams(ref<const Streams> streams_, const u64 vertices_) {
		for (const auto& [attribute, stream] : streams_) {
			const auto elements = elementsOf(stream);
			if (stream.components == 0 || elements % stream.components != 0 || elements / stream.components != vertices_) {
				return "stream lengths differ";
			}
			if (bytesOf(stream) > maxStreamBytes) {
				return "stream exceeds 2 GiB";
			}
			if (const auto* f = std::get_if<Vector<f32>>(&stream.data);
				f != nullptr && not std::ranges::all_of(*f, [](const f32 v_) { return std::isfinite(v_); })) {
				return "non-finite value";
			}
		}
		return {};
	}

	/**
	 * Empty on success, else the reason. `jointCount_` is the smallest joint count of every skin that uses the mesh
	 * (`noLimit` when none does). Renormalises weights in place and counts them in `renormalised_`.
	 */
	String checkPrimitive(ref<Mesh::Primitive> p_, const u64 jointCount_, ref<u32> renormalised_) {
		const auto pos = p_.streams.find(Attribute::ePosition);
		if (pos == p_.streams.end() || pos->second.components == 0 || not std::holds_alternative<Vector<f32>>(pos->second.data)) {
			return "no position stream";
		}

		const auto vertices = elementsOf(pos->second) / pos->second.components;
		if (vertices > maxVertices) {
			return "too many vertices";
		}
		if (auto why = checkStreams(p_.streams, vertices); not why.empty()) {
			return why;
		}
		for (const auto& morph : p_.morphs) {
			if (auto why = checkStreams(morph.streams, vertices); not why.empty()) {
				return "morph target: " + why;
			}
		}

		for (const auto i : p_.indices) {
			if (i >= vertices) {
				return "index out of range";
			}
		}
		if ((p_.indices.empty() ? vertices : p_.indices.size()) < 3) {
			return "no triangle";
		}
		if (p_.faceSizes.empty() && (p_.indices.empty() ? vertices : p_.indices.size()) % 3 != 0) {
			return "triangle list is not a multiple of three";
		}

		for (const auto attr : { Attribute::eJoints0, Attribute::eJoints1 }) {
			if (const auto it = p_.streams.find(attr); it != p_.streams.end()) {
				const auto* j = std::get_if<Vector<u16>>(&it->second.data);
				if (j == nullptr) {
					return "joints stream has the wrong type";
				}
				if (std::ranges::any_of(*j, [&](const u16 x_) { return x_ >= jointCount_; })) {
					return "joint out of range";
				}
			}
		}

		auto sets = Vector<ptr<Vector<f32>>> {};
		auto setComponents = Vector<std::size_t> {};
		for (const auto attr : { Attribute::eWeights0, Attribute::eWeights1 }) {
			if (const auto it = p_.streams.find(attr); it != p_.streams.end()) {
				auto* w = std::get_if<Vector<f32>>(&it->second.data);
				if (w == nullptr) {
					return "weights stream has the wrong type";
				}
				sets.push_back(w);
				setComponents.push_back(it->second.components);
			}
		}
		// weights are non-finite-checked by checkStreams; negatives and per-vertex totals over all sets here
		for (auto v = 0uz; v < vertices && not sets.empty(); ++v) {
			auto sum = 0.F;
			for (auto s = 0uz; s < sets.size(); ++s) {
				for (auto c = 0uz; c < setComponents[s]; ++c) {
					const auto w = (*sets[s])[v * setComponents[s] + c];
					if (not(w >= 0.F)) {
						return "negative or non-finite weight";
					}
					sum += w;
				}
			}
			if (not(sum > 0.F)) {
				return "weights sum to zero";
			}
			if (std::abs(sum - 1.F) > weightTolerance) {
				for (auto s = 0uz; s < sets.size(); ++s) {
					for (auto c = 0uz; c < setComponents[s]; ++c) {
						(*sets[s])[v * setComponents[s] + c] /= sum;
					}
				}
				++renormalised_;
			}
		}
		return {};
	}

	[[nodiscard]] engine::diag::Diagnostic invalid(ref<const PartKey> key_, ref<const String> why_) {
		return engine::diag::Diagnostic::error(codes::imp("part-invalid"), std::format("{}: {}", key_, why_));
	}

	/** A mesh whose record already holds a `material` override is not reported again. */
	bool hasMaterialOverride(ref<const StepContext> ctx_, ref<const PartKey> key_) {
		if (ctx_.overrides == nullptr) {
			return false;
		}

		const auto part = ctx_.overrides->find(key_);
		return part != ctx_.overrides->end() && part->second.contains("material");
	}

	void validate(ref<NeutralScene> scene_, ref<const ImportSettings>, ref<StepContext> ctx_) {

		// smallest joint count over every node that pairs the mesh with a skin; no such node: unchecked
		auto jointLimit = Vector<u64>(scene_.meshes.size(), noLimit);
		for (const auto& node : scene_.nodes) {
			if (node.mesh < jointLimit.size() && node.skin < scene_.skins.size()) {
				jointLimit[node.mesh] = std::min<u64>(jointLimit[node.mesh], scene_.skins[node.skin].joints.size());
			}
		}

		for (auto m = 0uz; m < scene_.meshes.size(); ++m) {
			auto& mesh = scene_.meshes[m];
			const auto& key = mesh.key;

			auto why = String {};
			auto renormalised = u32 { 0 };
			if (mesh.primitives.empty()) {
				why = "no primitives";
			}
			for (auto& primitive : mesh.primitives) {
				if (why = checkPrimitive(primitive, jointLimit[m], renormalised); not why.empty()) {
					break;
				}
			}

			if (not why.empty()) {
				reject(ctx_, key, invalid(key, why));

			} else if (renormalised > 0) {
				ctx_.sink.emit(engine::diag::Diagnostic::warning(
					codes::imp("weights-renormalised"),
					std::format("{}: renormalised {} vertices", key, renormalised)
				));
			}

			if (why.empty() && not hasMaterialOverride(ctx_, key)
				&& std::ranges::any_of(mesh.primitives, [](ref<const Mesh::Primitive> p_) { return p_.materialSlot == noIndex; })) {
				auto at = engine::diag::AssetPath { String { ctx_.source }, std::format("overrides/{}/material", key) };
				auto builder = engine::diag::Diagnostic::warning(
					codes::imp("material-missing"),
					std::format("{}: a primitive names no material", key)
				).at(at);
				if (ctx_.defaultMaterial.has_value()) {
					auto edits = Vector<engine::diag::RecordEdit> {};
					edits.push_back({ at, encodeGuid4228(ctx_.defaultMaterial.value()) });
					std::move(builder).fix({
						"assign the default material",
						{},
						engine::diag::Applicability::eMachineApplicable,
						std::move(edits)
					});
				}
				ctx_.sink.emit(std::move(builder));
			}
		}

		for (auto i = 0uz; i < scene_.images.size(); ++i) {
			const auto& image = scene_.images[i];
			if (image.usage != ImageUsage::eCube) {
				continue;
			}
			const auto ok = image.faces.size() == 6uz && image.faces[0].width != 0 &&
				std::ranges::all_of(image.faces, [&](ref<const ImageFace> f_) {
					return f_.width == f_.height && f_.width == image.faces[0].width;
				});
			if (not ok) {
				reject(ctx_, image.key, invalid(image.key, "a cube needs six square faces of one size"));
			}
		}
	}
}
