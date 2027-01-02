module;

module Engine.Accel.Lang;

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

namespace {
	/* largest subgroup size Vulkan allows */
	constexpr s64 maxSubgroup = 128;
	constexpr u32 noLocal = ~0u;

	struct RangeWalker {
		struct Local {
			StringView name;
			/* declaring StmtRef; `noLocal` for an alias */
			u32 decl = noLocal;
			/* declarations a write through this name reaches */
			Vector<u32> roots {};
		};

		ref<const ir::Module> mod;
		Vector<Opt<ir::ValueRange>> out {};
		/* by StmtRef: the local is written after its declaration */
		Vector<bool> written {};
		Vector<Local> scope {};
		/* invocations of a compute workgroup; 0 when unknown */
		s64 workgroup = 0;

		/* the whole type of a 32-bit integer scalar, none for every other type */
		[[nodiscard]] Opt<ir::ValueRange> wholeType(const ir::TypeRef type_) const {
			if (type_.index >= mod.types.size()) {
				return None;
			}

			const auto& type = mod.types[type_.index];
			if (type.kind != ir::TypeKind::eScalar || type.bits != 32) {
				return None;
			}

			if (type.scalar == ir::ScalarKind::eUInt) {
				return SomeVal<ir::ValueRange>(ir::ValueRange { 0, std::numeric_limits<u32>::max(), false, true });
			}

			if (type.scalar == ir::ScalarKind::eInt) {
				return SomeVal<ir::ValueRange>(
					ir::ValueRange { std::numeric_limits<s32>::min(), std::numeric_limits<s32>::max(), false, true }
				);
			}

			return None;
		}

		[[nodiscard]] Opt<ir::ValueRange> rangeOf(const ir::ExprRef ref_) const {
			return ref_.index < out.size() ? out[ref_.index] : Opt<ir::ValueRange> {};
		}

		[[nodiscard]] ptr<const Local> lookup(const StringView name_) const {
			for (auto it = scope.rbegin(); it != scope.rend(); ++it) {
				if (it->name == name_) {
					return std::addressof(*it);
				}
			}

			return nullptr;
		}

		/* as `rootsOf` of Uniformity.cpp, with declarations instead of names */
		[[nodiscard]] Vector<u32> rootsOf(const ir::ExprRef place_) const {
			const auto root = ir::localRoot(mod, place_);
			const auto local = root != nullptr ? lookup(root->name) : nullptr;
			return local != nullptr ? local->roots : Vector<u32> {};
		}

		void write(const ir::ExprRef place_) {
			for (const auto root : rootsOf(place_)) {
				written[root] = true;
			}
		}

		void scoped(const ir::StmtRef ref_) {
			const auto mark = scope.size();
			stmt(ref_);
			scope.resize(mark);
		}

		void stmt(const ir::StmtRef ref_) {
			if (ref_.index >= mod.stmts.size()) {
				return;
			}

			const auto& s = mod.stmts[ref_.index];
			const auto mark = scope.size();
			switch (s.kind) {
				case ir::StmtKind::eDeclareLocal: {
					expr(s.lhs);
					scope.emplace_back(s.name, ref_.index, Vector<u32> { ref_.index });
					return;
				}
				case ir::StmtKind::eDeclareRef: {
					expr(s.lhs);
					if (s.mutable_) {
						write(s.lhs);
					}

					scope.emplace_back(s.name, noLocal, rootsOf(s.lhs));
					return;
				}
				case ir::StmtKind::eAssign: {
					expr(s.lhs);
					expr(s.rhs);
					write(s.lhs);
					return;
				}
				case ir::StmtKind::eExpr:
				case ir::StmtKind::eReturn: {
					expr(s.lhs);
					return;
				}
				case ir::StmtKind::eIf: {
					expr(s.lhs);
					for (const auto child : s.children) {
						scoped(child);
					}
					return;
				}
				case ir::StmtKind::eFor: {
					/* init, body, step */
					if (s.children.size() == 3uz) {
						stmt(s.children[0]);
						expr(s.lhs);
						scoped(s.children[1]);
						stmt(s.children[2]);
					}
					break;
				}
				default: {
					expr(s.lhs);
					for (const auto child : s.children) {
						stmt(child);
					}
					break;
				}
			}

			scope.resize(mark);
		}

