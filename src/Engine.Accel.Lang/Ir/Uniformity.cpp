module;

#include <spirv/unified1/spirv.hpp11>

module Engine.Accel.Lang;

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

/* whole source range of an expression; an expression's own loc marks only its head token */
ir::SourceLoc ir::exprRange(ref<const Module> mod_, const ExprRef ref_, const SourceLoc fallback_) {
	if (ref_.index >= mod_.exprs.size()) {
		return fallback_;
	}

	auto loc = mod_.exprs[ref_.index].loc;
	auto end = loc.offset + loc.length;
	for (const auto operand : mod_.exprs[ref_.index].operands) {
		const auto inner = exprRange(mod_, operand, fallback_);
		if (inner.source != loc.source) {
			continue;
		}
		end = std::max(end, inner.offset + inner.length);
		if (inner.offset < loc.offset) {
			loc.line = inner.line;
			loc.column = inner.column;
			loc.offset = inner.offset;
		}
	}
	/* closing `)`/`]` of calls and indexes; a field reuses its base's loc and adds `.name` */
	switch (mod_.exprs[ref_.index].kind) {
		case ExprKind::eCall:
		case ExprKind::eIndex:
		case ExprKind::eConstruct:
		case ExprKind::eNonUniform: end += mod_.exprs[ref_.index].operands.empty() ? 2u : 1u; break;
		/* builtin variables (`frag_coord`) have no parentheses */
		case ExprKind::eBuiltin:
			if (findBuiltinVariable(mod_.exprs[ref_.index].name) == nullptr) {
				end += mod_.exprs[ref_.index].operands.empty() ? 2u : 1u;
			}
			break;
		default: break;
	}
	if (mod_.exprs[ref_.index].kind == ExprKind::eField) {
		end += 1u + static_cast<u32>(mod_.exprs[ref_.index].name.size());
	}
	loc.length = end - loc.offset;
	return loc;
}

namespace {
	struct FunctionWalker {
		/* the lane-dependent leaf the current `eval` found, consumed by `exprUniform` */
		struct Leaf {
			ir::LaneSource kind = ir::LaneSource::eNone;
			ir::ExprRef expr {};
		};

		ref<const ir::Module> mod;
		FnRef<bool(StringView)> needsUniform;
		ir::Uniformity& out;

		/* shortcut: locals keyed by name without scope shadowing; a shadowing redeclaration merges with the outer one (conservative) */
		std::map<String, bool> divergent {};
		std::set<String> params {};
		/* `&mut` alias name -> root local */
		std::map<String, String> alias {};
		bool changed = false;
		bool direct = false;
		/* sticky taint of a divergent break/continue in the current loop / return in the function */
		bool loopTaint = false;
		bool fnTaint = false;
		/* the condition behind each taint */
		ir::SourceLoc loopCause {};
		ir::SourceLoc fnCause {};
		Leaf leaf {};

		void mark(const String& name_, bool lane_) {
			auto& slot = divergent[name_];
			if (lane_ && not slot) {
				slot = true;
				changed = true;
			}
		}

		[[nodiscard]] bool lane(const ir::LaneSource kind_, const ir::ExprRef at_) {
			leaf = { kind_, at_ };
			return false;
		}

		/* records the verdict per expression, AND-ed over every pass and call site that evaluates it */
		[[nodiscard]] bool exprUniform(ir::ExprRef ref_) {
			if (ref_.index >= mod.exprs.size()) {
				return true;
			}

			leaf = {};
			const auto verdict = eval(ref_);
			if (not verdict && out.uniformExpr[ref_.index]) {
				out.uniformExpr[ref_.index] = false;
				auto source = leaf;
				if (source.kind == ir::LaneSource::eNone) {
					/* first lane-dependent operand, depth-first */
					for (const auto op : mod.exprs[ref_.index].operands) {
						if (op.index < mod.exprs.size() && not out.uniformExpr[op.index]) {
							source = { out.laneKind[op.index], out.laneLeaf[op.index] };
							break;
						}
					}
				}
				out.laneKind[ref_.index] = source.kind;
				out.laneLeaf[ref_.index] = source.expr;
				if (source.expr.index < mod.exprs.size()) {
					out.laneSource[ref_.index] = mod.exprs[source.expr.index].loc;
				}
			}
			leaf = {};
			return verdict;
		}

