module;

#include <algorithm>
#include <format>
#include <utility>

module Tool.Lint;

import Engine.Common;

import :Context;
import :IncludeRules;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	constexpr StringView blanks = " \t\r\v\f";

	/* an include or an import of a block; the views point into the source */
	struct Entry {
		/* an include as written, without the blanks around it */
		StringView line;
		/* the path of an include or the name of an import */
		StringView name;
		/* `<` or `"` of an include, 0 for an import */
		char delimiter;
		bool exported;
		bool guarded;
	};

	struct Block {
		Vector<Entry> entries;
		u32 first = 0;
		u32 last = 0;
		/* moving its lines would lose or break text */
		bool keep = false;
	};

	struct Sorted {
		Vector<String> lines;
		/* a main header, a quoted include or an import: no later block has a main header */
		bool closesMain;
		/* a dropped entry is not the same as the kept one */
		bool keep;
	};

	/* whether the line starts inside a comment, a raw string or a continued directive */
	[[nodiscard]] bool isContinuation(ref<const Source> source_, const u32 line_) noexcept;

	/* whether a comment or directive of the line goes on in the next one */
	[[nodiscard]] bool spills(ref<const Source> source_, const u32 line_) noexcept;

	/* the directive of a line which is one */
	[[nodiscard]] StringView lineDirective(ref<const Source> source_, const u32 line_) noexcept;

	[[nodiscard]] bool isWordByte(const char char_) noexcept;

	/* removes blanks and word_ from the front of rest_ */
	[[nodiscard]] bool eat(ref<StringView> rest_, const StringView word_) noexcept;

	/* whether nothing follows on the line, or a comment which allows the order: its block is never rewritten */
	[[nodiscard]] bool isLineTail(const StringView rest_);

	/* the last line of a comment on lines of its own which allows the order and so does not end the block, else 0 */
	[[nodiscard]] u32 allowanceEnd(ref<const Source> source_, const u32 line_);

	[[nodiscard]] Opt<Entry> toInclude(const StringView line_) noexcept;

	[[nodiscard]] Opt<Entry> toImport(const StringView line_);

	[[nodiscard]] bool isGuardOpen(const StringView line_);

	/* the includes, imports, guarded imports and blank lines from line_ on */
	[[nodiscard]] Block readBlock(ref<const Source> source_, const u32 line_);

	[[nodiscard]] bool isClassicGuard(ref<const Source> source_);

	[[nodiscard]] String lowered(const StringView text_);

	[[nodiscard]] StringView stemOf(const StringView path_) noexcept;

	[[nodiscard]] bool isEnginePath(const StringView path_);

	[[nodiscard]] bool isVendorPath(const StringView path_);

	/* per path segment without case, a file before a directory, relative paths last */
	[[nodiscard]] bool isPathBefore(ref<const Entry> lhs_, ref<const Entry> rhs_);

	[[nodiscard]] Sorted sortBlock(
		ref<const Vector<Entry>> entries_,
		const bool header_,
		const bool mainAllowed_,
		const StringView stem_
	);

	/* the lines without the comments which allow their order, so only the order itself is compared */
	[[nodiscard]] String withoutAllowance(StringView text_);

	void reportBlock(ref<Context> context_, ref<const Block> block_, ref<const Sorted> sorted_);
}

void hg::tool::lint::checkIncludes(ref<Context> context_) {
	ref<const Source> source = context_.source;

	const auto header = isHeader(source.path());
	const auto path = source.path();
	const auto stem = stemOf(path.substr(path.find_last_of("/\\") + 1));
	auto mainOpen = not header;

	// the body of a classic include guard counts as top level
	const auto baseDepth = isClassicGuard(source) ? 1 : 0;
	auto depth = 0;
	auto nesting = Nesting {};
	auto token = size_t { 0 };
	for (auto i = u32 { 1 }; i <= source.lineCount();) {
		// the braces and parentheses which are open before the line
		const auto offset = offsetOf(source, source.line(i));
		for (; token < source.tokens().size() && source.tokens()[token].offset < offset; ++token) {
			nesting.add(source.tokens()[token]);
		}

		// a blank line starts no block, to scan it anew is quadratic
		if (depth == baseDepth && not isBlankLine(source.line(i))) {
			const auto block = readBlock(source, i);
			if (not block.entries.empty()) {
				// a block of only system and third-party headers stays as written: their order can be load-bearing
				const auto ours = std::ranges::any_of(
					block.entries,
					[](ref<const Entry> entry_) { return entry_.delimiter != '<' || isEnginePath(entry_.name); }
				);
				if (ours) {
					const auto sorted = sortBlock(block.entries, header, mainOpen, stem);
					// inside of braces or parentheses the order can be the program
					if (nesting.open == 0 && not block.keep && not sorted.keep) {
						reportBlock(context_, block, sorted);
					}

					mainOpen = mainOpen && not sorted.closesMain;
				}

				i = block.last + 1;
				continue;
			}
		}

		const auto name = lineDirective(source, i);
		depth += name.starts_with("if") ? 1 : 0;
		depth -= name.starts_with("endif") ? 1 : 0;
		++i;
	}
}