		void expr(const ir::ExprRef ref_) {
			if (ref_.index >= mod.exprs.size()) {
				return;
			}

			const auto& e = mod.exprs[ref_.index];
			for (const auto operand : e.operands) {
				expr(operand);
			}

			if (e.kind == ir::ExprKind::eBuiltin) {
				for (size_t i = 0uz; i < e.operands.size(); ++i) {
					if (ir::builtinWritesArg(e.name, i)) {
						write(e.operands[i]);
					}
				}

			} else if (e.kind == ir::ExprKind::eCall && e.function.index < mod.functions.size()) {
				const auto& params = mod.functions[e.function.index].params;
				for (size_t i = 0uz; i < std::min(params.size(), e.operands.size()); ++i) {
					if (params[i].kind == ir::ParamKind::eRefMut) {
						write(e.operands[i]);
					}
				}
			}

			if (const auto whole = wholeType(e.type); whole.has_value()) {
				auto value = evaluate(e, *whole);
				auto sources = 0uz;
				for (const auto operand : e.operands) {
					const auto range = rangeOf(operand);
					value.loose = value.loose || (range.has_value() && range->loose);
					sources += range.has_value() && range->subgroup ? 1uz : 0uz;
				}

				/* two subgroup values depend on each other, their bounds need not be reached together */
				value.loose = value.loose || (e.kind == ir::ExprKind::eBinary && sources > 1uz);
				out[ref_.index] = SomeVal<ir::ValueRange>(value);
			}
		}

		/* `whole_` unless [lo_, hi_] lies inside it, so a wrap anywhere gives the whole type */
		[[nodiscard]] static ir::ValueRange within(
			ref<const ir::ValueRange> whole_,
			const s64 lo_,
			const s64 hi_,
			const bool subgroup_
		) {
			if (lo_ < whole_.lo || hi_ > whole_.hi) {
				return { whole_.lo, whole_.hi, subgroup_, true };
			}

			return { lo_, hi_, subgroup_ };
		}

		[[nodiscard]] ir::ValueRange evaluate(ref<const ir::Expr> e_, ref<const ir::ValueRange> whole_) const {
			bool subgroup = false;
			for (const auto operand : e_.operands) {
				const auto range = rangeOf(operand);
				subgroup = subgroup || (range.has_value() && range->subgroup);
			}

			const ir::ValueRange unknown { whole_.lo, whole_.hi, subgroup, true };
			switch (e_.kind) {
				case ir::ExprKind::eLiteral: {
					if (const auto value = ir::integerLiteral(e_); value.has_value()) {
						return within(whole_, *value, *value, false);
					}

					return unknown;
				}
				case ir::ExprKind::eNameRef: {
					return named(e_).value_or(unknown);
				}
				case ir::ExprKind::eBuiltin: {
					return builtin(e_, whole_, subgroup);
				}
				case ir::ExprKind::eField: {
					return invocationId(e_).value_or(unknown);
				}
				case ir::ExprKind::eConstruct: {
					/* a conversion; a float or bool operand has no range */
					if (e_.operands.size() != 1uz) {
						return unknown;
					}

					const auto value = rangeOf(e_.operands.front());
					return value.has_value() ? within(whole_, value->lo, value->hi, subgroup) : unknown;
				}
				case ir::ExprKind::eTernary: {
					if (e_.operands.size() != 3uz) {
						return unknown;
					}

					const auto then = rangeOf(e_.operands[1]);
					const auto other = rangeOf(e_.operands[2]);
					if (not then.has_value() || not other.has_value()) {
						return unknown;
					}

					return { std::min(then->lo, other->lo), std::max(then->hi, other->hi), subgroup };
				}
				case ir::ExprKind::eBinary: {
					return binary(e_, whole_, subgroup);
				}
				default: {
					return unknown;
				}
			}
		}

		/* a local that only its declaration writes, or a constant that cannot be specialised */
		[[nodiscard]] Opt<ir::ValueRange> named(ref<const ir::Expr> e_) const {
			if (e_.local) {
				const auto local = lookup(e_.name);
				if (local == nullptr || local->decl == noLocal || written[local->decl]) {
					return None;
				}

				return rangeOf(mod.stmts[local->decl].lhs);
			}

			if (e_.constant.index >= mod.constants.size()) {
				return None;
			}

			const auto& constant = mod.constants[e_.constant.index];
			if (constant.specId.has_value() || constant.when.kind != ir::ConditionKind::eTrue) {
				return None;
			}

			return rangeOf(constant.value);
		}

		[[nodiscard]] Opt<ir::ValueRange> invocationId(ref<const ir::Expr> e_) const {
			if (workgroup == 0 || e_.operands.size() != 1uz ||
				e_.operands.front().index >= mod.exprs.size()) {
				return None;
			}

			const auto& base = mod.exprs[e_.operands.front().index];
			const auto axis = e_.name == "x" ? 0uz : e_.name == "y" ? 1uz : e_.name == "z" ? 2uz : 3uz;
			if (base.kind != ir::ExprKind::eBuiltin || base.name != "local_invocation_id" || axis > 2uz ||
				mod.attributes.localSize[axis] == 0u) {
				return None;
			}

			return SomeVal<ir::ValueRange>(ir::ValueRange { 0, s64 { mod.attributes.localSize[axis] } - 1 });
		}