		/* #8: pure maths and queries keep their operands' uniformity; everything else (derivatives, sampling, reads, atomics) does not */
		[[nodiscard]] static bool pureBuiltin(StringView name_) {
			if (name_ == "bitcast") {
				return true;
			}

			const auto* fn = ir::findBuiltinFunction(name_);
			if (fn == nullptr || fn->needsUniformControl) {
				return false;
			}

			const auto it = std::ranges::find(ir::builtinFunctionSpirv, name_, &ir::BuiltinSpirv::name);
			if (it == std::end(ir::builtinFunctionSpirv)) {
				return false;
			}

			switch (it->form.kind) {
				case ir::SpirvFormKind::eExtInst:
				case ir::SpirvFormKind::eExtInstNested: return true;
				case ir::SpirvFormKind::eCore: {
					const auto op = static_cast<spv::Op>(it->form.code);
					return op == spv::Op::OpFMod || op == spv::Op::OpTranspose || op == spv::Op::OpImageQuerySize;
				}
				case ir::SpirvFormKind::eLower: {
					const auto lowering = static_cast<ir::BuiltinLowering>(it->form.code);
					return lowering == ir::BuiltinLowering::eDot || lowering == ir::BuiltinLowering::eCameraRelative ||
						lowering == ir::BuiltinLowering::eTextureSize;
				}
			}
			return false;
		}

		[[nodiscard]] bool eval(ir::ExprRef ref_) {
			const auto& e = mod.exprs[ref_.index];
			bool uniform = true;
			for (const auto op : e.operands) {
				uniform = exprUniform(op) && uniform;
			}

			switch (e.kind) {
				case ir::ExprKind::eLiteral: {
					return true;
				}
				case ir::ExprKind::eNameRef: {
					if (e.local) {
						const auto it = divergent.find(e.name);
						if (it != divergent.end() && not it->second) {
							return true;
						}

						return lane(params.contains(e.name) ? ir::LaneSource::eParameter : ir::LaneSource::eLocal, ref_);
					}
					if (e.constant.index < mod.constants.size()) {
						return true;
					}

					auto index = e.binding.index;
					if (index == ~0uL) {
						const auto it = std::ranges::find(mod.bindings, e.name, &ir::BindingDecl::localName);
						index = it == mod.bindings.end() ? ~0uL : static_cast<u32>(it - mod.bindings.begin());
					}
					if (index >= mod.bindings.size()) {
						return lane(ir::LaneSource::eForwardInput, ref_);
					}
					/* storage reads are uniform when their index operands are (checked by the eIndex operands) */
					const auto& binding = mod.bindings[index];
					switch (binding.bindClass) {
						case ir::BindClass::eUniformBuffer: return true;
						/* #7: a writable storage buffer can change under the invocations */
						case ir::BindClass::eStorageBuffer: {
							return binding.access == ir::Access::eRead || lane(ir::LaneSource::eStorageRead, ref_);
						}
						case ir::BindClass::eTexture: return lane(ir::LaneSource::eResource, ref_);
						case ir::BindClass::eSampler: return lane(ir::LaneSource::eResource, ref_);
						case ir::BindClass::ePushConstant: return true;
						case ir::BindClass::eStorageImage: return lane(ir::LaneSource::eResource, ref_);
						case ir::BindClass::eAccelerationStructure: return lane(ir::LaneSource::eResource, ref_);
						case ir::BindClass::eWorkgroup: return lane(ir::LaneSource::eWorkgroup, ref_);
						default: return lane(ir::LaneSource::eForwardInput, ref_);
					}
				}
				case ir::ExprKind::eBuiltin: {
					direct = direct || needsUniform(e.name);
					/* the `&mut` out argument of a builtin is filled with a lane-dependent result */
					for (auto i = 0uz; i < e.operands.size(); ++i) {
						if (ir::builtinWritesArg(e.name, i)) {
							assignTo(e.operands[i], true);
						}
					}
					const auto* variable = ir::findBuiltinVariable(e.name);
					if (variable != nullptr) {
						return variable->uniform ? uniform : lane(ir::LaneSource::eBuiltinVariable, ref_);
					}
					return pureBuiltin(e.name) ? uniform : lane(ir::LaneSource::eBuiltinCall, ref_);
				}
				case ir::ExprKind::eCall: {
					/* shortcut: user call results are lane-dependent; upgrade with a return-uniformity pass */
					return lane(ir::LaneSource::eUserCall, ref_);
				}
				default: {
					/* field, index, unary, binary, construct, ternary: uniform iff all operands are */
					return uniform;
				}
			}
		}

