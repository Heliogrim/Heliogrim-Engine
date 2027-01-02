module;

module Engine.Accel.Lang;

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

namespace {
	constexpr auto depthLimit = 64uz;

	[[nodiscard]] const ir::Expr* at(ref<const ir::Module> mod_, ir::ExprRef ref_) {
		return ref_.index < mod_.exprs.size() ? &mod_.exprs[ref_.index] : nullptr;
	}

	[[nodiscard]] Opt<long long> constantOf(ref<const ir::Module> mod_, ir::ExprRef ref_) {
		const auto* e = at(mod_, ref_);
		return e != nullptr && e->kind == ir::ExprKind::eLiteral ? ir::integerLiteral(*e) : None;
	}

	/* an expression only built from literals, operators and names the typechecker vouches for */
	[[nodiscard]] bool stable(
		ref<const ir::Module> mod_,
		ir::ExprRef ref_,
		FnRef<bool(ref<const ir::Expr>)> immutable_,
		size_t depth_ = 0uz
	) {
		const auto* e = at(mod_, ref_);
		if (e == nullptr || depth_ > depthLimit) {
			return false;
		}
		switch (e->kind) {
			case ir::ExprKind::eLiteral: return true;
			case ir::ExprKind::eNameRef:
			case ir::ExprKind::eBuiltin: return e->operands.empty() && immutable_(*e);
			case ir::ExprKind::eField:
			case ir::ExprKind::eIndex:
			case ir::ExprKind::eUnary:
			case ir::ExprKind::eBinary:
			case ir::ExprKind::eTernary: return std::ranges::all_of(
					e->operands,
					[&](const ir::ExprRef o_) { return stable(mod_, o_, immutable_, depth_ + 1uz); }
				);
			default: return false;
		}
	}

	/* same spelling and the same resolved identities, none of them unprovable */
	[[nodiscard]] bool sameBound(
		ref<const ir::Module> mod_,
		ir::ExprRef a_,
		ref<const Vector<size_t>> aIds_,
		ir::ExprRef b_,
		ref<const Vector<size_t>> bIds_
	) {
		return aIds_ == bIds_ && std::ranges::none_of(aIds_, [](size_t i_) { return i_ == ir::unknownIdentity; }) && ir::sameExpr(
			mod_,
			a_,
			b_
		);
	}

	/* `a_.hi` is what `b_.lo` starts at, and that value cannot change between the two borrows */
	[[nodiscard]] bool abuts(
		ref<const ir::Module> mod_,
		ir::ExprRef hi_,
		ref<const Vector<size_t>> hiIds_,
		ir::ExprRef lo_,
		ref<const Vector<size_t>> loIds_,
		FnRef<bool(ref<const ir::Expr>)> immutable_
	) {
		return sameBound(mod_, hi_, hiIds_, lo_, loIds_) && stable(mod_, hi_, immutable_);
	}

	[[nodiscard]] bool stepsDisjoint(
		ref<const ir::Module> mod_,
		ref<const ir::PlaceStep> a_,
		ref<const ir::PlaceStep> b_,
		FnRef<bool(ref<const ir::Expr>)> immutable_
	) {
		using Kind = ir::PlaceStep::Kind;
		if (a_.kind == Kind::eField && b_.kind == Kind::eField) {
			if (a_.field == b_.field) {
				return false;
			}
			/* vector swizzles overlap when they share a component; any other name pair is two struct fields */
			const auto components = [](ref<const String> n_) -> Opt<unsigned> {
				static constexpr std::string_view sets[] { "xyzw", "rgba", "stpq" };
				unsigned mask = 0u;
				for (const auto c : n_) {
					for (const auto set : sets) {
						if (const auto p = set.find(c); p != std::string_view::npos) {
							mask |= 1u << p;
						}
					}
				}
				const auto ok = not n_.empty() && std::ranges::any_of(
					sets,
					[&](std::string_view s_) {
						return std::ranges::all_of(n_, [&](char c) { return s_.contains(c); });
					}
				);
				return ok ? Opt<unsigned> { mask } : None;
			};
			const auto x = components(a_.field);
			const auto y = components(b_.field);
			return not(x && y) || (*x & *y) == 0u;
		}
		if (a_.kind == Kind::eIndex && b_.kind == Kind::eIndex) {
			const auto x = constantOf(mod_, a_.index);
			const auto y = constantOf(mod_, b_.index);
			return x.has_value() && y.has_value() && *x != *y;
		}
		if (a_.kind == Kind::eRange && b_.kind == Kind::eRange) {
			const auto alo = constantOf(mod_, a_.lo);
			const auto ahi = constantOf(mod_, a_.hi);
			const auto blo = constantOf(mod_, b_.lo);
			const auto bhi = constantOf(mod_, b_.hi);
			if (alo && ahi && blo && bhi && (*ahi <= *blo || *bhi <= *alo)) {
				return true;
			}
			return abuts(mod_, a_.hi, a_.hiIds, b_.lo, b_.loIds, immutable_) || abuts(mod_, b_.hi, b_.hiIds, a_.lo, a_.loIds, immutable_);
		}
		if (a_.kind == Kind::eRange && b_.kind == Kind::eIndex) {
			return stepsDisjoint(mod_, b_, a_, immutable_);
		}
		if (a_.kind == Kind::eIndex && b_.kind == Kind::eRange) {
			const auto x = constantOf(mod_, a_.index);
			const auto lo = constantOf(mod_, b_.lo);
			const auto hi = constantOf(mod_, b_.hi);
			return x && lo && hi && (*x < *lo || *x >= *hi);
		}
		return false;
	}

