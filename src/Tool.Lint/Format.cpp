module;

#include <algorithm>
#include <format>
#include <span>
#include <utility>

module Tool.Lint;

import Engine.Common;
import Engine.Diagnostics;

import :Context;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace {
	/* a fix can open the way for the next one, but never for long */
	constexpr u32 maxRounds = 8;

	[[nodiscard]] bool isSpecifier(ref<const Token> token_);

	[[nodiscard]] String trimCommentLines(const StringView text_);

	[[nodiscard]] Vector<StringView> toSpecifiers(const std::span<const Token> tokens_, ref<size_t> index_);

	[[nodiscard]] Vector<StringView> splitLines(const StringView text_);

	[[nodiscard]] StringView withoutEnd(const StringView line_);

	[[nodiscard]] Unexpected<diag::Diagnostic> refuse(const StringView path_, const StringView reason_);
}

bool hg::tool::lint::haveSameTokens(ref<const Source> before_, ref<const Source> after_) {
	const auto before = std::span { before_.tokens() };
	const auto after = std::span { after_.tokens() };
	if (before.size() != after.size()) {
		return false;
	}

	for (auto index = size_t { 0 }; index < before.size();) {
		const auto& lhs = before[index];
		const auto& rhs = after[index];
		if (lhs.kind != rhs.kind) {
			return false;
		}

		if (isSpecifier(lhs)) {
			auto end = index;
			const auto words = toSpecifiers(before, index);
			if (words != toSpecifiers(after, end) || end != index) {
				return false;
			}

			continue;
		}

		const auto same = lhs.kind == TokenKind::eComment ?
			trimCommentLines(lhs.text) == trimCommentLines(rhs.text) :
			lhs.text == rhs.text;
		if (not same) {
			return false;
		}

		++index;
	}

	return true;
}

Result<String, diag::Diagnostic> hg::tool::lint::format(ref<const Source> source_) {
	auto text = String { source_.text() };
	for (auto round = u32 { 0 };; ++round) {
		const auto current = Source::parse(String { source_.path() }, text);
		if (not current.has_value() || not haveSameTokens(source_, *current)) {
			return refuse(source_.path(), "a fix would change the tokens");
		}

		auto edits = Vector<Edit> {};
		for (auto& finding : check(*current, false)) {
			if (finding.fix.has_value()) {
				edits.push_back(std::move(*finding.fix));
			}
		}

		if (edits.empty()) {
			return text;
		}

		if (round == maxRounds) {
			return refuse(source_.path(), "the fixes do not come to an end");
		}

		// from the end, so offsets stay valid; an edit which overlaps a later one waits for the next round
		std::ranges::sort(edits, std::ranges::greater {}, &Edit::offset);
		auto limit = text.size() + 1;
		for (const auto& edit : edits) {
			if (edit.offset < limit && size_t { edit.offset } + edit.length <= limit) {
				text.replace(edit.offset, edit.length, edit.replacement);
				limit = edit.offset;
			}
		}
	}
}

String hg::tool::lint::toChanges(const StringView path_, const StringView before_, const StringView after_) {
	const auto before = splitLines(before_);
	const auto after = splitLines(after_);

	auto changes = String {};
	auto old = size_t { 0 };
	const auto remove = [&] {
		changes += std::format("-{}\n", withoutEnd(before[old]));
		if (not before[old].ends_with('\n')) {
			changes += "\\ no newline at end of file\n";
		}

		++old;
	};

	for (const auto& line : after) {
		if (old < before.size() && before[old] == line) {
			++old;
			continue;
		}

		changes += std::format("{}:{}\n", path_, old + 1);
		const auto inserted = isBlankLine(withoutEnd(line)) && (old == before.size() || not isBlankLine(withoutEnd(before[old])));
		if (not inserted && old < before.size()) {
			remove();
		}

		changes += std::format("+{}\n", withoutEnd(line));
	}

	// the lines after the last one of after_ are gone
	while (old < before.size()) {
		changes += std::format("{}:{}\n", path_, old + 1);
		remove();
	}

	return changes;
}

/**/

namespace {
	bool isSpecifier(ref<const Token> token_) {
		return token_.kind == TokenKind::eIdentifier &&
			(token_.text == "inline" || token_.text == "constexpr" || token_.text == "static");
	}

	String trimCommentLines(const StringView text_) {
		auto trimmed = String {};
		for (const auto line : splitLines(text_)) {
			trimmed += withoutEnd(line).substr(0, withoutEnd(line).find_last_not_of(" \t\v\f\r") + 1);
			trimmed += line.substr(withoutEnd(line).size());
		}

		return trimmed;
	}

	Vector<StringView> toSpecifiers(const std::span<const Token> tokens_, ref<size_t> index_) {
		auto words = Vector<StringView> {};
		for (; index_ < tokens_.size() && isSpecifier(tokens_[index_]); ++index_) {
			words.push_back(tokens_[index_].text);
		}

		std::ranges::sort(words);
		return words;
	}

	Vector<StringView> splitLines(const StringView text_) {
		auto lines = Vector<StringView> {};
		for (auto rest = text_; not rest.empty();) {
			const auto found = rest.find('\n');
			const auto length = found == StringView::npos ? rest.size() : found + 1;
			lines.push_back(rest.substr(0, length));
			rest.remove_prefix(length);
		}

		return lines;
	}

	StringView withoutEnd(const StringView line_) {
		auto length = line_.size();
		if (line_.ends_with('\n')) {
			length -= line_.ends_with("\r\n") ? 2 : 1;
		}

		return line_.substr(0, length);
	}

	Unexpected<diag::Diagnostic> refuse(const StringView path_, const StringView reason_) {
		const auto message = std::format("the fixes of '{}' are refused, {}", path_, reason_);
		return Unexpected<diag::Diagnostic> { diag::Diagnostic::error(codes::lint("refused-fix"), message) };
	}
}
