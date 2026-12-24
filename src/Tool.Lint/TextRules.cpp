module;

#include <algorithm>
#include <utility>

module Tool.Lint;

import Engine.Common;

import :Context;
import :TextRules;

using namespace hg::tool::lint;
using namespace hg;

void hg::tool::lint::checkLines(ref<Context> context_) {
	ref<const Source> source = context_.source;

	for (auto i = u32 { 1 }; i <= source.lineCount(); ++i) {
		auto line = source.line(i);
		const auto offset = offsetOf(source, line);
		// the `\r`s of a last line of blanks end nothing, they go with the blanks
		if (const auto tail = source.text().substr(offset); i == source.lineCount() && isBlankLine(tail)) {
			line = tail;
		}

		const auto last = line.find_last_not_of(" \t\r\v\f");
		const auto kept = static_cast<u32>(last == npos ? 0 : last + 1);
		if (kept < line.size() && not isInside(source, offset + kept, TokenKind::eString)) {
			// removing the blanks after a `\` would continue the line
			const auto continued = kept > 0 && line[kept - 1] == '\\';
			const auto length = static_cast<u32>(line.size() - kept);
			auto fix = Opt<Edit> {};
			if (not continued) {
				fix = SomeVal<Edit>(offset + kept, length, String {});
			}

			context_.report("trailing-whitespace", i, kept + 1, std::move(fix));
		}

		const auto first = line.find_first_not_of(" \t");
		if (first == npos || line.substr(0, first).find(' ') == npos) {
			continue;
		}

		const auto starred = line[first] == '*' && isInside(source, offset, TokenKind::eComment);
		if (not starred && not line.substr(first).starts_with("/*") && not isInside(source, offset, TokenKind::eString)) {
			context_.report("space-indentation", i, 1);
		}
	}

	/**/

	const auto text = source.text();
	if (source.lineCount() != 0 && not text.ends_with('\n')) {
		const auto end = String {
			text.ends_with('\r') ? StringView { "\n" } : lineEnd(source, std::max(source.lineCount(), 2u) - 1)
		};
		const auto column = static_cast<u32>(source.line(source.lineCount()).size() + 1);
		auto fix = SomeVal<Edit>(static_cast<u32>(text.size()), 0, end);
		// a line end after a `\` is spliced, and a last line of blanks is the end once they are removed
		const auto last = source.line(source.lineCount());
		const auto spliced = text.substr(0, text.find_last_not_of(" \t\v\f\r") + 1).ends_with('\\');
		const auto tail = text.substr(offsetOf(source, last));
		if (spliced || (not tail.empty() && isBlankLine(tail))) {
			fix.reset();
		}

		context_.report("final-newline", source.lineCount(), column, std::move(fix));
	}
}

void hg::tool::lint::checkDirectives(ref<Context> context_) {
	for (ref<const Token> token : context_.source.tokens()) {
		if (token.kind != TokenKind::eDirective) {
			continue;
		}

		auto rest = directive(token.text);
		if (not rest.starts_with("include")) {
			continue;
		}

		rest.remove_prefix(7);
		rest.remove_prefix(std::min(rest.find_first_not_of(" \t"), rest.size()));
		if (rest.starts_with("<cassert>") || rest.starts_with("<assert.h>")) {
			context_.report("cassert", token);
		}
	}
}

void hg::tool::lint::checkPartitions(ref<Context> context_) {
	const auto path = context_.source.path();
	if (path.substr(path.find_last_of("/\\") + 1) != "CxxModule.ixx") {
		return;
	}

	// compares like the files, per path segment; only an order wrong with and without case counts
	const auto key = [](const StringView name_, const bool fold_) {
		auto result = String { name_ };
		for (ref<char> current : result) {
			if (current == '.') {
				current = '\1';

			} else if (fold_ && current >= 'A' && current <= 'Z') {
				current = static_cast<char>(current - 'A' + 'a');
			}
		}

		return result;
	};

	auto previous = String {};
	auto previousExact = String {};
	for (auto i = size_t { 0 }; i < context_.code.size(); ++i) {
		if (context_.at(i) != "export" || context_.at(i + 1) != "import" || context_.at(i + 2) != ":") {
			continue;
		}

		auto name = String {};
		for (auto k = i + 3; k < context_.code.size() && context_.at(k) != ";"; ++k) {
			name.append(context_.at(k));
		}

		auto current = key(name, true);
		auto exact = key(name, false);
		if (current < previous && exact < previousExact) {
			context_.report("partition-order", context_.code[i]);
		}

		previous = std::move(current);
		previousExact = std::move(exact);
	}
}
