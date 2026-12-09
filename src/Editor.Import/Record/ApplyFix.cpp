#include "ApplyFix.hpp"

#include <Engine.Common/String/Utf8String.hpp>

#include "../Diagnostic/Codes.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	struct Target {
		StringView part;
		StringView name;
		Override value;
	};

	/** `None` unless the bytes are valid UTF-8 naming a path. */
	[[nodiscard]] Opt<std::filesystem::path> fromUtf8(const StringView text_) {
		const auto text = fromByteString(text_);
		return text.has_value() ? pathFromUtf8(*text) : None;
	}

	[[nodiscard]] bool isGuidKey(const StringView name_) {
		return name_ == "material" || name_.starts_with("slot:");
	}
}

Result<void, engine::diag::Diagnostic> hg::editor::import::applyFix(ref<ImportRecord> record_, ref<const engine::diag::Fix> fix_) {
	if (record_.readOnly) {
		return Unexpected<engine::diag::Diagnostic> {
			engine::diag::Diagnostic::error(codes::imp("record-read-only"), "the import record loaded read-only and cannot be edited")
		};
	}

	if (fix_.recordEdits.empty()) {
		// no existing code names "fix does not apply"; input-unmapped (no mapping for the input) is the closest
		return Unexpected<engine::diag::Diagnostic> {
			engine::diag::Diagnostic::error(
				codes::imp("input-unmapped"),
				"the fix has no record edits and cannot be applied to an import record"
			)
		};
	}

	constexpr StringView prefix = "overrides/";
	const auto sourceNative = std::filesystem::path { record_.source.path.native() };

	// check every path first, then write
	auto targets = Vector<Target> {};
	for (const auto& edit : fix_.recordEdits) {
		const auto unknown = [&](ref<const String> why_) {
			return Unexpected<engine::diag::Diagnostic> {
				engine::diag::Diagnostic::error(codes::imp("record-path-unknown"), std::format("'{}': {}", edit.at.recordPath, why_))
			};
		};

		if (not sourceNative.empty()) {
			const auto named = fromUtf8(edit.at.url);
			if (not named.has_value()) {
				return unknown("the url is not valid UTF-8");
			}

			if (named->generic_u8string() != sourceNative.generic_u8string()) {
				return unknown("the url names another source");
			}
		}

		const StringView path = edit.at.recordPath;
		if (not path.starts_with(prefix)) {
			return unknown("only overrides/<part key>/<name> is supported");
		}

		const auto rest = path.substr(prefix.size());
		// part keys contain '/', the name is whatever follows the last one
		const auto split = rest.rfind('/');
		if (split == StringView::npos || split == 0uz || split + 1uz == rest.size()) {
			return unknown("expected overrides/<part key>/<name>");
		}

		const auto part = rest.substr(0uz, split);
		if (not record_.partMap.contains(String { part })) {
			return unknown("the record has no such part");
		}

		const auto name = rest.substr(split + 1uz);
		if (not isGuidKey(name)) {
			targets.push_back({ part, name, Override { edit.value } });
			continue;
		}

		const auto guid = try_decode_guid4228(edit.value);
		if (not guid.has_value()) {
			// the value is no mapping for a guid key; input-unmapped is the closest existing code
			return Unexpected<engine::diag::Diagnostic> {
				engine::diag::Diagnostic::error(
					codes::imp("input-unmapped"),
					std::format("'{}': '{}' is not a guid", edit.at.recordPath, edit.value)
				)
			};
		}

		targets.push_back({ part, name, Override { guid.value() } });
	}

	for (auto& target : targets) {
		record_.overrides[String { target.part }].insert_or_assign(String { target.name }, std::move(target.value));
	}
	return {};
}