		/* `cond_`: the outermost lane-dependent condition around the statement, None under uniform control */
		[[nodiscard]] bool divergentNow(ref<const Opt<ir::SourceLoc>> cond_) const noexcept {
			return cond_.has_value() || loopTaint || fnTaint;
		}

		[[nodiscard]] ir::SourceLoc causeNow(ref<const Opt<ir::SourceLoc>> cond_) const noexcept {
			return cond_.has_value() ? *cond_ : loopTaint ? loopCause : fnCause;
		}

		/* keeps an inherited cause: the outermost divergent condition wins */
		[[nodiscard]] Opt<ir::SourceLoc> nest(ref<const Opt<ir::SourceLoc>> cond_, const bool lane_, const ir::SourceLoc at_) const {
			return cond_.has_value() || not lane_ ? cond_ : SomeVal<ir::SourceLoc>(at_);
		}

		[[nodiscard]] ir::SourceLoc locOf(const ir::ExprRef ref_, ref<const ir::Stmt> owner_) const {
			return ir::exprRange(mod, ref_, owner_.loc);
		}

		/* local a place is rooted at, aliases resolved to their root; empty when none */
		[[nodiscard]] String rootOf(ir::ExprRef place_) const {
			while (place_.index < mod.exprs.size()) {
				const auto& e = mod.exprs[place_.index];
				if ((e.kind == ir::ExprKind::eField || e.kind == ir::ExprKind::eIndex || e.kind == ir::ExprKind::eRange) && not e.operands.empty()) {
					place_ = e.operands.front();
					continue;
				}
				if (e.kind == ir::ExprKind::eNameRef && e.local) {
					const auto it = alias.find(e.name);
					return it != alias.end() ? it->second : e.name;
				}
				break;
			}
			return {};
		}

		void assignTo(ir::ExprRef place_, bool lane_) {
			const auto root = rootOf(place_);
			if (not root.empty()) {
				mark(root, lane_);
			}
			/* the written name itself too (an alias), so reads through it see the write */
			while (place_.index < mod.exprs.size()) {
				const auto& e = mod.exprs[place_.index];
				if ((e.kind == ir::ExprKind::eField || e.kind == ir::ExprKind::eIndex || e.kind == ir::ExprKind::eRange) && not e.operands.empty()) {
					place_ = e.operands.front();
					continue;
				}
				if (e.kind == ir::ExprKind::eNameRef && e.local) {
					mark(e.name, lane_);
				}
				return;
			}
		}

		void stmt(ir::StmtRef ref_, ref<const Opt<ir::SourceLoc>> cond_) {
			if (ref_.index >= mod.stmts.size()) {
				return;
			}

			const auto& s = mod.stmts[ref_.index];
			out.uniformStmt[ref_.index] = not divergentNow(cond_);
			if (divergentNow(cond_)) {
				out.divergedBy[ref_.index] = causeNow(cond_);
			}

			switch (s.kind) {
				case ir::StmtKind::eDeclareLocal: {
					/* evaluate first: builtin detection must run under divergent control too */
					const auto initLane = s.lhs.index < mod.exprs.size() && not exprUniform(s.lhs);
					mark(s.name, divergentNow(cond_) || initLane);
					break;
				}
				case ir::StmtKind::eDeclareRef: {
					mark(s.name, not exprUniform(s.lhs));
					const auto root = rootOf(s.lhs);
					if (not root.empty()) {
						alias[s.name] = root;
					}
					break;
				}
				case ir::StmtKind::eAssign: {
					const auto lane = not exprUniform(s.rhs) || divergentNow(cond_);
					assignTo(s.lhs, lane);
					(void)exprUniform(s.lhs);
					break;
				}
				case ir::StmtKind::eExpr: {
					(void)exprUniform(s.lhs);
					break;
				}
				case ir::StmtKind::eReturn: {
					(void)exprUniform(s.lhs);
					if (not fnTaint && divergentNow(cond_)) {
						fnTaint = true;
						fnCause = causeNow(cond_);
					}
					break;
				}
				case ir::StmtKind::eBreak:
				case ir::StmtKind::eContinue: {
					if (not loopTaint && divergentNow(cond_)) {
						loopTaint = true;
						loopCause = causeNow(cond_);
					}
					break;
				}
				case ir::StmtKind::eIf: {
					const auto inner = nest(cond_, not exprUniform(s.lhs), locOf(s.lhs, s));
					for (const auto child : s.children) {
						stmt(child, inner);
					}
					break;
				}
				case ir::StmtKind::eFor:
				case ir::StmtKind::eWhile: {
					loop(s, cond_);
					break;
				}
				default: {
					/* block, `when` (resolved before; remaining arms count as uniform control), discard */
					for (const auto child : s.children) {
						stmt(child, cond_);
					}
				}
			}
		}