/**/

namespace {
	bool isContinuation(ref<const Source> source_, const u32 line_) noexcept {
		const auto offset = offsetOf(source_, source_.line(line_));
		ref<const Vector<Token>> tokens = source_.tokens();
		auto it = std::ranges::lower_bound(tokens, offset, {}, &Token::offset);
		if (it == tokens.begin()) {
			return false;
		}

		--it;
		return offset < it->offset + it->text.size();
	}

	bool spills(ref<const Source> source_, const u32 line_) noexcept {
		const auto line = source_.line(line_);
		const auto end = offsetOf(source_, line) + static_cast<u32>(line.size());
		ref<const Vector<Token>> tokens = source_.tokens();
		auto it = std::ranges::lower_bound(tokens, end, {}, &Token::offset);
		if (it == tokens.begin()) {
			return false;
		}

		--it;
		return it->offset + it->text.size() > end;
	}

	StringView lineDirective(ref<const Source> source_, const u32 line_) noexcept {
		return isContinuation(source_, line_) ? StringView {} : directive(source_.line(line_));
	}

	bool isWordByte(const char char_) noexcept {
		return (char_ >= '0' && char_ <= '9') || (char_ >= 'a' && char_ <= 'z') || (char_ >= 'A' && char_ <= 'Z') ||
			char_ == '_' || static_cast<u8>(char_) >= 0x80;
	}

	bool eat(ref<StringView> rest_, const StringView word_) noexcept {
		rest_.remove_prefix(std::min(rest_.find_first_not_of(blanks), rest_.size()));
		if (not rest_.starts_with(word_)) {
			return false;
		}

		rest_.remove_prefix(word_.size());
		return true;
	}

	bool isLineTail(const StringView rest_) {
		if (isBlankLine(rest_)) {
			return true;
		}

		const auto suppression = toSuppression(rest_.substr(rest_.find_first_not_of(blanks)));
		return suppression.has_value() && std::ranges::contains(suppression->names, StringView { "include-order" });
	}

	u32 allowanceEnd(ref<const Source> source_, const u32 line_) {
		const auto line = source_.line(line_);
		if (isBlankLine(line) || not isLineTail(line)) {
			return 0;
		}

		ref<const Vector<Token>> tokens = source_.tokens();
		auto it = std::ranges::lower_bound(tokens, offsetOf(source_, line), {}, &Token::offset);
		auto end = line_;
		for (; it != tokens.end() && it->kind == TokenKind::eComment && it->line <= end + 1; ++it) {
			end = it->line + static_cast<u32>(std::ranges::count(it->text, '\n'));
		}

		return it != tokens.end() && it->line == end ? 0 : end;
	}

	Opt<Entry> toInclude(const StringView line_) noexcept {
		auto rest = line_;
		if (not eat(rest, "#") || not eat(rest, "include")) {
			return {};
		}

		const auto quoted = eat(rest, "\"");
		if (not quoted && not eat(rest, "<")) {
			return {};
		}

		const auto end = rest.find_first_of(">\"");
		if (end == npos || end == 0) {
			return {};
		}

		const auto begin = line_.find_first_not_of(blanks);
		const auto length = line_.find_last_not_of(blanks) + 1 - begin;
		return SomeVal<Entry>(line_.substr(begin, length), rest.substr(0, end), quoted ? '"' : '<', false, false);
	}

