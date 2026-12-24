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

bool hg::tool::lint::isOneOf(const StringView text_, const std::initializer_list<StringView> words_) noexcept {
	return std::ranges::find(words_, text_) != words_.end();
}

bool hg::tool::lint::isBlankLine(const StringView line_) noexcept {
	return line_.find_first_not_of(" \t\r\v\f") == npos;
}

u32 hg::tool::lint::offsetOf(ref<const Source> source_, const StringView view_) noexcept {
	return static_cast<u32>(view_.data() - source_.text().data());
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
