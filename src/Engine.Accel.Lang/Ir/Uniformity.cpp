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
	/* the condition behind non-uniform control; the outermost one of the weakest scope wins */
	struct Cause {
		ir::UniformScope scope = ir::UniformScope::eWorkgroup;
		ir::SourceLoc at {};
	};

	struct FunctionWalker {
		/* the lane-dependent leaf the current `eval` found, consumed by `exprScope` */
		struct Leaf {
			ir::LaneSource kind = ir::LaneSource::eNone;
			ir::ExprRef expr {};
		};

		ref<const ir::Module> mod;
		FnRef<bool(StringView)> needsUniform;
		ir::Uniformity& out;

		/* shortcut: locals keyed by name without scope shadowing; a shadowing redeclaration merges with the outer one (conservative) */
		DenseMap<String, ir::UniformScope> divergent {};
		std::set<String> params {};
		/* `&mut` alias name -> every local it may name; kept over block ends, so an inner alias never hides an outer one */
		DenseMap<String, DenseSet<String>> alias {};
		bool changed = false;
		bool direct = false;
		/* sticky taint of a divergent break/continue in the current loop / return in the function */
		Cause loopTaint {};
		Cause fnTaint {};
		Leaf leaf {};

		/* a raise keeps the old cause unless the scope really got weaker */
		static void raise(ref<Cause> into_, ref<const Cause> from_) {
			if (from_.scope > into_.scope) {
				into_ = from_;
			}
		}

		void mark(const String& name_, const ir::UniformScope scope_) {
			auto& slot = divergent[name_];
			if (scope_ > slot) {
				slot = scope_;
				changed = true;
			}
		}

		[[nodiscard]] ir::UniformScope lane(const ir::LaneSource kind_, const ir::ExprRef at_) {
			leaf = { kind_, at_ };
			return ir::UniformScope::eLane;
		}

		/* scope of a subgroup operation whose operands have the scope `value_` */
		[[nodiscard]] ir::UniformScope subgroupResult(
			ref<const ir::SpirvForm> form_,
			const ir::ExprRef at_,
			const ir::UniformScope value_
		) {
			const auto op = static_cast<spv::Op>(form_.code);
			const auto scan = form_.group == spv::GroupOperation::InclusiveScan
				|| form_.group == spv::GroupOperation::ExclusiveScan;
			if (scan || op == spv::Op::OpGroupNonUniformElect) {
				return lane(ir::LaneSource::eBuiltinCall, at_);
			}

			/* a mask given by the caller may differ per invocation, unlike the condition of a ballot */
			const auto& operands = mod.exprs[at_.index].operands;
			if (op == spv::Op::OpGroupNonUniformBallotBitCount && value_ != ir::UniformScope::eWorkgroup &&
				mod.types[mod.exprs[operands.front().index].type.index].kind == ir::TypeKind::eVector) {
				leaf = {};
				return value_;
			}

			/* the row found by name is the `genF` one, only the result type tells integer from float */
			const auto minMax = op == spv::Op::OpGroupNonUniformFMin || op == spv::Op::OpGroupNonUniformFMax;
			/* an operation that returns its operand when all operands are equal keeps workgroup scope, not with NaN */
			const auto keepsEqual = op == spv::Op::OpGroupNonUniformAny || op == spv::Op::OpGroupNonUniformAll
				|| op == spv::Op::OpGroupNonUniformBroadcastFirst
				|| (minMax && mod.types[mod.exprs[at_.index].type.index].scalar != ir::ScalarKind::eFloat);
			if (keepsEqual && value_ == ir::UniformScope::eWorkgroup) {
				return value_;
			}

			leaf = { ir::LaneSource::eSubgroup, at_ };
			return ir::UniformScope::eSubgroup;
		}

		/* records the scope per expression, joined over every pass and call site that evaluates it */
		[[nodiscard]] ir::UniformScope exprScope(ir::ExprRef ref_) {
			if (ref_.index >= mod.exprs.size()) {
				return ir::UniformScope::eWorkgroup;
			}

			leaf = {};
			const auto scope = eval(ref_);
			if (scope > out.exprScope[ref_.index]) {
				out.exprScope[ref_.index] = scope;
				out.uniformExpr[ref_.index] = false;
				auto source = leaf;
				if (source.kind == ir::LaneSource::eNone) {
					/* first operand of that scope, depth-first */
					for (const auto op : mod.exprs[ref_.index].operands) {
						if (op.index < mod.exprs.size() && out.exprScope[op.index] == scope) {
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
			return scope;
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

			const auto* const form = ir::findBuiltinSpirvForm(name_);
			if (form == nullptr) {
				return false;
			}

			switch (form->kind) {
				case ir::SpirvFormKind::eExtInst:
				case ir::SpirvFormKind::eExtInstNested: return true;
				case ir::SpirvFormKind::eCore: {
					const auto op = static_cast<spv::Op>(form->code);
					return op == spv::Op::OpFMod || op == spv::Op::OpTranspose || op == spv::Op::OpImageQuerySize;
				}
				case ir::SpirvFormKind::eLower: {
					const auto lowering = static_cast<ir::BuiltinLowering>(form->code);
					return lowering == ir::BuiltinLowering::eDot || lowering == ir::BuiltinLowering::eCameraRelative ||
						lowering == ir::BuiltinLowering::eTextureSize;
				}
				case ir::SpirvFormKind::eSubgroup: return false;
			}
			return false;
		}

		[[nodiscard]] ir::UniformScope eval(ir::ExprRef ref_) {
			const auto& e = mod.exprs[ref_.index];
			auto joined = ir::UniformScope::eWorkgroup;
			for (const auto op : e.operands) {
				joined = std::max(joined, exprScope(op));
			}

			switch (e.kind) {
				case ir::ExprKind::eLiteral: {
					return ir::UniformScope::eWorkgroup;
				}
				case ir::ExprKind::eNameRef: {
					if (e.local) {
						const auto it = divergent.find(e.name);
						const auto scope = it != divergent.end() ? it->second : ir::UniformScope::eLane;
						if (scope != ir::UniformScope::eWorkgroup) {
							const auto isParam = params.contains(e.name);
							leaf = {
								scope == ir::UniformScope::eSubgroup ?
									ir::LaneSource::eSubgroup :
									isParam ? ir::LaneSource::eParameter : ir::LaneSource::eLocal,
								ref_
							};
						}
						return scope;
					}
					if (e.constant.index < mod.constants.size()) {
						return ir::UniformScope::eWorkgroup;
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
						case ir::BindClass::eUniformBuffer: return ir::UniformScope::eWorkgroup;
						/* #7: a writable storage buffer can change under the invocations */
						case ir::BindClass::eStorageBuffer: {
							return binding.access == ir::Access::eRead
								? ir::UniformScope::eWorkgroup
								: lane(ir::LaneSource::eStorageRead, ref_);
						}
						case ir::BindClass::eTexture: return lane(ir::LaneSource::eResource, ref_);
						case ir::BindClass::eSampler: return lane(ir::LaneSource::eResource, ref_);
						case ir::BindClass::ePushConstant: return ir::UniformScope::eWorkgroup;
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
							assignTo(e.operands[i], ir::UniformScope::eLane);
						}
					}
					const auto* variable = ir::findBuiltinVariable(e.name);
					if (variable != nullptr) {
						if (variable->scope != ir::UniformScope::eWorkgroup && variable->scope >= joined) {
							leaf = {
								variable->scope == ir::UniformScope::eSubgroup ?
									ir::LaneSource::eSubgroup :
									ir::LaneSource::eBuiltinVariable,
								ref_
							};
						}
						return std::max(joined, variable->scope);
					}
					const auto* const form = ir::findBuiltinSpirvForm(e.name);
					if (form != nullptr && form->kind == ir::SpirvFormKind::eSubgroup) {
						return subgroupResult(*form, ref_, joined);
					}

					return pureBuiltin(e.name) ? joined : lane(ir::LaneSource::eBuiltinCall, ref_);
				}
				case ir::ExprKind::eCall: {
					/* the callee may write anything into a `&mut` argument */
					if (e.function.index < mod.functions.size()) {
						const auto& callee = mod.functions[e.function.index].params;
						for (auto i = 0uz; i < e.operands.size() && i < callee.size(); ++i) {
							if (callee[i].kind == ir::ParamKind::eRefMut) {
								assignTo(e.operands[i], ir::UniformScope::eLane);
							}
						}
					}
					/* shortcut: user call results are lane-dependent; upgrade with a return-uniformity pass */
					return lane(ir::LaneSource::eUserCall, ref_);
				}
				default: {
					/* field, index, unary, binary, construct, ternary: the join of the operands */
					return joined;
				}
			}
		}

		/* `cond_`: condition around the statement; of condition, loop, return the first of the weakest scope wins */
		[[nodiscard]] Cause control(ref<const Cause> cond_) const noexcept {
			auto now = cond_;
			raise(now, loopTaint);
			raise(now, fnTaint);
			return now;
		}

		[[nodiscard]] static Cause nest(
			ref<const Cause> cond_,
			const ir::UniformScope scope_,
			const ir::SourceLoc at_
		) {
			auto inner = cond_;
			raise(inner, Cause { scope_, at_ });
			return inner;
		}

		[[nodiscard]] ir::SourceLoc locOf(const ir::ExprRef ref_, ref<const ir::Stmt> owner_) const {
			return ir::exprRange(mod, ref_, owner_.loc);
		}

		/* locals a place may be rooted at: the written name and what it aliases; empty when none */
		[[nodiscard]] DenseSet<String> rootsOf(ir::ExprRef place_) const {
			while (place_.index < mod.exprs.size()) {
				const auto& e = mod.exprs[place_.index];
				if ((e.kind == ir::ExprKind::eField || e.kind == ir::ExprKind::eIndex || e.kind == ir::ExprKind::eRange) && not e.operands.empty()) {
					place_ = e.operands.front();
					continue;
				}
				if (e.kind == ir::ExprKind::eNameRef && e.local) {
					DenseSet<String> roots { e.name };
					const auto it = alias.find(e.name);
					if (it != alias.end()) {
						roots.insert(it->second.begin(), it->second.end());
					}
					return roots;
				}
				break;
			}
			return {};
		}

		void assignTo(ir::ExprRef place_, const ir::UniformScope scope_) {
			for (const auto& root : rootsOf(place_)) {
				mark(root, scope_);
			}
		}

		void stmt(ir::StmtRef ref_, ref<const Cause> cond_) {
			if (ref_.index >= mod.stmts.size()) {
				return;
			}

			const auto& s = mod.stmts[ref_.index];
			const auto now = control(cond_);
			out.stmtScope[ref_.index] = now.scope;
			out.uniformStmt[ref_.index] = now.scope == ir::UniformScope::eWorkgroup;
			if (now.scope != ir::UniformScope::eWorkgroup) {
				out.divergedBy[ref_.index] = now.at;
			}

			switch (s.kind) {
				case ir::StmtKind::eDeclareLocal: {
					/* evaluate first: builtin detection must run under divergent control too */
					const auto init = exprScope(s.lhs);
					mark(s.name, std::max(now.scope, init));
					break;
				}
				case ir::StmtKind::eDeclareRef: {
					mark(s.name, exprScope(s.lhs));
					const auto roots = rootsOf(s.lhs);
					alias[s.name].insert(roots.begin(), roots.end());
					break;
				}
				case ir::StmtKind::eAssign: {
					const auto value = exprScope(s.rhs);
					/* the written place too: a lane-dependent index decides which element is written */
					const auto place = exprScope(s.lhs);
					assignTo(s.lhs, std::max({ value, place, now.scope }));
					break;
				}
				case ir::StmtKind::eExpr: {
					(void)exprScope(s.lhs);
					break;
				}
				case ir::StmtKind::eReturn: {
					(void)exprScope(s.lhs);
					raise(fnTaint, now);
					break;
				}
				case ir::StmtKind::eBreak:
				case ir::StmtKind::eContinue: {
					raise(loopTaint, now);
					break;
				}
				case ir::StmtKind::eIf: {
					const auto scope = exprScope(s.lhs);
					const auto inner = nest(cond_, scope, locOf(s.lhs, s));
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

		void loop(ref<const ir::Stmt> s_, ref<const Cause> cond_) {
			const auto outer = loopTaint;
			const auto fnBefore = fnTaint.scope;
			const auto isFor = s_.kind == ir::StmtKind::eFor && s_.children.size() == 3uz;
			if (isFor) {
				stmt(s_.children[0], cond_);
			}

			/* a divergent break/continue taints the whole loop (condition, later iterations): rerun while it rises */
			auto taint = outer;
			for (;;) {
				loopTaint = taint;
				auto scope = exprScope(s_.lhs);
				if (s_.lhs.index >= mod.exprs.size() && s_.kind == ir::StmtKind::eFor) {
					scope = ir::UniformScope::eLane;
				}
				const auto inner = nest(cond_, scope, locOf(s_.lhs, s_));
				if (isFor) {
					stmt(s_.children[1], inner);
					stmt(s_.children[2], inner);
				} else if (not s_.children.empty()) {
					stmt(s_.children.front(), inner);
				}
				/* a divergent return in the body leaves the loop for some lanes only: same as a divergent break */
				if (fnTaint.scope > fnBefore) {
					raise(loopTaint, fnTaint);
				}
				if (loopTaint.scope <= taint.scope) {
					break;
				}

				taint = loopTaint;
			}
			loopTaint = outer;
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
	result.stmtScope.assign(mod_.stmts.size(), UniformScope::eWorkgroup);
	result.exprScope.assign(mod_.exprs.size(), UniformScope::eWorkgroup);

	for (auto f = 0uz; f < mod_.functions.size(); ++f) {
		const auto& fn = mod_.functions[f];
		if (not fn.body.has_value()) {
			continue;
		}

		FunctionWalker walker { mod_, needsUniform_, result };
		for (const auto& param : fn.params) {
			walker.mark(param.name, UniformScope::eLane);
			walker.params.insert(param.name);
		}
		do {
			walker.changed = false;
			walker.loopTaint = walker.fnTaint = {};
			walker.stmt(fn.body->root, {});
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