	Opt<Entry> toImport(const StringView line_) {
		auto rest = line_;
		const auto spaced = [&rest] { return not rest.empty() && blanks.find(rest.front()) != npos; };
		const auto exported = eat(rest, "export");
		if ((exported && not spaced()) || not eat(rest, "import") || not spaced()) {
			return {};
		}

		rest.remove_prefix(std::min(rest.find_first_not_of(blanks), rest.size()));
		auto length = size_t { 0 };
		while (length < rest.size() && (isWordByte(rest[length]) || rest[length] == '.' || rest[length] == ':')) {
			++length;
		}

		const auto name = rest.substr(0, length);
		rest.remove_prefix(length);
		if (name.empty() || not eat(rest, ";") || not isLineTail(rest)) {
			return {};
		}

		return SomeVal<Entry>(StringView {}, name, '\0', exported, false);
	}

	bool isGuardOpen(const StringView line_) {
		auto rest = line_;
		if (not eat(rest, "#") || not eat(rest, "if") || rest.empty() || blanks.find(rest.front()) == npos) {
			return false;
		}

		if (not eat(rest, "!") && (not eat(rest, "not") || rest.empty() || blanks.find(rest.front()) == npos)) {
			return false;
		}

		return eat(rest, "defined") && eat(rest, "(") && eat(rest, "HG_MODULE_INTERFACE_UNIT") && eat(rest, ")") &&
			isLineTail(rest);
	}

	Block readBlock(ref<const Source> source_, const u32 line_) {
		auto block = Block {};
		const auto add = [&block](const u32 first_, const u32 last_) {
			block.first = block.first == 0 ? first_ : block.first;
			block.last = last_;
		};

		for (auto i = line_; i <= source_.lineCount() && not isContinuation(source_, i); ++i) {
			const auto line = source_.line(i);
			if (isBlankLine(line)) {
				continue;
			}

			if (const auto end = block.entries.empty() ? 0 : allowanceEnd(source_, i); end != 0) {
				i = end;
				continue;
			}

			auto entry = toInclude(line);
			if (not entry.has_value()) {
				entry = toImport(line);
			}

			if (entry.has_value()) {
				block.keep = block.keep || spills(source_, i);
				block.entries.push_back(*entry);
				add(i, i);
				continue;
			}

			if (not isGuardOpen(line)) {
				break;
			}

			auto names = Vector<Entry> {};
			auto end = i + 1;
			for (; end <= source_.lineCount() && not isContinuation(source_, end); ++end) {
				if (const auto allowance = allowanceEnd(source_, end); allowance != 0) {
					end = allowance;
					continue;
				}

				auto name = toImport(source_.line(end));
				if (not name.has_value()) {
					break;
				}

				name->guarded = true;
				names.push_back(*name);
			}

			if (names.empty() || not lineDirective(source_, end).starts_with("endif")) {
				break;
			}

			// a comment behind the `#endif` would go with it
			auto closing = source_.line(end);
			const auto bare = eat(closing, "#") && eat(closing, "endif") && isLineTail(closing);
			block.keep = block.keep || not bare;
			block.entries.insert(block.entries.end(), names.begin(), names.end());
			add(i, end);
			i = end;
		}

		return block;
	}

	bool isClassicGuard(ref<const Source> source_) {
		auto guard = StringView {};
		for (auto i = u32 { 1 }; i <= source_.lineCount(); ++i) {
			auto rest = lineDirective(source_, i);
			if (rest.empty()) {
				continue;
			}

			const auto opening = guard.empty();
			if (not eat(rest, opening ? "ifndef" : "define")) {
				return false;
			}

			rest.remove_prefix(std::min(rest.find_first_not_of(blanks), rest.size()));
			auto length = size_t { 0 };
			while (length < rest.size() && isWordByte(rest[length])) {
				++length;
			}

			if (not opening) {
				return rest.substr(0, length) == guard;
			}

			guard = rest.substr(0, length);
			if (guard.empty()) {
				return false;
			}
		}

		return false;
	}

	String lowered(const StringView text_) {
		auto result = String { text_ };
		for (ref<char> current : result) {
			if (current >= 'A' && current <= 'Z') {
				current = static_cast<char>(current - 'A' + 'a');
			}
		}

		return result;
	}

