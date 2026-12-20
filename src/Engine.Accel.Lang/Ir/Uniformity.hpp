#pragma once

#include "Module.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::accel::lang::ir {
	/* why a value differs between invocations */
	enum class LaneSource : u8 {
		eNone,
		eForwardInput,
		eBuiltinVariable,
		eBuiltinCall,
		eUserCall,
		eParameter,
		eStorageRead,
		eLocal,
		eWorkgroup,
		eResource
	};

	struct Uniformity {
		/* by StmtRef: false when the statement may run under lane-dependent control */
		Vector<bool> uniformStmt;
		/* by FunctionRef: contains (directly or through calls) a builtin that needs uniform control flow */
		Vector<bool> requiresUniform;
		/* by StmtRef: the outermost lane-dependent condition that makes the statement non-uniform; only meaningful where `uniformStmt` is false */
		Vector<SourceLoc> divergedBy;
		/* by ExprRef: true when the value is the same in every invocation of the group */
		Vector<bool> uniformExpr;
		/* by ExprRef: where the first lane-dependent leaf sits (depth-first); only meaningful where `uniformExpr` is false */
		Vector<SourceLoc> laneSource;
		/* by ExprRef: why that leaf is lane-dependent */
		Vector<LaneSource> laneKind;
		/* by ExprRef: that leaf's expression, for its name */
		Vector<ExprRef> laneLeaf;
	};

	/* whole source range of an expression: its head token widened over its operands */
	[[nodiscard]] SourceLoc exprRange(ref<const Module> mod_, const ExprRef ref_, const SourceLoc fallback_);

	/**
	 * @param needsUniform_ true for builtin names (variable or call) that are only valid under uniform control; default none
	 */
	[[nodiscard]] Uniformity analyzeUniformity(
		ref<const Module> mod_,
		FnRef<bool(StringView)> needsUniform_ = [](StringView) { return false; }
	);
}
