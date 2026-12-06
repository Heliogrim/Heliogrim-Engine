#include "FoldParts.hpp"
#include "GeometrySettings.hpp"

#include "../../Diagnostic/Codes.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	constexpr StringView collisionPrefix = "UCX_";

	constexpr StringView lodInfix = "_LOD";

	struct Lod {
		String base;
		u32 level;
	};

	bool allDigits(const StringView s_);
	Vector<String> collisionTargets(const StringView name_);
	Opt<Lod> lodOf(const StringView name_);
	void fold(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext> ctx_);
}

ImportStep hg::editor::import::makeFoldPartsStep() {
	return ImportStep { "foldParts", stepOrder::foldParts, &fold };
}

/**/

namespace {
	bool allDigits(const StringView s_) {
		return not s_.empty() && std::ranges::all_of(s_, [](const char c_) { return c_ >= '0' && c_ <= '9'; });
	}

	/** `UCX_<Name>[_nn]` to `<Name>` candidates, longest first. */
	Vector<String> collisionTargets(const StringView name_) {
		auto rest = name_.substr(collisionPrefix.size());
		auto out = Vector<String> { String { rest } };
		if (const auto cut = rest.rfind('_'); cut != StringView::npos && allDigits(rest.substr(cut + 1))) {
			out.emplace_back(rest.substr(0, cut));
		}
		return out;
	}

	Opt<Lod> lodOf(const StringView name_) {
		const auto at = name_.rfind(lodInfix);
		if (at == StringView::npos || at == 0 || not allDigits(name_.substr(at + lodInfix.size()))) {
			return None;
		}
		const auto digits = name_.substr(at + lodInfix.size());
		auto level = u32 { 0 };
		if (std::from_chars(digits.data(), digits.data() + digits.size(), level).ec != std::errc {}) {
			return None;
		}
		return Lod { String { name_.substr(0, at) }, level };
	}

	void fold(ref<NeutralScene> scene_, ref<const ImportSettings> settings_, ref<StepContext> ctx_) {
		const auto schema = makeGeometrySchema();
		const auto collision = settings_.get(schema, "foldCollision").as<bool>();
		const auto lods = settings_.get(schema, "foldLods").as<bool>();

		const auto isCollision = [&](ref<const Mesh> m_) { return collision && m_.name.starts_with(collisionPrefix); };
		const auto isLod = [&](ref<const Mesh> m_) { return lods && lodOf(m_.name).has_value(); };

		// only meshes that are not themselves foldable can receive parts
		auto byName = DenseMap<String, u32> {};
		for (auto i = 0u; i < scene_.meshes.size(); ++i) {
			const auto& mesh = scene_.meshes[i];
			if (not mesh.name.empty() && not isCollision(mesh) && not isLod(mesh)) {
				byName.try_emplace(mesh.name, i);
			}
		}

		for (auto& mesh : scene_.meshes) {
			if (isCollision(mesh)) {
				for (const auto& target : collisionTargets(mesh.name)) {
					if (const auto it = byName.find(target); it != byName.end()) {
						scene_.meshes[it->second].collision.push_back(std::move(mesh.primitives));
						ctx_.rejected.insert(mesh.key);
						break;
					}
				}

			} else if (isLod(mesh)) {
				const auto lod = *lodOf(mesh.name);
				if (const auto it = byName.find(lod.base); it != byName.end()) {
					auto& levels = scene_.meshes[it->second].lods;
					if (levels.contains(lod.level)) {
						reject(
							ctx_,
							mesh.key,
							engine::diag::Diagnostic::error(codes::imp("part-invalid"), std::format("{}: duplicate LOD level {}", mesh.key, lod.level))
						);

					} else {
						levels.emplace(lod.level, std::move(mesh.primitives));
						ctx_.rejected.insert(mesh.key);
					}
				}
			}
		}
	}
}
