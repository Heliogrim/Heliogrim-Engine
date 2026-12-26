module;

module Engine.Accel.Lang;

import std;

using namespace hg::engine::accel::lang;
using namespace hg;

namespace {
	[[nodiscard]] Unexpected<ir::Diagnostics> failure(ir::Diagnostic diagnostic_);

	/* true if a call anywhere below `stmts_` satisfies `pred_`; builtins count as calls */
	template <typename Pred_>
	[[nodiscard]] bool anyCall(ref<const ir::Module> mod_, std::span<const u32> stmts_, Pred_ pred_);

	/* replaces the value of the return `at_` by its member `field_`; true if a constructor with calls stays whole */
	[[nodiscard]] bool cutReturn(ref<ir::Module> out_, ref<const ir::Slicer> probe_, u32 at_, size_t field_);
}

Result<ir::Module, ir::Diagnostics> ir::sliceResult(ref<const Module> mod_, StringView function_, StringView field_) {
	const auto matches = [&](ref<const FunctionDecl> fn_) { return fn_.name == function_ && fn_.body.has_value(); };
	const auto found = FindIf(mod_.functions, matches);
	if (std::ranges::count_if(mod_.functions, matches) != 1) {
		return failure(Diagnostic::error(codes::asl("unknown-function"), "no single function '" + String { function_ } + "' with a body"));
	}

	const auto target = static_cast<u32>(found - mod_.functions.begin());

	const auto ret = found->ret;
	const auto where = spanIn(mod_, found->loc);
	if (ret.index >= mod_.types.size() || mod_.types[ret.index].kind != TypeKind::eStruct) {
		return failure(
			Diagnostic::error(codes::asl("type-mismatch"), "'" + String { function_ } + "' does not return a struct").at(where)
		);
	}

	const auto& type = mod_.types[ret.index];
	const auto field = std::ranges::find(type.fields, field_, &FieldDesc::name);
	if (field == type.fields.end()) {
		auto message = "'" + String { function_ } + "' returns '" + type.name + "', which has no member '" + String { field_ } + "'";
		return failure(Diagnostic::error(codes::asl("unknown-name"), ::hg::move(message)).at(where));
	}

	const auto fieldAt = static_cast<size_t>(field - type.fields.begin());

	const Vector<bool> dropped(mod_.bindings.size(), false);
	Slicer probe { mod_, dropped, true };
	for (auto f = 0uz; f < mod_.functions.size(); ++f) {
		probe.collect(static_cast<u32>(f));
	}
	probe.purity();

	auto cut = mod_;
	Vector<SourceLoc> ternaries {};
	Vector<SourceLoc> constructors {};
	for (const auto s : probe.bodies[target]) {
		if (mod_.stmts[s].kind != StmtKind::eReturn || mod_.stmts[s].lhs.index >= mod_.exprs.size()) {
			continue;
		}

		if (const auto& value = mod_.exprs[mod_.stmts[s].lhs.index]; value.kind == ExprKind::eTernary) {
			ternaries.emplace_back(value.loc);
		}
		if (cutReturn(cut, probe, s, fieldAt)) {
			constructors.emplace_back(mod_.exprs[mod_.stmts[s].lhs.index].loc);
		}
	}
	cut.functions[target].ret = field->type;

	Slicer slicer { cut, dropped, true };
	for (auto f = 0uz; f < cut.functions.size(); ++f) {
		slicer.collect(static_cast<u32>(f));
	}
	slicer.purity();
	Vector<bool> keep(cut.bindings.size(), false);
	const auto plan = slicer.reach(target, keep);

	auto warnings = mod_.warnings;
	const auto warn = [&](String message_, SourceLoc loc_) {
		warnings.emplace_back(Diagnostic::warning(codes::asl("whole-struct-result"), ::hg::move(message_)).at(spanIn(mod_, loc_)));
	};
	const auto prefix = "'" + String { function_ } + "' keeps all work ";
	for (const auto loc : ternaries) {
		warn(prefix + "behind the whole '" + type.name + "' that '?:' returns", loc);
	}
	for (const auto loc : constructors) {
		warn(prefix + "behind the whole '" + type.name + "' constructor, which cannot be cut to '" + String { field_ } + "'", loc);
	}

	Vector<u32> live {};
	for (const auto s : slicer.bodies[target]) {
		if (slicer.live[s]) {
			live.emplace_back(s);
		}
	}
	Vector<String> named {};
	std::ignore = anyCall(
		cut,
		live,
		[&](ref<const Expr> call_) {
			if (call_.kind != ExprKind::eCall || call_.type.index >= cut.types.size() || cut.types[call_.type.index].kind != TypeKind::eStruct ||
				cut.types[call_.type.index].name != type.name || std::ranges::contains(named, call_.name)) {
				return false;
			}

			const auto callee = slicer.function(call_);
			// a callee that calls nothing, like a constructor of defaults, has no work worth a warning
			if (callee == Slicer::unset || not cut.functions[callee].body.has_value() ||
				anyCall(cut, slicer.bodies[callee], [](ref<const Expr>) { return true; })) {
				named.emplace_back(call_.name);
				warn(prefix + "of '" + call_.name + "', which returns the whole '" + type.name + "'", call_.loc);
			}
			return false;
		}
	);

	auto result = compact(cut, plan).mod;
	result.warnings = ::hg::move(warnings);
	return result;
}

