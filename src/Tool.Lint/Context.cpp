module;

#include <algorithm>
#include <initializer_list>
#include <utility>

module Tool.Lint;

import Engine.Common;

import :Context;

using namespace hg::tool::lint;
using namespace hg;

StringView hg::tool::lint::Context::at(const size_t index_) const noexcept {
	return index_ < code.size() ? code[index_].text : StringView {};
}

bool hg::tool::lint::Context::isName(const size_t index_) const noexcept {
	return index_ < code.size() && code[index_].kind == TokenKind::eIdentifier;
}

size_t hg::tool::lint::Context::partner(const size_t index_) const noexcept {
	return index_ < partners.size() ? partners[index_] : npos;
}

void hg::tool::lint::Context::report(const StringView rule_, const u32 line_, const u32 column_, Opt<Edit>&& fix_) {
	const auto info = std::ranges::find(rules(), rule_, &RuleInfo::id);
	findings.push_back(Finding { rule_, line_, column_, String { info->summary }, std::move(fix_) });
}

void hg::tool::lint::Context::report(const StringView rule_, ref<const Token> token_, Opt<Edit>&& fix_) {
	report(rule_, token_.line, token_.column, std::move(fix_));
}

void hg::tool::lint::Nesting::add(ref<const Token> token_) {
	if (token_.kind != TokenKind::eDirective) {
		if (isOneOf(token_.text, { "{", "(" })) {
			++open;

		} else if (isOneOf(token_.text, { "}", ")" })) {
			// a count which is too low can change the program, one which is too high only leaves includes unsorted
			open = std::max(open - 1, 0);
		}

		return;
	}

	const auto name = directive(token_.text);
	if (name.starts_with("if")) {
		conditionals.push_back(Conditional { open, 0, false });
		return;
	}

	if (conditionals.empty()) {
		return;
	}

	auto& conditional = conditionals.back();
	if (name.starts_with("else") || name.starts_with("elif")) {
		conditional.highest = std::max(conditional.highest, open);
		conditional.hasElse = conditional.hasElse || name.starts_with("else");
		open = conditional.saved;

	} else if (name.starts_with("endif")) {
		// without `#else` there is the empty branch too
		open = std::max({ open, conditional.highest, conditional.hasElse ? 0 : conditional.saved });
		conditionals.pop_back();
	}
}

Opt<Suppression> hg::tool::lint::toSuppression(const StringView comment_) {
	constexpr StringView marker = "NOLINT(";
	constexpr auto trim = [](const StringView text_) {
		constexpr StringView blanks = " \t\r\n";
		const auto first = text_.find_first_not_of(blanks);
		return first == npos ? StringView {} : text_.substr(first, text_.find_last_not_of(blanks) - first + 1);
	};

	if (not comment_.starts_with("//") && not comment_.starts_with("/*")) {
		return {};
	}

	// a caller can pass the rest of the line, code behind a block comment is not part of it
	const auto end = comment_.starts_with("/*") ? comment_.find("*/", 2) : npos;
	const auto text = trim(comment_.substr(2, end == npos ? npos : end - 2));
	const auto close = text.find(')');
	if (not text.starts_with(marker) || close == npos) {
		return {};
	}

	auto result = Suppression { {}, false };
	auto names = text.substr(marker.size(), close - marker.size());
	while (not names.empty()) {
		const auto comma = names.find(',');
		result.names.push_back(trim(names.substr(0, comma)));
		names = comma == npos ? StringView {} : names.substr(comma + 1);
	}

	// the end of a block comment or a line splice is no reason
	const auto rest = trim(text.substr(close + 1));
	result.hasReason = rest.starts_with(':') && rest.substr(1).find_first_not_of(" \t\r\n*/\\") != npos;
	return SomeVal<Suppression>(std::move(result));
}

bool hg::tool::lint::isOneOf(const StringView text_, const std::initializer_list<StringView> words_) noexcept {
	return std::ranges::find(words_, text_) != words_.end();
}

bool hg::tool::lint::isBlankLine(const StringView line_) noexcept {
	return line_.find_first_not_of(" \t\r\v\f") == npos;
}

u32 hg::tool::lint::offsetOf(ref<const Source> source_, const StringView view_) noexcept {
	return static_cast<u32>(view_.data() - source_.text().data());
}

bool hg::tool::lint::isHeader(const StringView path_) noexcept {
	const auto dot = path_.find_last_of('.');
	const auto extension = dot == npos ? StringView {} : path_.substr(dot);
	const auto lower = [](const char c_) { return c_ >= 'A' && c_ <= 'Z' ? static_cast<char>(c_ - 'A' + 'a') : c_; };
	return std::ranges::any_of(
		std::initializer_list<StringView> { ".h", ".hpp", ".hh", ".hxx", ".inl" },
		[&](const StringView known_) { return std::ranges::equal(extension, known_, {}, lower); }
	);
}

StringView hg::tool::lint::lineEnd(ref<const Source> source_, const u32 line_) noexcept {
	const auto line = source_.line(line_);
	return source_.text().substr(offsetOf(source_, line) + line.size()).starts_with('\r') ? "\r\n" : "\n";
}

StringView hg::tool::lint::directive(const StringView text_) noexcept {
	const auto begin = text_.find_first_not_of(" \t");
	if (begin == npos || text_[begin] != '#') {
		return {};
	}

	const auto name = text_.find_first_not_of(" \t", begin + 1);
	return name == npos ? StringView {} : text_.substr(name);
}

bool hg::tool::lint::isSpaced(ref<const Source> source_, ref<const Token> token_) noexcept {
	const auto text = source_.text();
	const auto blank = [text](const size_t offset_) {
		return offset_ < text.size() && StringView { " \t\r\n" }.find(text[offset_]) != npos;
	};

	return blank(token_.offset - 1uz) && blank(token_.offset + token_.text.size());
}

bool hg::tool::lint::isInside(ref<const Source> source_, const u32 offset_, const TokenKind kind_) noexcept {
	ref<const Vector<Token>> tokens = source_.tokens();
	auto it = std::ranges::upper_bound(tokens, offset_, {}, &Token::offset);
	if (it == tokens.begin()) {
		return false;
	}

	--it;
	if (offset_ == it->offset || offset_ >= it->offset + it->text.size()) {
		return false;
	}

	// a raw string of a macro body is part of its directive
	return it->kind == kind_ ||
		(kind_ == TokenKind::eString && it->kind == TokenKind::eDirective && it->text.find("R\"") != npos);
}

bool hg::tool::lint::isUntypedOperator(ref<const Context> context_, const size_t open_) noexcept {
	// `operator""_x`, `operator "" _x`
	if (context_.at(open_ - 1).starts_with("\"\"") || context_.at(open_ - 2).starts_with("\"\"")) {
		return true;
	}

	const auto array = context_.at(open_ - 1) == "]" && context_.at(open_ - 2) == "[";
	const auto name = array ? open_ - 3 : open_ - 1;
	return isOneOf(context_.at(name), { "new", "delete" }) && context_.at(name - 1) == "operator";
}
