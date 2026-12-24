module;

#include <algorithm>
#include <utility>

module Tool.Lint;

import Engine.Common;

import :Context;
import :DeclarationRules;

using namespace hg::tool::lint;
using namespace hg;

void hg::tool::lint::checkSpecifiers(ref<Context> context_, const size_t index_) {
	const auto rank = [](const StringView word_) { return word_ == "inline" ? 0 : word_ == "constexpr" ? 1 : word_ == "static" ? 2 : 3; };

	// only the first word of a run looks at it
	if (rank(context_.at(index_ - 1)) != 3) {
		return;
	}

	auto words = Vector<Token> {};
	for (auto i = index_; rank(context_.at(i)) != 3; ++i) {
		words.push_back(context_.code[i]);
	}

	auto sorted = words;
	std::ranges::stable_sort(sorted, {}, [&rank](ref<const Token> word_) { return rank(word_.text); });
	if (std::ranges::equal(words, sorted, {}, &Token::text, &Token::text)) {
		return;
	}

	const auto text = context_.source.text();
	auto replacement = String {};
	auto fixable = true;
	for (auto i = size_t { 0 }; i < words.size(); ++i) {
		replacement.append(sorted[i].text);
		if (i + 1 == words.size()) {
			break;
		}

		const auto begin = words[i].offset + words[i].text.size();
		const auto gap = text.substr(begin, words[i + 1].offset - begin);
		fixable = fixable && gap.find_first_not_of(" \t") == npos;
		replacement.append(gap);
	}

	// a macro may make a string of its argument
	for (auto i = index_; i-- > 0;) {
		if (context_.at(i) == "(" && context_.partner(i) > index_ && context_.isName(i - 1)) {
			fixable = false;
		}
	}

	auto fix = Opt<Edit> {};
	if (fixable) {
		const auto length = static_cast<u32>(words.back().offset + words.back().text.size() - words.front().offset);
		fix = SomeVal<Edit>(words.front().offset, length, std::move(replacement));
	}

	context_.report("specifier-order", words.front(), std::move(fix));
}

void hg::tool::lint::checkConstant(ref<Context> context_, const size_t index_) {
	auto angles = 0;
	for (auto i = index_ + 1; i < context_.code.size(); ++i) {
		const auto text = context_.at(i);
		// `operator<` is a function and would unbalance the angles
		if (text == "operator") {
			return;
		}

		if (text == "<") {
			++angles;

		} else if (text == ">") {
			--angles;

		} else if (angles <= 0 && isOneOf(text, { "=", "{", ";", "[", "(", ")" })) {
			const auto name = context_.at(i - 1);
			const auto prefixed = name.size() > 1 && name[0] == 'k' && name[1] >= 'A' && name[1] <= 'Z';
			if (text != "(" && text != ")" && prefixed) {
				context_.report("constant-prefix", context_.code[i - 1]);
			}

			return;
		}
	}
}

void hg::tool::lint::checkNamespace(ref<Context> context_, const size_t index_) {
	if (context_.at(index_ - 1) == "using") {
		return;
	}

	ref<const Token> token = context_.code[index_];
	if (context_.at(index_ + 2) == "=") {
		auto depth = 0;
		for (auto i = index_ + 3; i < context_.code.size() && depth >= 0; ++i) {
			const auto text = context_.at(i);
			if (text == "{") {
				++depth;

			} else if (text == "}") {
				--depth;

			} else if (depth == 0 && text == "using" && context_.at(i + 1) == "namespace") {
				context_.report("alias-after-using", token);
				return;
			}
		}

		return;
	}

	for (auto i = index_ + 1; context_.isName(i) || context_.at(i) == "::"; ++i) {
		const auto name = context_.at(i);
		if (name.ends_with("_detail") || name.ends_with("_details")) {
			context_.report("detail-namespace", context_.code[i]);
		}
	}

	// reported at an opener inside a namespace of the same line, if either of the two is anonymous
	const auto anonymous = context_.at(index_ + 1) == "{";
	for (auto i = index_; i-- > 0 && context_.code[i].line == token.line;) {
		if (context_.at(i) != "namespace" || context_.at(i - 1) == "using") {
			continue;
		}

		auto open = i + 1;
		while (context_.isName(open) || context_.at(open) == "::") {
			++open;
		}

		// an alias has no `{`, a closed namespace ends before this one
		if (context_.at(open) == "{" && context_.partner(open) > index_ && (anonymous || open == i + 1)) {
			context_.report("anonymous-namespace-line", token);
			return;
		}
	}
}