		[[nodiscard]] ir::ValueRange builtin(
			ref<const ir::Expr> e_,
			ref<const ir::ValueRange> whole_,
			const bool subgroup_
		) const {
			const auto& name = e_.name;
			const ir::ValueRange unknown { whole_.lo, whole_.hi, subgroup_, true };

			if (name == "local_invocation_index") {
				return workgroup > 0 ? within(whole_, 0, workgroup - 1, false) : unknown;
			}

			if (name == "subgroup_size") {
				return { 1, maxSubgroup, true };
			}

			if (name == "subgroup_invocation_index") {
				return { 0, maxSubgroup - 1, true };
			}

			if (name == "num_subgroups") {
				const ir::ValueRange any { whole_.lo, whole_.hi, true, true };
				return workgroup > 0 ? within(whole_, 1, workgroup, true) : any;
			}

			if (name == "subgroup_id") {
				const ir::ValueRange any { whole_.lo, whole_.hi, true, true };
				return workgroup > 0 ? within(whole_, 0, workgroup - 1, true) : any;
			}

			const auto exclusive = name == "subgroup_exclusive_count";
			if (exclusive || name == "subgroup_count" || name == "subgroup_inclusive_count") {
				if (e_.operands.size() != 1uz || e_.operands.front().index >= mod.exprs.size()) {
					return { whole_.lo, whole_.hi, true, true };
				}

				const auto& operand = mod.exprs[e_.operands.front().index];
				const auto isBool = operand.type.index < mod.types.size() &&
					mod.types[operand.type.index].kind == ir::TypeKind::eScalar &&
					mod.types[operand.type.index].scalar == ir::ScalarKind::eBool;
				/* only a `bool` count is bounded by the workgroup, a ballot mask may have any bit set */
				if (not isBool) {
					return { 0, maxSubgroup, true };
				}

				const auto max = workgroup > 0 ? std::min(maxSubgroup, workgroup) : maxSubgroup;
				if (exclusive) {
					return { 0, max - 1, true };
				}

				const auto* literal = std::get_if<bool>(&operand.literal.value);
				const auto all = operand.kind == ir::ExprKind::eLiteral && literal != nullptr && *literal;
				return { all ? 1 : 0, max, true };
			}

			const auto isMin = name == "min";
			if (not isMin && name != "max" && name != "clamp") {
				return unknown;
			}

			Vector<ir::ValueRange> values {};
			for (const auto operand : e_.operands) {
				const auto range = rangeOf(operand);
				if (not range.has_value()) {
					return unknown;
				}

				values.emplace_back(*range);
			}

			if (values.empty()) {
				return unknown;
			}

			if (name == "clamp") {
				/* undefined in GLSL.std.450 when the lower bound may exceed the upper one */
				if (values.size() != 3uz || values[1].hi > values[2].lo) {
					return unknown;
				}

				return {
					std::min(std::max(values[0].lo, values[1].lo), values[2].lo),
					std::min(std::max(values[0].hi, values[1].hi), values[2].hi),
					subgroup_
				};
			}

			auto result = values.front();
			for (const auto& value : values) {
				result.lo = isMin ? std::min(result.lo, value.lo) : std::max(result.lo, value.lo);
				result.hi = isMin ? std::min(result.hi, value.hi) : std::max(result.hi, value.hi);
			}

			result.subgroup = subgroup_;
			return result;
		}

