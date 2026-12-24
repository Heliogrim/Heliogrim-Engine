module;

module Tool.Lint;

import Engine.Common;

import :Context;
import :ParameterRules;

using namespace hg::tool::lint;
using namespace hg;

namespace {
	struct Parameter {
		size_t name;
		/* first `*` of the type, `npos` without one */
		size_t star;
		bool byValue;
		bool isConst;
	};

	/*
	 * whether the `(` at open_ certainly opens the parameter list of a declaration;
	 * known limit: a direct initialization `T x(a* b_);` looks the same
	 */
	[[nodiscard]] bool isParameterList(ref<const Context> context_, const size_t open_);

	/* the tokens [begin_, end_) as a `type name_`, else nothing */
	[[nodiscard]] Opt<Parameter> parameter(ref<const Context> context_, const size_t begin_, const size_t end_);
}

void hg::tool::lint::checkParameters(ref<Context> context_, const size_t open_) {
	if (not isParameterList(context_, open_)) {
		return;
	}

	const auto close = context_.partner(open_);
	auto begin = open_ + 1;
	auto angles = 0;
	for (auto i = begin; i <= close; ++i) {
		const auto text = context_.at(i);
		if (i < close && isOneOf(text, { "(", "[", "{" }) && context_.partner(i) != npos) {
			i = context_.partner(i);

		} else if (text == "<") {
			++angles;

		} else if (text == ">") {
			--angles;

		} else if (i == close || (text == "," && angles <= 0)) {
			if (const auto found = parameter(context_, begin, i)) {
				if (found->star != npos && not isUntypedOperator(context_, open_)) {
					context_.report("raw-pointer", context_.code[found->star]);
				}

				if (found->byValue && not found->isConst) {
					context_.report("const-parameter", context_.code[found->name]);
				}
			}

			begin = i + 1;
			angles = 0;
		}
	}
}

void hg::tool::lint::checkCast(ref<Context> context_, const size_t index_) {
	auto angles = 0;
	for (auto i = index_ + 1; i < context_.code.size(); ++i) {
		const auto text = context_.at(i);
		if (text == "<") {
			++angles;

		} else if (text == ">") {
			--angles;

		} else if (angles == 1 && text == "*" && isOneOf(context_.at(i + 1), { ">", "*", "&", "const", "," })) {
			// not a pointer to member, and `void*` has its own rule
			const auto pointee = context_.at(i - 1) == "const" ? i - 2 : i - 1;
			if (context_.at(i - 1) != "::" && context_.at(pointee) != "void") {
				context_.report("raw-pointer", context_.code[i]);
				return;
			}
		}

		if (angles <= 0 || isOneOf(text, { ";", "{", "}" })) {
			return;
		}
	}
}

/**/

namespace {
	bool isParameterList(ref<const Context> context_, const size_t open_) {
		const auto close = context_.partner(open_);
		if (close == npos) {
			return false;
		}

		const auto isKeyword = [](const StringView word_) {
			return isOneOf(
				word_,
				{
					"if", "for", "while", "switch", "return", "catch", "sizeof", "decltype", "noexcept", "requires", "alignof",
					"alignas", "static_assert", "explicit", "constexpr", "consteval", "co_return", "co_yield", "co_await",
					"throw", "new", "delete", "and", "or", "not", "assert", "else", "case", "do", "goto"
				}
			);
		};

		const auto isOperator = context_.at(open_ - 1) == "operator" || context_.at(open_ - 2) == "operator" ||
			context_.at(open_ - 3) == "operator";

		auto head = open_ - 1;
		if (not isOperator && context_.at(head) == ">") {
			// only the template head of a lambda
			auto angles = 0;
			for (; head < context_.code.size(); --head) {
				angles += context_.at(head) == ">" ? 1 : context_.at(head) == "<" ? -1 : 0;
				if (angles == 0) {
					break;
				}
			}

			return context_.at(head - 1) == "]";
		}

		if (not isOperator && context_.at(head) != "]" && (not context_.isName(head) || isKeyword(context_.at(head)))) {
			return false;
		}

		while (context_.at(head - 1) == "::") {
			head -= 2;
		}

		const auto previous = context_.at(head - 1);
		const auto label = previous == ":" && isOneOf(context_.at(head - 2), { "public", "private", "protected" });
		// member initializers look like definitions
		if (not isOperator && (previous == "," || previous == "?" || (previous == ":" && not label))) {
			return false;
		}

		const auto next = context_.at(close + 1);
		if (isOneOf(next, { "{", "const", "noexcept", "override", "final", "mutable", "requires", "->" })) {
			return true;
		}

		const auto typed = (context_.isName(head - 1) && not isKeyword(previous)) || previous == ">" || previous == "~" ||
			previous == "explicit" || previous == "constexpr";
		if (next == ":") {
			return typed || label || head == 0 || isOneOf(previous, { ";", "{", "}" });
		}

		return (next == ";" || next == "=") && (typed || isOperator);
	}

