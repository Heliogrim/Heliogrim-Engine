module;

#include <algorithm>
#include <utility>

module Tool.Lint;

import Engine.Common;

import :Context;
import :StatementRules;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	/* index of the last token of the guard starting with the `if` at index_, else `npos` */
	[[nodiscard]] size_t guardEnd(ref<const Context> context_, const size_t index_);
}

void hg::tool::lint::checkGuard(ref<Context> context_, const size_t index_) {
	if (context_.at(index_ - 1) == "else") {
		return;
	}

	const auto end = guardEnd(context_, index_);
	if (end == npos || end + 1 >= context_.code.size() || isOneOf(context_.at(end + 1), { "}", "case", "default", "else" })) {
		return;
	}

	ref<const Source> source = context_.source;
	ref<const Token> last = context_.code[end];
	ref<const Vector<Token>> tokens = source.tokens();

	// a conditional inside the guard means its braces may not be the ones seen
	const auto begin = std::ranges::upper_bound(tokens, context_.code[index_].offset, {}, &Token::offset);
	auto depth = 0;
	for (auto it = begin; it != tokens.end() && it->offset < last.offset; ++it) {
		const auto name = it->kind == TokenKind::eDirective ? directive(it->text) : StringView {};
		if (name.starts_with("if")) {
			++depth;

		} else if (depth == 0 && (name.starts_with("el") || name.starts_with("endif"))) {
			return;

		} else if (name.starts_with("endif")) {
			--depth;
		}
	}

	const auto next = source.line(last.line + 1);
	if (context_.code[end + 1].line > last.line) {
		const auto code = next.substr(std::min(next.find_first_not_of(" \t"), next.size()));
		if (isBlankLine(next) || code.starts_with('#')) {
			return;
		}
	}

	const auto following = std::ranges::upper_bound(tokens, last.offset, {}, &Token::offset);

	auto fix = Opt<Edit> {};
	if (following == tokens.end() || following->line > last.line) {
		fix = SomeVal<Edit>(offsetOf(source, next), 0, String { lineEnd(source, last.line) });
	}

	context_.report("guard-blank-line", context_.code[index_], std::move(fix));
}

void hg::tool::lint::checkElse(ref<Context> context_, const size_t index_) {
	const auto close = index_ - 1;
	if (context_.at(close) != "}" || context_.partner(close) == npos) {
		return;
	}

	ref<const Source> source = context_.source;
	ref<const Token> token = context_.code[close];
	if (token.line < context_.code[context_.partner(close)].line + 2) {
		return;
	}

	const auto line = source.line(token.line);
	if (not isBlankLine(line.substr(0, token.column - 1)) || isBlankLine(source.line(token.line - 1))) {
		return;
	}

	context_.report("else-blank-line", token, SomeVal<Edit>(offsetOf(source, line), 0, String { lineEnd(source, token.line - 1) }));
}

/**/

namespace {
	size_t guardEnd(ref<const Context> context_, const size_t index_) {
		const auto isJump = [](const StringView word_) { return isOneOf(word_, { "return", "continue", "break", "co_return", "throw" }); };

		auto i = context_.at(index_ + 1) == "constexpr" ? index_ + 2 : index_ + 1;
		if (context_.at(i) != "(" || context_.partner(i) == npos) {
			return npos;
		}

		i = context_.partner(i) + 1;
		while (context_.at(i) == "[" && context_.partner(i) != npos) {
			i = context_.partner(i) + 1;
		}

		if (context_.at(i) != "{") {
			if (not isJump(context_.at(i))) {
				return npos;
			}

			for (; i < context_.code.size(); ++i) {
				if (context_.at(i) == ";") {
					return i;
				}

				if (isOneOf(context_.at(i), { "(", "[", "{" })) {
					i = context_.partner(i);
					if (i == npos) {
						return npos;
					}
				}
			}

			return npos;
		}

		const auto end = context_.partner(i);
		if (end == npos || context_.at(end - 1) != ";") {
			return npos;
		}

		// back to the start of the last statement
		auto start = end - 1;
		while (start > i + 1) {
			const auto previous = context_.at(start - 1);
			// a brace followed by an operator closes an initializer, else a block
			const auto initializer = previous == "}" && context_.code[start].kind == TokenKind::ePunctuation &&
				not isOneOf(context_.at(start), { "{", "}" });

			if (previous == ")" || previous == "]" || initializer) {
				start = context_.partner(start - 1);
				if (start == npos) {
					return npos;
				}

			} else if (isOneOf(previous, { ";", "{", "}" })) {
				break;

			} else {
				--start;
			}
		}

		return isJump(context_.at(start)) ? end : npos;
	}
}
