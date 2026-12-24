module;

#include <algorithm>
#include <format>
#include <utility>
#include <Engine.Common/String/Utf8String.hpp>

module Tool.Lint;

import Engine.Common;
import Engine.Diagnostics;

import :Lexer;

using namespace hg::tool::lint;
using namespace hg::engine;
using namespace hg;

namespace {
	[[nodiscard]] diag::Diagnostic fail(
		ref<const diag::DiagnosticCodeInfo> code_,
		ref<const String> path_,
		ref<const Vector<u32>> lines_,
		const size_t offset_
	);
}

hg::tool::lint::Source::Source(String path_, Vector<char> text_, Vector<Token> tokens_, Vector<u32> lines_) noexcept :
	_path(std::move(path_)),
	_text(std::move(text_)),
	_tokens(std::move(tokens_)),
	_lines(std::move(lines_)) {}

StringView hg::tool::lint::Source::path() const noexcept {
	return _path;
}

StringView hg::tool::lint::Source::text() const noexcept {
	return StringView { _text.data(), _text.size() };
}

ref<const Vector<Token>> hg::tool::lint::Source::tokens() const noexcept {
	return _tokens;
}

u32 hg::tool::lint::Source::lineCount() const noexcept {
	return static_cast<u32>(_lines.size());
}

StringView hg::tool::lint::Source::line(const u32 line_) const noexcept {
	if (line_ == 0 || line_ > _lines.size()) {
		return {};
	}

	auto result = text().substr(_lines[line_ - 1]);
	result = result.substr(0, result.find('\n'));
	if (result.ends_with('\r')) {
		result.remove_suffix(1);
	}

	return result;
}

Result<Source, diag::Diagnostic> hg::tool::lint::Source::parse(String path_, ref<const String> text_) {
	// shortcut: offsets are u32, a source of 4 GiB or more needs wider ones
	auto buffer = Vector<char>(text_.begin(), text_.end());
	const auto text = StringView { buffer.data(), buffer.size() };
	const auto start = text.starts_with("\xEF\xBB\xBF") ? size_t { 3 } : size_t { 0 };

	auto lines = Vector<u32> {};
	for (auto i = start; i < text.size();) {
		lines.push_back(static_cast<u32>(i));
		const auto end = text.find('\n', i);
		i = end == StringView::npos ? text.size() : end + 1;
	}

	/**/

	for (auto i = start; i < text.size();) {
		auto next = i;
		// a real U+FFFD is three bytes long
		if (decodeUtf8(text, next) == utf8Replacement && next - i == 1) {
			return Unexpected<diag::Diagnostic> { fail(codes::lint("invalid-utf8"), path_, lines, i) };
		}

		if (text[i] == '\0') {
			return Unexpected<diag::Diagnostic> { fail(codes::lint("nul-byte"), path_, lines, i) };
		}

		// a compiler ends a line at a lone `\r`, the lexer does not
		if (text[i] == '\r') {
			const auto after = text.find_first_not_of('\r', i);
			// `\` before `\r\r\n` continues the line for some compilers only
			const auto previous = i == 0 ? StringView::npos : text.find_last_not_of(" \t\v\f", i - 1);
			const auto continued = previous != StringView::npos && text[previous] == '\\' && after - i > 1;
			if (after != StringView::npos && (text[after] != '\n' || continued)) {
				return Unexpected<diag::Diagnostic> { fail(codes::lint("lone-carriage-return"), path_, lines, i) };
			}

			// the run is checked once
			next = std::min(after, text.size());
		}

		i = next;
	}

	/**/

	auto tokens = Vector<Token> {};
	auto line = u32 { 0 };
	const auto push = [&](const TokenKind kind_, const size_t begin_, const size_t end_) {
		while (line < lines.size() && lines[line] <= begin_) {
			++line;
		}

		tokens.push_back(
			Token {
				kind_,
				text.substr(begin_, end_ - begin_),
				static_cast<u32>(begin_),
				line,
				static_cast<u32>(begin_ - lines[line - 1] + 1)
			}
		);
	};

	auto inDirective = false;
	// only blanks and comments so far on this line, so a `#` starts a directive
	auto atLineStart = true;
	for (auto i = start; i < text.size();) {
		if (text[i] == '\n') {
			inDirective = false;
			atLineStart = true;
			++i;
			continue;
		}

		if (isBlank(text[i])) {
			++i;
			continue;
		}

		// a splice starts no new line for a `#`
		if (const auto spliced = spliceEnd(text, i); spliced != i && not inDirective) {
			push(TokenKind::ePunctuation, i, i + 1);
			i = spliced;
			continue;
		}

		if (isSplitComment(text, i)) {
			return Unexpected<diag::Diagnostic> { fail(codes::lint("split-comment"), path_, lines, i) };
		}

		if (not isComment(text, i)) {
			inDirective = inDirective || (atLineStart && text[i] == '#');
			atLineStart = false;

			if (inDirective) {
				const auto next = directiveEnd(text, i);
				if (next < text.size() && isSplitComment(text, next)) {
					return Unexpected<diag::Diagnostic> { fail(codes::lint("split-comment"), path_, lines, next) };
				}

				auto end = next;
				while (isBlank(text[end - 1]) || text[end - 1] == '\n') {
					--end;
				}

				push(TokenKind::eDirective, i, end);
				i = next;
				continue;
			}
		}

		const auto lexeme = lex(text, i);
		if (lexeme.failure != nullptr) {
			return Unexpected<diag::Diagnostic> { fail(*lexeme.failure, path_, lines, i) };
		}

		auto end = lexeme.end;
		// trailing blanks of a line comment are not part of it
		while (lexeme.kind == TokenKind::eComment && isBlank(text[end - 1])) {
			--end;
		}

		push(lexeme.kind, i, end);
		i = lexeme.end;
	}

	return Source { std::move(path_), std::move(buffer), std::move(tokens), std::move(lines) };
}

/**/

namespace {
	diag::Diagnostic fail(
		ref<const diag::DiagnosticCodeInfo> code_,
		ref<const String> path_,
		ref<const Vector<u32>> lines_,
		const size_t offset_
	) {
		const auto line = static_cast<u32>(std::ranges::upper_bound(lines_, offset_) - lines_.begin());
		const auto offset = static_cast<u32>(offset_);
		const auto column = offset - lines_[line - 1] + 1;

		return diag::Diagnostic::error(code_, std::format("{} on line {}", code_.summary, line))
			.at(diag::SourceSpan { path_, offset, offset + 1, line, column });
	}
}