		void loop(ref<const ir::Stmt> s_, ref<const Opt<ir::SourceLoc>> cond_) {
			const auto outer = loopTaint;
			const auto outerCause = loopCause;
			const auto fnBefore = fnTaint;
			const auto isFor = s_.kind == ir::StmtKind::eFor && s_.children.size() == 3uz;
			if (isFor) {
				stmt(s_.children[0], cond_);
			}

			/* a divergent break/continue taints the whole loop (condition and later iterations): rerun once with the taint set */
			auto taint = outer;
			for (auto pass = 0; pass < 2; ++pass) {
				loopTaint = taint;
				const auto lane = not exprUniform(s_.lhs) || (s_.lhs.index >= mod.exprs.size() && s_.kind == ir::StmtKind::eFor);
				const auto inner = nest(cond_, lane, locOf(s_.lhs, s_));
				if (isFor) {
					stmt(s_.children[1], inner);
					stmt(s_.children[2], inner);
				} else if (not s_.children.empty()) {
					stmt(s_.children.front(), inner);
				}
				/* a divergent return in the body leaves the loop for some lanes only: same as a divergent break */
				if ((loopTaint && not taint) || (pass == 0 && fnTaint && not fnBefore)) {
					if (not loopTaint) {
						loopCause = fnCause;
					}
					taint = true;
					continue;
				}
				break;
			}
			loopTaint = outer;
			loopCause = outerCause;
		}
	};
}

ir::Uniformity ir::analyzeUniformity(ref<const Module> mod_, FnRef<bool(StringView)> needsUniform_) {
	Uniformity result {};
	result.uniformStmt.assign(mod_.stmts.size(), true);
	result.requiresUniform.assign(mod_.functions.size(), false);
	result.divergedBy.assign(mod_.stmts.size(), SourceLoc {});
	result.uniformExpr.assign(mod_.exprs.size(), true);
	result.laneSource.assign(mod_.exprs.size(), SourceLoc {});
	result.laneKind.assign(mod_.exprs.size(), LaneSource::eNone);
	result.laneLeaf.assign(mod_.exprs.size(), ExprRef {});

	for (auto f = 0uz; f < mod_.functions.size(); ++f) {
		const auto& fn = mod_.functions[f];
		if (not fn.body.has_value()) {
			continue;
		}

		FunctionWalker walker { mod_, needsUniform_, result };
		for (const auto& param : fn.params) {
			walker.mark(param.name, true);
			walker.params.insert(param.name);
		}
		do {
			walker.changed = false;
			walker.loopTaint = walker.fnTaint = false;
			walker.stmt(fn.body->root, None);
		} while (walker.changed);
		result.requiresUniform[f] = walker.direct;
	}

	for (bool grew = true; grew;) {
		grew = false;
		for (auto f = 0u; f < mod_.functions.size(); ++f) {
			if (result.requiresUniform[f]) {
				continue;
			}
			for (const auto callee : usageOf(mod_, f).calledFunctions) {
				if (callee < result.requiresUniform.size() && result.requiresUniform[callee]) {
					result.requiresUniform[f] = grew = true;
					break;
				}
			}
		}
	}
	return result;
}