	StringView stemOf(const StringView path_) noexcept {
		return path_.substr(0, path_.find_last_of('.'));
	}

	bool isEnginePath(const StringView path_) {
		const auto path = lowered(path_);
		return path.find('/') != String::npos && std::ranges::any_of(
			Array<StringView, 4uz> { "engine", "editor", "heliogrim", "support" },
			[&path](const StringView prefix_) { return path.starts_with(prefix_); }
		);
	}

	bool isVendorPath(const StringView path_) {
		const auto path = lowered(path_);
		return path == "spirv/unified1/spirv.hpp11" || std::ranges::any_of(
			Array<StringView, 11uz> {
				"jolt/", "assimp/", "spdlog/", "ryml/", "c4/", "spirv-tools/", "gli/", "tinyexr/", "crcpp/", "gtest/",
				"gmock/"
			},
			[&path](const StringView prefix_) { return path.starts_with(prefix_); }
		);
	}

	bool isPathBefore(ref<const Entry> lhs_, ref<const Entry> rhs_) {
		const auto relative = [](const StringView path_) { return path_.starts_with("./") || path_.starts_with("../"); };
		if (relative(lhs_.name) != relative(rhs_.name)) {
			return relative(rhs_.name);
		}

		const auto lhs = lowered(lhs_.name);
		const auto rhs = lowered(rhs_.name);
		auto left = StringView { lhs.data(), lhs.size() };
		auto right = StringView { rhs.data(), rhs.size() };
		while (true) {
			const auto leftEnd = left.find('/');
			const auto rightEnd = right.find('/');
			const auto leftSegment = left.substr(0, leftEnd);
			const auto rightSegment = right.substr(0, rightEnd);
			if (leftSegment != rightSegment) {
				const auto file = leftEnd == npos;
				return file != (rightEnd == npos) ? file : leftSegment < rightSegment;
			}

			if (leftEnd == npos || rightEnd == npos) {
				return leftEnd == npos && rightEnd != npos;
			}

			left.remove_prefix(leftEnd + 1);
			right.remove_prefix(rightEnd + 1);
		}
	}

	Sorted sortBlock(
		ref<const Vector<Entry>> entries_,
		const bool header_,
		const bool mainAllowed_,
		const StringView stem_
	) {
		auto result = Sorted { {}, false, false };
		auto pch = Vector<Entry> {};
		auto lead = Vector<Entry> {};
		auto vendor = Vector<Entry> {};
		auto main = Vector<Entry> {};
		auto angled = Vector<Entry> {};
		auto quoted = Vector<Entry> {};
		auto modules = Vector<Entry> {};
		auto partitions = Vector<Entry> {};

		auto seen = Vector<Entry> {};
		for (ref<const Entry> entry : entries_) {
			const auto partition = entry.delimiter == '\0' && entry.name.starts_with(':');
			// a header's partition group has no guard, so it cannot keep one
			result.keep = result.keep || (header_ && partition && entry.guarded);

			const auto same = std::ranges::find_if(
				seen,
				[&entry](ref<const Entry> other_) {
					return other_.delimiter == entry.delimiter && other_.name == entry.name;
				}
			);
			if (same != seen.end()) {
				result.keep = result.keep || withoutAllowance(same->line) != withoutAllowance(entry.line) ||
					same->exported != entry.exported;
				continue;
			}

			seen.push_back(entry);

			const auto path = lowered(entry.name);
			// `Foo.hpp` is the main header of `Foo.cpp` and `Foo.Structured.cpp`, not of `FooBar.cpp`
			const auto stem = stemOf(entry.name);
			const auto isMain = mainAllowed_ && main.empty() && entry.delimiter == '"' &&
				entry.name.find('/') == npos && (lowered(stem_) == lowered(stem) ||
					(stem_.starts_with(stem) && stem_.substr(stem.size()).starts_with('.')));

			auto& group = entry.delimiter == '\0' ? (partition ? partitions : modules) :
				entry.delimiter == '"' && path == "pch.h" ? pch :
				path == "engine.common/glmconfig.hpp" || path == "jolt/jolt.h" ? lead :
				isVendorPath(entry.name) ? vendor :
				isMain ? main :
				entry.delimiter == '<' ? angled : quoted;
			group.push_back(entry);
		}

		std::ranges::stable_sort(angled, isPathBefore);
		std::ranges::stable_sort(quoted, isPathBefore);
		std::ranges::stable_sort(modules, {}, &Entry::name);
		std::ranges::stable_sort(partitions, {}, &Entry::name);

		const auto pinned = not lead.empty() || not vendor.empty();
		const auto rest = not main.empty() || not angled.empty() || not quoted.empty() || not modules.empty() ||
			not partitions.empty();

		const auto emit = [&result](ref<const Vector<Entry>> group_, const bool guarded_ = false) {
			if (group_.empty()) {
				return;
			}

			if (not result.lines.empty()) {
				result.lines.emplace_back();
			}

			if (guarded_) {
				result.lines.emplace_back("#if not defined(HG_MODULE_INTERFACE_UNIT)");
			}

			for (ref<const Entry> entry : group_) {
				result.lines.push_back(
					entry.delimiter != '\0' ?
					String { entry.line } :
					std::format("{}import {};", entry.exported ? "export " : "", entry.name).c_str()
				);
			}

			if (guarded_) {
				result.lines.emplace_back("#endif");
			}
		};
		const auto barrier = [&result] {
			result.lines.emplace_back();
			result.lines.emplace_back("/**/");
		};

		emit(pch);
		if (not pch.empty() && (pinned || rest)) {
			barrier();
		}

		emit(lead);
		// vendor headers keep their order: one may need another first (tinyexr after zlib)
		emit(vendor);
		if (pinned && rest) {
			barrier();
		}

		emit(main);
		emit(angled);
		emit(quoted);
		emit(modules, header_);
		emit(partitions);

		result.closesMain = not main.empty() || not quoted.empty() || not modules.empty() || not partitions.empty();
		return result;
	}