/**/

namespace {
	[[nodiscard]] Unexpected<ir::Diagnostics> failure(ir::Diagnostic diagnostic_) {
		ir::Diagnostics diagnostics {};
		diagnostics.emplace_back(::hg::move(diagnostic_));
		return Unexpected { ::hg::move(diagnostics) };
	}

	template <typename Pred_>
	[[nodiscard]] bool anyCall(ref<const ir::Module> mod_, std::span<const u32> stmts_, Pred_ pred_) {
		Vector<u32> work {};
		const auto push = [&](ir::ExprRef ref_) {
			if (ref_.index < mod_.exprs.size()) {
				work.emplace_back(ref_.index);
			}
		};
		for (const auto s : stmts_) {
			push(mod_.stmts[s].lhs);
			push(mod_.stmts[s].rhs);
		}
		while (not work.empty()) {
			const auto& e = mod_.exprs[work.back()];
			work.pop_back();
			if ((e.kind == ir::ExprKind::eCall || e.kind == ir::ExprKind::eBuiltin) && pred_(e)) {
				return true;
			}

			for (const auto op : e.operands) {
				push(op);
			}
		}
		return false;
	}

	[[nodiscard]] bool cutReturn(ref<ir::Module> out_, ref<const ir::Slicer> probe_, u32 at_, size_t field_) {
		const auto valueRef = out_.stmts[at_].lhs;
		const auto value = out_.exprs[valueRef.index];
		const auto& fields = out_.types[value.type.index].fields;
		const auto name = fields[field_].name;
		const auto type = fields[field_].type;

		const auto mayWrite = [&](ir::ExprRef ref_) {
			ir::SliceFacts facts {};
			probe_.gather(ref_, facts);
			return std::ranges::any_of(facts.calls, [&](u32 c_) { return c_ == ir::Slicer::unset || probe_.impure[c_]; });
		};

		/* a writing operand behind the kept one cannot move before it, and a converted operand needs the constructor */
		const auto direct = value.kind == ir::ExprKind::eConstruct && value.operands.size() == fields.size() &&
			ir::quotedType(out_.types, out_.exprs[value.operands[field_].index].type) == ir::quotedType(out_.types, type) &&
			std::ranges::none_of(value.operands | std::views::drop(field_ + 1uz), mayWrite);

		if (not direct) {
			out_.stmts[at_].lhs = ir::ExprRef { static_cast<u32>(out_.exprs.size()) };
			auto member = ir::Expr {};
			member.kind = ir::ExprKind::eField;
			member.name = name;
			member.type = type;
			member.operands.emplace_back(valueRef);
			member.loc = value.loc;
			out_.exprs.emplace_back(::hg::move(member));
			return value.kind == ir::ExprKind::eConstruct && anyCall(out_, std::span { &at_, 1uz }, [](ref<const ir::Expr>) { return true; });
		}

		auto block = ir::Stmt {};
		block.kind = ir::StmtKind::eBlock;
		block.loc = out_.stmts[at_].loc;
		for (auto i = 0uz; i < field_; ++i) {
			if (mayWrite(value.operands[i])) {
				auto call = ir::Stmt {};
				call.kind = ir::StmtKind::eExpr;
				call.lhs = value.operands[i];
				call.loc = block.loc;
				block.children.emplace_back(ir::StmtRef { static_cast<u32>(out_.stmts.size()) });
				out_.stmts.emplace_back(::hg::move(call));
			}
		}

		out_.stmts[at_].lhs = value.operands[field_];
		if (not block.children.empty()) {
			auto result = out_.stmts[at_];
			block.children.emplace_back(ir::StmtRef { static_cast<u32>(out_.stmts.size()) });
			out_.stmts.emplace_back(::hg::move(result));
			out_.stmts[at_] = ::hg::move(block);
		}
		return false;
	}
}
