module;

module Engine.Accel.Lang;

import std;

import :Ir.Spirv.SpirvEmitter.Impl;
import :Ir.Uniformity;

namespace hg::engine::accel::lang::ir::spirv {
	namespace {
		/* whether `expr_` holds a `&&`, `||` or ternary that invocations of one subgroup can decide differently */
		[[nodiscard]] bool splits(ref<const Module> mod_, ref<const Uniformity> uniformity_, const ExprRef expr_);
	}

	/*
	 * A subgroup operation combines exactly the invocations of the subgroup that execute it in the structure of the source:
	 * those that took the same branch or are in the same loop iteration. They are together again after the closing brace of
	 * the `if` or loop. Invocations that left take no part for a while: after `continue` until the next iteration, after
	 * `break` until that loop ends, after `return` until that function ends and its callers are together again.
	 */
	void Impl::reconvergence() {
		if (subgroupOperations.empty()) {
			return;
		}

		const auto uniformity = analyzeUniformity(mod);
		Vector<StmtRef> open {};
		for (auto f = 0uz; f < mod.functions.size(); ++f) {
			if (reachedFunctions[f] && mod.functions[f].body.has_value()) {
				open.push_back(mod.functions[f].body->root);
			}
		}

		while (not open.empty() && not maximalReconvergence) {
			const auto ref_ = open.back();
			open.pop_back();
			if (ref_.index >= mod.stmts.size()) {
				continue;
			}

			const auto& s = mod.stmts[ref_.index];
			const auto branches = s.kind == StmtKind::eIf || s.kind == StmtKind::eFor || s.kind == StmtKind::eWhile;
			maximalReconvergence = (branches && s.lhs.index < mod.exprs.size() && uniformity.exprScope[s.lhs.index] == UniformScope::eLane)
				|| splits(mod, uniformity, s.lhs) || splits(mod, uniformity, s.rhs);
			open.insert(open.end(), s.children.begin(), s.children.end());
		}

		if (maximalReconvergence) {
			extensions.emplace("SPV_KHR_maximal_reconvergence");
		}
	}
}

/**/

namespace hg::engine::accel::lang::ir::spirv {
	namespace {
		bool splits(ref<const Module> mod_, ref<const Uniformity> uniformity_, const ExprRef expr_) {
			if (expr_.index >= mod_.exprs.size()) {
				return false;
			}

			const auto& e = mod_.exprs[expr_.index];
			const auto shortCircuits = e.kind == ExprKind::eTernary ||
				(e.kind == ExprKind::eBinary && (e.op == Op::eLogicalAnd || e.op == Op::eLogicalOr));
			if (shortCircuits && uniformity_.exprScope[e.operands.front().index] == UniformScope::eLane) {
				return true;
			}

			return std::ranges::any_of(e.operands, [&](const ExprRef operand_) { return splits(mod_, uniformity_, operand_); });
		}
	}
}