	String withoutAllowance(StringView text_) {
		auto result = String {};
		while (not text_.empty()) {
			const auto length = std::min(text_.find('\n'), text_.size() - 1) + 1;
			const auto line = text_.substr(0, length);
			text_.remove_prefix(length);

			const auto comment = std::min(line.find("//"), line.find("/*"));
			if (comment == npos || not isLineTail(line.substr(comment))) {
				result += line;
				continue;
			}

			const auto kept = line.substr(0, comment);
			result += kept.substr(0, kept.find_last_not_of(blanks) + 1);
			result += line.ends_with("\r\n") ? "\r\n" : line.ends_with('\n') ? "\n" : "";
		}

		return result;
	}

	void reportBlock(ref<Context> context_, ref<const Block> block_, ref<const Sorted> sorted_) {
		ref<const Source> source = context_.source;
		const auto first = source.line(block_.first);
		const auto last = source.line(block_.last);
		const auto begin = offsetOf(source, first);
		const auto length = offsetOf(source, last) + static_cast<u32>(last.size()) - begin;

		// the last line of a file has no line end of its own
		const auto end = lineEnd(
			source,
			block_.first == source.lineCount() && block_.first > 1 ? block_.first - 1 : block_.first
		);

		auto replacement = String {};
		// a block glued to an `#endif` gets one separating blank line
		if (block_.first > 1 && lineDirective(source, block_.first - 1).starts_with("endif")) {
			replacement += end;
		}

		for (auto i = size_t { 0 }; i < sorted_.lines.size(); ++i) {
			if (i > 0) {
				replacement += end;
			}

			replacement += sorted_.lines[i];
		}

		auto written = String {};
		for (auto i = block_.first; i <= block_.last; ++i) {
			if (const auto end = allowanceEnd(source, i); end != 0) {
				i = end;
				continue;
			}

			const auto line = offsetOf(source, source.line(i));
			written += source.text().substr(line, (i < block_.last ? offsetOf(source, source.line(i + 1)) : begin + length) - line);
		}

		if (withoutAllowance(StringView { replacement.data(), replacement.size() }) == withoutAllowance(written)) {
			return;
		}

		const auto column = static_cast<u32>(first.find_first_not_of(blanks) + 1);
		context_.report(
			"include-order",
			block_.first,
			column,
			SomeVal<Edit>(begin, length, std::move(replacement))
		);
		context_.findings.back().lastLine = block_.last;
	}
}
