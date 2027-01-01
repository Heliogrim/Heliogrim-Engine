#include <filesystem>
#include <Engine.Common/String/Utf8String.hpp>

/**/

#include "PipeName.hpp"

#include "Codes.hpp"

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::editor::agent;
using namespace hg::engine::diag;
using namespace hg;

Result<String, Diagnostic> hg::editor::agent::pipeName(ref<const std::filesystem::path> projectRoot_) {

	auto error = std::error_code {};
	auto path = std::filesystem::weakly_canonical(std::filesystem::absolute(projectRoot_, error), error);
	if (not path.has_filename()) {
		path = path.parent_path();
	}

	const auto utf8 = toUtf8(path);
	if (error || projectRoot_.empty() || not utf8.has_value()) {
		return Diagnostic::error(codes::agt("project-path"), "the project path cannot be resolved");
	}

	auto key = toByteString(*utf8);
	for (auto& c : key) {
		if (c >= 'A' && c <= 'Z') {
			c = static_cast<char>(c - 'A' + 'a');
		}
	}

	return std::format(R"(\\.\pipe\heliogrim-agent-{:016x})", hash::fnv1a(std::string_view { key }));
}
