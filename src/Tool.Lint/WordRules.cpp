module;

module Tool.Lint;

import Engine.Common;

import :Context;
import :DeclarationRules;
import :ParameterRules;
import :StatementRules;
import :WordRules;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	void checkVoidPointer(ref<Context> context_, const size_t index_, const size_t untypedEnd_);

	void checkModuleIdentifier(ref<Context> context_, const size_t name_);
}

void hg::tool::lint::checkWords(ref<Context> context_) {
	ref<const Context> code = context_;

	auto untypedEnd = size_t { 0 };
	for (auto i = size_t { 0 }; i < code.code.size(); ++i) {
		const auto text = code.at(i);
		if (text == "(") {
			if (isUntypedOperator(code, i) && code.partner(i) != npos) {
				untypedEnd = code.partner(i);
			}

			checkParameters(context_, i);
			continue;
		}

		if (not code.isName(i)) {
			continue;
		}

		ref<const Token> token = code.code[i];
		if (isOneOf(text, { "inline", "constexpr", "static" })) {
			checkSpecifiers(context_, i);
			if (text == "constexpr") {
				checkConstant(context_, i);
			}

		} else if (text == "if") {
			checkGuard(context_, i);

		} else if (text == "else") {
			checkElse(context_, i);

		} else if (text == "namespace") {
			checkNamespace(context_, i);

		} else if (text == "void") {
			checkVoidPointer(context_, i, untypedEnd);

		} else if (isOneOf(text, { "static_cast", "reinterpret_cast", "const_cast", "dynamic_cast" })) {
			checkCast(context_, i);

		} else if (text == "cref" && code.at(i + 1) == "<" && code.at(i - 2) != "std") {
			context_.report("cref", token);

		} else if (
			text == "std" && code.at(i + 1) == "::" && isOneOf(
				code.at(i + 2),
				{
					"map", "set", "multimap", "multiset",
					"unordered_map", "unordered_set", "unordered_multimap", "unordered_multiset"
				}
			)
		) {
			context_.report("ordered-container", token);

		} else if (text == "module") {
			checkModuleIdentifier(context_, i);
		}
	}
}

/**/

namespace {
	void checkVoidPointer(ref<Context> context_, const size_t index_, const size_t untypedEnd_) {
		ref<const Context> code = context_;
		const auto star = code.at(index_ + 1) == "const" ? index_ + 2 : index_ + 1;
		const auto open = code.at(index_ - 1) == "const" ? index_ - 2 : index_ - 1;
		const auto pointer = code.at(star) == "*" ||
			(code.at(open) == "<" && code.at(open - 1) == "ptr" && code.at(star) == ">");

		// the result of an allocation function, whose type the language sets
		auto name = star + 1;
		while (code.isName(name) && code.at(name + 1) == "::") {
			name += 2;
		}

		const auto allocation = code.at(name) == "operator" && code.at(name + 1) == "new";
		if (pointer && not allocation && index_ >= untypedEnd_) {
			context_.report("void-pointer", code.code[index_]);
		}
	}

	void checkModuleIdentifier(ref<Context> context_, const size_t name_) {
		ref<const Context> code = context_;
		const auto isType = [&code](const size_t index_) {
			return (code.isName(index_) && not isOneOf(
				code.at(index_),
				{
					"export", "return", "co_return", "co_yield", "co_await", "delete", "throw", "case", "else",
					"sizeof", "and", "or", "not"
				}
			)) || isOneOf(code.at(index_), { ">", "*", "&" });
		};

		auto typed = code.isName(name_ - 1) && isType(name_ - 1);
		if (isOneOf(code.at(name_ - 1), { ">", "*", "&" })) {
			// a declarator sticks to its type, `a && module` and `x > *module` do not
			auto first = name_ - 1;
			while (isOneOf(code.at(first), { "*", "&" }) && isOneOf(code.at(first - 1), { "*", "&" })) {
				--first;
			}

			typed = isType(first - 1) &&
				StringView { " \t\r\n" }.find(context_.source.text()[code.code[first].offset - 1]) == npos;
		}

		if (typed && isOneOf(code.at(name_ + 1), { ";", "=", ",", ")", "{", "[", ":" })) {
			context_.report("module-identifier", code.code[name_]);
		}
	}
}