		[[nodiscard]] ir::ValueRange binary(
			ref<const ir::Expr> e_,
			ref<const ir::ValueRange> whole_,
			const bool subgroup_
		) const {
			const ir::ValueRange unknown { whole_.lo, whole_.hi, subgroup_, true };
			if (e_.operands.size() != 2uz) {
				return unknown;
			}

			const auto lhs = rangeOf(e_.operands[0]);
			const auto rhs = rangeOf(e_.operands[1]);
			if (not lhs.has_value() || not rhs.has_value()) {
				return unknown;
			}

			const auto a = *lhs;
			const auto b = *rhs;
			/* for operators that are monotone in each side */
			const auto corners = [&](const auto op_) {
				const auto values = { op_(a.lo, b.lo), op_(a.lo, b.hi), op_(a.hi, b.lo), op_(a.hi, b.hi) };
				const auto [lo, hi] = std::minmax(values);
				return within(whole_, lo, hi, subgroup_);
			};
			const auto shifts = b.lo >= 0 && b.hi <= 31;

			switch (e_.op) {
				case ir::Op::eAdd: return within(whole_, a.lo + b.lo, a.hi + b.hi, subgroup_);
				case ir::Op::eSub: return within(whole_, a.lo - b.hi, a.hi - b.lo, subgroup_);
				case ir::Op::eMul: {
					/* two u32 bounds can overflow s64 */
					const auto product = static_cast<u64>(a.hi) * static_cast<u64>(b.hi);
					if (whole_.lo == 0 && product > static_cast<u64>(whole_.hi)) {
						return unknown;
					}

					return corners([](const s64 x_, const s64 y_) { return x_ * y_; });
				}
				case ir::Op::eDiv: {
					return b.lo > 0 ? corners([](const s64 x_, const s64 y_) { return x_ / y_; }) : unknown;
				}
				case ir::Op::eMod: {
					if (b.lo <= 0) {
						return unknown;
					}

					/* OpSRem: the result takes the sign of the dividend, as `%` does here */
					const auto max = b.hi - 1;
					return within(
						whole_,
						a.lo < 0 ? std::max(a.lo, -max) : 0,
						a.hi > 0 ? std::min(a.hi, max) : 0,
						subgroup_
					);
				}
				case ir::Op::eShl: {
					const auto shift = [](const s64 x_, const s64 y_) { return x_ * (s64 { 1 } << y_); };
					return shifts ? corners(shift) : unknown;
				}
				case ir::Op::eShr: {
					return shifts ? corners([](const s64 x_, const s64 y_) { return x_ >> y_; }) : unknown;
				}
				case ir::Op::eBitAnd: {
					return a.lo >= 0 && b.lo >= 0 ? within(whole_, 0, std::min(a.hi, b.hi), subgroup_) : unknown;
				}
				default: return unknown;
			}
		}

		void walk() {
			for (const auto& constant : mod.constants) {
				expr(constant.value);
			}

			for (const auto& fn : mod.functions) {
				if (fn.body.has_value()) {
					scope.clear();
					stmt(fn.body->root);
				}
			}
		}
	};
}

/**/

Vector<Opt<ir::ValueRange>> ir::analyzeRanges(ref<const ir::Module> mod_) {
	RangeWalker walker { mod_ };
	walker.written.resize(mod_.stmts.size(), false);
	walker.out.reserve(mod_.exprs.size());
	for (const auto& e : mod_.exprs) {
		walker.out.emplace_back(walker.wholeType(e.type));
	}

	/* without a `main` the entry and the local size are defaults, not facts */
	const auto hasMain = std::ranges::any_of(
		mod_.functions,
		[](ref<const ir::FunctionDecl> fn_) { return fn_.name == "main" && fn_.body.has_value(); }
	);
	if (hasMain && mod_.entry == ir::EntryKind::eCompute) {
		u64 size = 1u;
		for (const auto axis : mod_.attributes.localSize) {
			/* saturates, so the product cannot overflow */
			size = std::min<u64>(size * axis, u64 { 1u } << 32u);
		}
		walker.workgroup = size < (u64 { 1u } << 32u) ? static_cast<s64>(size) : 0;
	}

	/* the first walk finds every written local, so the second one may trust the others */
	walker.walk();
	walker.walk();
	return std::move(walker.out);
}

ir::Diagnostics ir::checkAssumedSubgroupSize(ref<const Module> mod_) {
	const auto ranges = analyzeRanges(mod_);
	Diagnostics warnings {};
	for (const auto& e : mod_.exprs) {
		if (e.kind != ExprKind::eIndex || e.operands.size() != 2uz || e.operands[0].index >= mod_.exprs.size() ||
			e.operands[1].index >= mod_.exprs.size()) {
			continue;
		}

		const auto* base = std::addressof(mod_.exprs[e.operands[0].index]);
		const auto& index = mod_.exprs[e.operands[1].index];
		const auto range = ranges[e.operands[1].index];
		if (base->type.index >= mod_.types.size() || not range.has_value() || not range->subgroup || range->loose) {
			continue;
		}

		/* `count` is 0 for a runtime-sized array */
		const auto& array = mod_.types[base->type.index];
		if (array.kind != TypeKind::eArray || array.count == 0u || range->hi < s64 { array.count }) {
			continue;
		}

		while (base->kind == ExprKind::eIndex && not base->operands.empty() &&
			base->operands[0].index < mod_.exprs.size()) {
			base = std::addressof(mod_.exprs[base->operands[0].index]);
		}

		/* the name of a call is the callee, not the array */
		const auto named = base->kind == ExprKind::eNameRef || base->kind == ExprKind::eField;
		warnings.emplace_back(
			Diagnostic::warning(
				codes::asl("assumed-subgroup-size"),
				(named ? "index into '" + base->name + "'" : String { "index" }) + " can reach " +
				String { std::to_string(range->hi) } +
				" but the array has " + String { std::to_string(array.count) } + " elements"
			)
			.at(spanIn(mod_, index.loc))
			.note("subgroup sizes from 1 to 128 are possible; clamp the index or size the array for the largest index")
		);
	}

	return warnings;
}
