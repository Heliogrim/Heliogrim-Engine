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

	/* the largest table of the longest common subsequence, 64 MiB */
	constexpr size_t maxCells = size_t { 1 } << 24;

	/* an include or import as the token rule sees it */
	struct Item {
		String key;
		bool guarded;
	};

	struct Tally {
		String key;
		u32 before = 0;
		u32 after = 0;
		bool guardedBefore = false;
		bool guardedAfter = false;
	};

	[[nodiscard]] bool isFirstOnLine(ref<const Source> source_, const size_t index_);

	[[nodiscard]] bool isLastOnLine(ref<const Source> source_, const size_t index_);

	[[nodiscard]] String withoutBlanks(const StringView text_);

	/* the number of tokens of the import at index_, 0 if there is none */
	[[nodiscard]] size_t readImport(ref<const Source> source_, const size_t index_, ref<Vector<Item>> items_);

	/* the number of tokens of the include, import or guarded imports at index_, 0 if there are none */
	[[nodiscard]] size_t readItems(ref<const Source> source_, const size_t index_, ref<Vector<Item>> items_);

	/* whether the block of before_ at index_ is the one of after_ at other_, both end behind it */
	[[nodiscard]] bool isSameBlock(
		ref<const Source> before_,
		ref<size_t> index_,
		ref<const Source> after_,
		ref<size_t> other_
	);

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

	auto items = Vector<Item> {};
	auto index = size_t { 0 };
	auto other = size_t { 0 };
	auto nesting = Nesting {};
	while (index < before.size()) {
		items.clear();
		// inside of braces or parentheses there is no block, the order can be the program
		if (nesting.open == 0 && readItems(before_, index, items) != 0) {
			if (not isSameBlock(before_, index, after_, other)) {
				return false;
			}

			continue;
		}

		if (other >= after.size() || before[index].kind != after[other].kind) {
			return false;
		}

		const auto& lhs = before[index];
		const auto& rhs = after[other];
		if (isSpecifier(lhs)) {
			if (toSpecifiers(before, index) != toSpecifiers(after, other)) {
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

		nesting.add(lhs);
		++index;
		++other;
	}

	return other == after.size();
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

	auto head = size_t { 0 };
	while (head < before.size() && head < after.size() && before[head] == after[head]) {
		++head;
	}

	auto tail = size_t { 0 };
	while (
		head + tail < before.size() && head + tail < after.size() &&
		before[before.size() - 1 - tail] == after[after.size() - 1 - tail]
	) {
		++tail;
	}

	// the length of the longest common subsequence of what follows in the lines between
	// shortcut: quadratic in the lines between the first and the last change, above `maxCells` they are shown as
	// removed, then added; Myers' diff for huge files
	const auto rows = before.size() - head - tail;
	const auto columns = after.size() - head - tail;
	const auto tabled = rows + 1 <= maxCells / (columns + 1);
	auto common = Vector<u32>(tabled ? (rows + 1) * (columns + 1) : 0uz, 0u);
	const auto at = [&](const size_t row_, const size_t column_) -> ref<u32> {
		return common[row_ * (columns + 1) + column_];
	};
	for (auto row = tabled ? rows : 0uz; row-- > 0;) {
		for (auto column = columns; column-- > 0;) {
			at(row, column) = before[head + row] == after[head + column] ?
				at(row + 1, column + 1) + 1 :
				std::max(at(row + 1, column), at(row, column + 1));
		}
	}

	auto changes = String {};
	auto row = size_t { 0 };
	auto column = size_t { 0 };
	while (row < rows || column < columns) {
		// the removed and the added lines up to the next common one
		auto removed = row;
		auto added = column;
		if (not tabled) {
			removed = rows;
			added = row < rows ? column : columns;
		}

		while (tabled && (removed < rows || added < columns)) {
			if (removed < rows && added < columns && before[head + removed] == after[head + added]) {
				break;
			}

			if (added == columns || (removed < rows && at(removed + 1, added) >= at(removed, added + 1))) {
				++removed;

			} else {
				++added;
			}
		}

		// shown in pairs, so that a changed line stands below its old text
		while (row < removed || column < added) {
			changes += std::format("{}:{}\n", path_, head + row + 1);
			if (row < removed) {
				const auto line = before[head + row++];
				changes += std::format("-{}\n", withoutEnd(line));
				if (not line.ends_with('\n')) {
					changes += "\\ no newline at end of file\n";
				}
			}

			if (column < added) {
				changes += std::format("+{}\n", withoutEnd(after[head + column++]));
			}
		}

		if (row < rows && column < columns) {
			++row;
			++column;
		}
	}

	return changes;
}

/**/

namespace {
	bool isFirstOnLine(ref<const Source> source_, const size_t index_) {
		ref<const Vector<Token>> tokens = source_.tokens();
		if (index_ == 0) {
			return true;
		}

		const auto end = tokens[index_ - 1].offset + tokens[index_ - 1].text.size();
		return source_.text().substr(end, tokens[index_].offset - end).find('\n') != StringView::npos;
	}

	bool isLastOnLine(ref<const Source> source_, const size_t index_) {
		return index_ + 1 == source_.tokens().size() || isFirstOnLine(source_, index_ + 1);
	}

	String withoutBlanks(const StringView text_) {
		auto result = String {};
		for (const auto current : text_) {
			if (StringView { " \t\r\v\f" }.find(current) == StringView::npos) {
				result.push_back(current);
			}
		}

		return result;
	}

	size_t readImport(ref<const Source> source_, const size_t index_, ref<Vector<Item>> items_) {
		ref<const Vector<Token>> tokens = source_.tokens();
		const auto at = [&](const size_t at_) {
			return at_ < tokens.size() && tokens[at_].line == tokens[index_].line ? tokens[at_].text : StringView {};
		};
		if (index_ >= tokens.size() || not isFirstOnLine(source_, index_)) {
			return 0;
		}

		auto next = index_;
		auto key = String {};
		if (at(next) == "export") {
			key = "export ";
			++next;
		}

		if (at(next) != "import") {
			return 0;
		}

		key += "import ";
		const auto name = ++next;
		for (; not at(next).empty() && at(next) != ";"; ++next) {
			const auto part = at(next);
			const auto adjacent = next == name ||
				tokens[next - 1].offset + tokens[next - 1].text.size() == tokens[next].offset;
			const auto fits = tokens[next].kind == TokenKind::eIdentifier || part == "." || part == ":" || part == "::";
			if (not adjacent || not fits) {
				return 0;
			}

			key += part;
		}

		if (next == name || at(next) != ";" || not isLastOnLine(source_, next)) {
			return 0;
		}

		items_.push_back(Item { std::move(key), false });
		return next + 1 - index_;
	}

	size_t readItems(ref<const Source> source_, const size_t index_, ref<Vector<Item>> items_) {
		ref<const Vector<Token>> tokens = source_.tokens();
		if (index_ >= tokens.size()) {
			return 0;
		}

		if (tokens[index_].kind != TokenKind::eDirective) {
			return readImport(source_, index_, items_);
		}

		if (not isFirstOnLine(source_, index_)) {
			return 0;
		}

		const auto text = withoutBlanks(tokens[index_].text);
		if (text.starts_with("#include<") || text.starts_with("#include\"")) {
			// the comments of the line belong to the include
			auto key = String { tokens[index_].text };
			auto next = index_ + 1;
			for (; next < tokens.size() && tokens[next].kind == TokenKind::eComment && not isFirstOnLine(source_, next); ++next) {
				key += trimCommentLines(tokens[next].text);
			}

			items_.push_back(Item { std::move(key), false });
			return next - index_;
		}

		const auto guard = text == "#ifnotdefined(HG_MODULE_INTERFACE_UNIT)" ||
			text == "#if!defined(HG_MODULE_INTERFACE_UNIT)";
		if (not guard || not isLastOnLine(source_, index_)) {
			return 0;
		}

		const auto first = items_.size();
		auto next = index_ + 1;
		// as the rule: a blank line inside of the guard ends it
		const auto follows = [&tokens](const size_t at_) {
			return at_ < tokens.size() && tokens[at_].line == tokens[at_ - 1].line + 1;
		};
		while (follows(next)) {
			const auto read = readImport(source_, next, items_);
			if (read == 0) {
				break;
			}

			next += read;
		}

		const auto closed = follows(next) && tokens[next].kind == TokenKind::eDirective &&
			withoutBlanks(tokens[next].text) == "#endif" && isFirstOnLine(source_, next) && isLastOnLine(source_, next);
		if (items_.size() == first || not closed) {
			items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(first), items_.end());
			return 0;
		}

		for (auto i = first; i < items_.size(); ++i) {
			items_[i].guarded = true;
		}

		return next + 1 - index_;
	}

	bool isSameBlock(ref<const Source> before_, ref<size_t> index_, ref<const Source> after_, ref<size_t> other_) {
		auto tallies = Vector<Tally> {};
		const auto find = [&tallies](ref<const Item> item_) {
			return std::ranges::find(tallies, item_.key, &Tally::key);
		};

		auto items = Vector<Item> {};
		for (auto read = readItems(before_, index_, items); read != 0; read = readItems(before_, index_, items)) {
			index_ += read;
		}

		for (ref<const Item> item : items) {
			auto tally = find(item);
			if (tally == tallies.end()) {
				tallies.push_back(Tally { item.key });
				tally = tallies.end() - 1;
			}

			++tally->before;
			tally->guardedBefore = tally->guardedBefore || item.guarded;
		}

		ref<const Vector<Token>> after = after_.tokens();
		auto unseen = tallies.size();
		while (other_ < after.size()) {
			// a new barrier has includes of the block behind it
			if (unseen != 0 && after[other_].text == "/**/") {
				++other_;
				continue;
			}

			items.clear();
			const auto read = readItems(after_, other_, items);
			const auto fits = read != 0 && std::ranges::all_of(
				items,
				[&](ref<const Item> item_) {
					const auto tally = find(item_);
					return tally != tallies.end() && tally->after < tally->before;
				}
			);
			if (not fits) {
				break;
			}

			for (ref<const Item> item : items) {
				const auto tally = find(item);
				unseen -= tally->after == 0 ? 1 : 0;
				++tally->after;
				tally->guardedAfter = tally->guardedAfter || item.guarded;
			}

			other_ += read;
		}

		const auto header = isHeader(before_.path());
		return unseen == 0 && std::ranges::none_of(
			tallies,
			[header](ref<const Tally> tally_) { return header && tally_.guardedBefore && not tally_.guardedAfter; }
		);
	}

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
