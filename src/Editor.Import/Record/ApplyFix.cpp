#include "ApplyFix.hpp"

#include "../Diagnostic/Codes.hpp"

#include <Engine.Common/String/Convert.hpp>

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

	[[nodiscard]] std::filesystem::path fromUtf8(const StringView text_) {
		return std::filesystem::path { std::u8string { reinterpret_cast<ptr<const char8_t>>(text_.data()), text_.size() } };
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
			engine::diag::Diagnostic::error(codes::imp("input-unmapped"), "the fix has no record edits and cannot be applied to an import record")
		};
	}

	constexpr StringView prefix = "overrides/";
	const auto sourceUrl = pathToUtf8(std::filesystem::path { record_.source.path.native() });

	// check every path first, then write
	auto targets = Vector<Target> {};
	for (const auto& edit : fix_.recordEdits) {
		const auto unknown = [&](ref<const String> why_) {
			return Unexpected<engine::diag::Diagnostic> {
				engine::diag::Diagnostic::error(codes::imp("record-path-unknown"), std::format("'{}': {}", edit.at.recordPath, why_))
			};
		};

		if (not sourceUrl.empty() && pathToUtf8(fromUtf8(edit.at.url)) != sourceUrl) {
			return unknown("the url names another source");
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
				engine::diag::Diagnostic::error(codes::imp("input-unmapped"), std::format("'{}': '{}' is not a guid", edit.at.recordPath, edit.value))
			};
		}
		targets.push_back({ part, name, Override { guid.value() } });
	}

	for (auto& target : targets) {
		record_.overrides[String { target.part }].insert_or_assign(String { target.name }, std::move(target.value));
	}
	return {};
}