	[[nodiscard]] bool sameStep(ref<const ir::Module> mod_, ref<const ir::PlaceStep> a_, ref<const ir::PlaceStep> b_) {
		if (a_.kind != b_.kind) {
			return false;
		}
		switch (a_.kind) {
			case ir::PlaceStep::Kind::eField: return a_.field == b_.field;
			case ir::PlaceStep::Kind::eIndex: return sameBound(mod_, a_.index, a_.indexIds, b_.index, b_.indexIds);
			default: return sameBound(mod_, a_.lo, a_.loIds, b_.lo, b_.loIds) && sameBound(mod_, a_.hi, a_.hiIds, b_.hi, b_.hiIds);
		}
	}

	[[nodiscard]] String render(ref<const ir::Module> mod_, ir::ExprRef ref_, size_t depth_ = 0uz) {
		const auto* e = at(mod_, ref_);
		if (e == nullptr || depth_ > depthLimit) {
			return "?";
		}
		const auto sub = [&](size_t i_) { return i_ < e->operands.size() ? render(mod_, e->operands[i_], depth_ + 1uz) : String("?"); };
		switch (e->kind) {
			case ir::ExprKind::eLiteral: return ir::literalText(e->literal);
			case ir::ExprKind::eNameRef:
			case ir::ExprKind::eBuiltin: if (e->operands.empty()) {
					return e->name;
				}
				[[fallthrough]];
			case ir::ExprKind::eCall: {
				String out = e->name + "(";
				for (auto i = 0uz; i < e->operands.size(); ++i) {
					out += (i == 0uz ? "" : ", ") + sub(i);
				}
				return out + ")";
			}
			case ir::ExprKind::eField: return sub(0uz) + "." + e->name;
			case ir::ExprKind::eIndex: return sub(0uz) + "[" + sub(1uz) + "]";
			case ir::ExprKind::eRange: return sub(0uz) + "[" + sub(1uz) + " .. " + sub(2uz) + "]";
			case ir::ExprKind::eUnary: return String { ir::spelling(e->op) } + sub(0uz);
			case ir::ExprKind::eBinary: return "(" + sub(0uz) + " " + String { ir::spelling(e->op) } + " " + sub(1uz) + ")";
			default: return "?";
		}
	}
}

ptr<const ir::Expr> ir::localRoot(ref<const Module> mod_, ExprRef place_) {
	while (place_.index < mod_.exprs.size()) {
		const auto& e = mod_.exprs[place_.index];
		const auto part = e.kind == ExprKind::eField || e.kind == ExprKind::eIndex || e.kind == ExprKind::eRange;
		if (part && not e.operands.empty()) {
			place_ = e.operands.front();
			continue;
		}

		return e.kind == ExprKind::eNameRef && e.local ? std::addressof(e) : nullptr;
	}

	return nullptr;
}

Opt<long long> ir::integerLiteral(ref<const Expr> literal_) {
	if (const auto* value = std::get_if<s64>(&literal_.literal.value); value != nullptr) {
		return *value;
	}
	if (const auto* value = std::get_if<u64>(&literal_.literal.value); value != nullptr && *value <= static_cast<u64>(std::numeric_limits<
		s64>::max())) {
		return static_cast<s64>(*value);
	}
	return None;
}

bool ir::sameExpr(ref<const Module> mod_, ExprRef a_, ExprRef b_) {
	static constexpr auto walk = [](auto&& self, ref<const Module> m_, ExprRef a, ExprRef b, size_t depth_) -> bool {
		const auto* x = at(m_, a);
		const auto* y = at(m_, b);
		if (x == nullptr || y == nullptr || depth_ > depthLimit) {
			return false;
		}
		if (x->kind != y->kind || x->name != y->name || x->op != y->op || x->literal != y->literal || x->operands.size() != y->operands.
			size()) {
			return false;
		}
		for (auto i = 0uz; i < x->operands.size(); ++i) {
			if (not self(self, m_, x->operands[i], y->operands[i], depth_ + 1uz)) {
				return false;
			}
		}
		return true;
	};
	return walk(walk, mod_, a_, b_, 0uz);
}

bool ir::disjoint(
	ref<const Module> mod_,
	ref<const PlacePath> a_,
	ref<const PlacePath> b_,
	FnRef<bool(ref<const Expr>)> immutable_
) {
	if (a_.root != b_.root || a_.rootScope != b_.rootScope) {
		return true;
	}
	const auto common = std::min(a_.steps.size(), b_.steps.size());
	for (auto i = 0uz; i < common; ++i) {
		if (sameStep(mod_, a_.steps[i], b_.steps[i])) {
			continue;
		}
		return stepsDisjoint(mod_, a_.steps[i], b_.steps[i], immutable_);
	}
	return false;
}

String ir::describePlace(ref<const Module> mod_, ref<const PlacePath> path_) {
	String out = path_.root;
	for (const auto& step : path_.steps) {
		switch (step.kind) {
			case PlaceStep::Kind::eField: out += "." + step.field;
				break;
			case PlaceStep::Kind::eIndex: out += "[" + ::render(mod_, step.index) + "]";
				break;
			default: out += "[" + ::render(mod_, step.lo) + " .. " + ::render(mod_, step.hi) + "]";
				break;
		}
	}
	return out;
}