	Opt<Parameter> parameter(ref<const Context> context_, const size_t begin_, const size_t end_) {
		auto first = begin_;
		auto last = end_;
		// attributes, `IN`/`OUT` and SAL annotations (`_In_`, `_In_reads_(n_)`) stand before the type
		while (true) {
			const auto text = context_.at(first);
			if (text == "[" && context_.partner(first) != npos) {
				first = context_.partner(first) + 1;

			} else if (text == "IN" || text == "OUT") {
				++first;

			} else if (text.size() > 2 && text.starts_with('_') && text.ends_with('_') && text[1] >= 'A' && text[1] <= 'Z') {
				++first;
				if (context_.at(first) == "(" && context_.partner(first) != npos) {
					first = context_.partner(first) + 1;
				}

			} else {
				break;
			}
		}

		/**/

		for (auto i = first; i < last; ++i) {
			if (context_.at(i) == "=") {
				last = i;
			}
		}

		while (last > first && context_.at(last - 1) == "]" && context_.partner(last - 1) != npos) {
			last = context_.partner(last - 1);
		}

		if (last < first + 2 || not context_.isName(last - 1) || not context_.at(last - 1).ends_with('_') ||
			not (context_.isName(first) || context_.at(first) == "::")) {
			return {};
		}

		/**/

		auto result = Parameter { last - 1, npos, true, false };
		// `ref<T>` is a reference, so it is not by value
		auto type = first;
		while (context_.at(type) == "::" || context_.at(type) == "hg") {
			++type;
		}

		result.byValue = not (isOneOf(context_.at(type), { "ref", "cref", "mref", "rref" }) && context_.at(type + 1) == "<");

		auto angles = 0;
		for (auto i = first; i + 1 < last; ++i) {
			const auto text = context_.at(i);
			if (text == "(" && context_.partner(i) != npos && (angles > 0 || context_.at(i - 1) == "decltype")) {
				// an expression, its operators say nothing about the declarator
				i = context_.partner(i);

			} else if (text == "<") {
				++angles;

			} else if (text == ">") {
				--angles;

			} else if (text == "*") {
				if (angles <= 0 && isSpaced(context_.source, context_.code[i])) {
					return {};
				}

				// only a pointer outside template arguments, not to a member, and not `void*`
				const auto pointee = context_.at(i - 1) == "const" ? i - 2 : i - 1;
				if (angles == 0 && result.star == npos && context_.at(i - 1) != "::" && context_.at(pointee) != "void") {
					result.star = i;
				}

				result.byValue = result.byValue && angles != 0;

			} else if (text == "&") {
				result.byValue = result.byValue && angles != 0;

			} else if (text == "const") {
				result.isConst = result.isConst || angles == 0;

			} else if (angles == 0 && not context_.isName(i) && text != "::" && text != ".") {
				return {};
			}
		}

		return result;
	}
}
