#include "pch.h"

/**/

#include "IrSpan.hpp"
#include "IrSpirvText.hpp"
#include "IrWording.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Result<Module, Diagnostics> parse(StringView source_) {
			return parseModule("M", source_, EntryKind::eFragment, ModuleResolver { noIncludes });
		}

		[[nodiscard]] Module parseOk(StringView source_) {
			auto res = parse(source_);
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : Module {};
		}

		[[nodiscard]] String firstMessage(StringView source_) {
			auto res = parse(source_);
			EXPECT_FALSE(res.has_value());
			if (not res.has_value() && not res.error().empty()) {
				AccelLang::expectWording(res.error().front());
			}
			return res.has_value() || res.error().empty() ? String {} : res.error().front().message();
		}

		/* "" when the module checks; compute entry so workgroup variables are allowed */
		[[nodiscard]] String messageOf(StringView source_) {
			auto res = parseModule("M", source_, EntryKind::eCompute, ModuleResolver { noIncludes });
			if (not res.has_value() && not res.error().empty()) {
				AccelLang::expectWording(res.error().front());
			}
			return res.has_value() || res.error().empty() ? String {} : res.error().front().message();
		}

		[[nodiscard]] Diagnostic firstDiagnostic(StringView source_) {
			auto res = parse(source_);
			EXPECT_FALSE(res.has_value());
			return res.has_value() || res.error().empty() ? Diagnostic {} : res.error().front();
		}

		[[nodiscard]] String emitGlsl(ref<Module> mod_) {
			return spirvTextOf(mod_);
		}

		[[nodiscard]] String typeNameOfLocal(ref<const Module> mod_, StringView name_) {
			for (const auto& stmt : mod_.stmts) {
				if (stmt.kind == StmtKind::eDeclareLocal && stmt.name == name_) {
					return describeType(mod_.types, stmt.type);
				}
			}
			ADD_FAILURE() << "no local " << name_;
			return {};
		}
	}

	TEST(TypecheckTest, NonConstantInitializerIsDiagnostic) {
		EXPECT_FALSE(parse("@input (mode = forward, id = \"x\") f32 x;\nconst C: f32 = x;\nfn main() {}\n").has_value());
		EXPECT_FALSE(parse("@spec (id = \"s\") const S: f32vec3 = f32vec3(1.0);\nfn main() {}\n").has_value());
		EXPECT_FALSE(parse("const K: f32vec3[36] = f32vec3[36](f32vec3(1.0), f32vec3(2.0));\nfn main() {}\n").has_value());
		EXPECT_TRUE(parse("const C: f32 = 1.0;\nfn main() {}\n").has_value());
	}

	TEST(TypecheckTest, InfersLetFromInitializer) {
		const auto mod = parseOk("fn main() {\n\tlet v = f32vec4(1.0);\n\tlet s = v.xy;\n}\n");
		EXPECT_EQ(typeNameOfLocal(mod, "v"), "f32vec4");
		EXPECT_EQ(typeNameOfLocal(mod, "s"), "f32vec2");
	}

	TEST(TypecheckTest, ResolvesOverloadByArgumentType) {
		const auto mod = parseOk(
			"fn saturate(x: f32) -> f32 { return x; }\n"
			"fn saturate(x: f32vec3) -> f32vec3 { return x; }\n"
			"fn main() {\n\tlet v = f32vec3(1.0);\n\tlet r = saturate(v);\n}\n"
		);
		auto second = ~0u;
		for (auto i = 0uz; i < mod.functions.size(); ++i) {
			if (mod.functions[i].name == "saturate" && signatureOf(mod, mod.functions[i]) == "saturate(f32vec3)") {
				second = static_cast<u32>(i);
			}
		}
		ASSERT_NE(second, ~0u);
		auto found = false;
		for (const auto& expr : mod.exprs) {
			if (expr.kind == ExprKind::eCall) {
				found = true;
				EXPECT_EQ(expr.function.index, second);
			}
		}
		EXPECT_TRUE(found);
		EXPECT_EQ(typeNameOfLocal(mod, "r"), "f32vec3");
	}

	TEST(TypecheckTest, NoOverloadListsCandidates) {
		const auto res = parse(
			"fn saturate(x: f32) -> f32 { return x; }\n"
			"fn saturate(x: f32vec3) -> f32vec3 { return x; }\n"
			"fn main() {\n\tlet i: s32 = 1;\n\tlet r = saturate(i);\n}\n"
		);
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		AccelLang::expectWording(res.error().front());
		EXPECT_EQ(res.error().front().message(), "no overload of 'saturate' takes ('s32')");
		ASSERT_EQ(res.error().front().notes().size(), 1uz);
		EXPECT_EQ(res.error().front().notes().front(), "candidates are 'saturate(f32)', 'saturate(f32vec3)'");
	}

	TEST(TypecheckTest, LiteralAdaptsToFloatContext) {
		auto mod = parseOk(
			"fn F(x: f32) -> f32 {\n\tif (x > 0) {\n\t\treturn x;\n\t}\n\treturn 0.5;\n}\nfn main() {\n\tfrag_depth = F(1.0);\n}\n"
		);
		const auto text = spirvTextOf(mod);
		EXPECT_TRUE(text.contains("OpFOrdGreaterThan")) << text;
		EXPECT_FALSE(text.contains("OpSGreaterThan")) << text;
	}

	TEST(TypecheckTest, IntegerLiteralsPickIntegerBuiltinOverload) {
		const auto mod = parseOk("fn main() {\n\tlet r = max(1, 2);\n\tlet f = max(1.0, 2.0);\n}\n");
		EXPECT_EQ(typeNameOfLocal(mod, "r"), "s32");
		EXPECT_EQ(typeNameOfLocal(mod, "f"), "f32");
	}

	TEST(TypecheckTest, MixedIntFloatIsDiagnostic) {
		const auto message = firstMessage("fn F(a: s32, b: f32) -> f32 {\n\treturn a * b;\n}\n");
		EXPECT_TRUE(message.contains("operands of '*' have types 's32' and 'f32'")) << message;
	}

	TEST(TypecheckTest, MatrixVectorProductType) {
		const auto mod = parseOk("fn F(m: f32mat4, v: f32vec4) -> f32vec4 {\n\tlet r = m * v;\n\treturn r;\n}\n");
		EXPECT_EQ(typeNameOfLocal(mod, "r"), "f32vec4");
	}

	TEST(TypecheckTest, UnknownSwizzleComponent) {
		const auto message = firstMessage("fn F(v: f32vec2) -> f32 {\n\treturn v.xyz;\n}\n");
		EXPECT_TRUE(message.contains("unknown field 'xyz' of 'f32vec2'")) << message;
	}

	TEST(TypecheckTest, DiagnosticsCarryTheNodeLocation) {
		auto res = parse("fn F(v: f32vec2) -> f32 {\n\treturn v.xyz;\n}\n");
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		EXPECT_EQ(spanOf(res.error().front()).line, 2u);
		EXPECT_GT(spanOf(res.error().front()).column, 0u);
	}

	TEST(TypecheckTest, ParserReportsUnknownNameBeforeTypecheck) {
		EXPECT_TRUE(firstMessage("fn F() -> f32 {\n\treturn missing;\n}\n").contains("missing"));
	}

	namespace {
		constexpr auto sliceSource =
			"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
			"fn f(x: f32) -> f32 { return x; }\n"
			"fn f(x: f32vec3) -> f32vec3 { return x; }\n"
			"fn main() {\n\tdepth = f(f32vec3(1.0)).x;\n}\n";

		constexpr auto overloads =
			"fn f(x: f32) -> f32 { return x; }\n"
			"fn f(x: f32vec3) -> f32vec3 { return x; }\n"
			"fn main() {\n\tfrag_depth = f(f32vec3(1.0)).x;\n}\n";

		[[nodiscard]] Vector<String> signaturesOf(ref<const Module> mod_, ref<const Vector<u32>> indices_) {
			Vector<String> out {};
			for (const auto i : indices_) {
				out.emplace_back(signatureOf(mod_, mod_.functions[i]));
			}
			return out;
		}

		[[nodiscard]] u32 indexOf(ref<const Module> mod_, StringView signature_) {
			for (auto i = 0uz; i < mod_.functions.size(); ++i) {
				if (signatureOf(mod_, mod_.functions[i]) == signature_) {
					return static_cast<u32>(i);
				}
			}
			ADD_FAILURE() << "no function " << signature_;
			return ~0u;
		}
	}

	TEST(TypecheckTest, ReachabilityFollowsTheChosenOverload) {
		const auto mod = parseOk(overloads);
		const std::array<u32, 1> roots { indexOf(mod, "main()") };
		const auto reached = reachableFunctions(mod, roots);
		auto names = signaturesOf(mod, reached);
		std::ranges::sort(names);
		EXPECT_EQ(names, (Vector<String> { "f(f32vec3)", "main()" }));
	}

	TEST(TypecheckTest, CompactKeepsTheCalledOverloadAndNeverSubstitutes) {
		auto mod = parseOk(overloads);
		const auto main = indexOf(mod, "main()");
		const auto vec = indexOf(mod, "f(f32vec3)");
		const auto scalar = indexOf(mod, "f(f32)");

		CompactPlan plan {};
		plan.stmtAlias.resize(mod.stmts.size());
		for (auto i = 0uz; i < plan.stmtAlias.size(); ++i) {
			plan.stmtAlias[i] = static_cast<u32>(i);
		}
		plan.functions = vec < main ? Vector<u32> { vec, main } : Vector<u32> { main, vec };
		const auto kept = compact(mod, plan);
		EXPECT_TRUE(kept.unresolvedCalls.empty());
		auto names = Vector<String> {};
		for (const auto& fn : kept.mod.functions) {
			names.emplace_back(signatureOf(kept.mod, fn));
		}
		std::ranges::sort(names);
		EXPECT_EQ(names, (Vector<String> { "f(f32vec3)", "main()" }));

		// the called overload is dropped: the call stays unresolved by signature, it must not bind the other overload
		plan.functions = scalar < main ? Vector<u32> { scalar, main } : Vector<u32> { main, scalar };
		const auto dropped = compact(mod, plan);
		EXPECT_EQ(dropped.unresolvedCalls, (Vector<String> { "f(f32vec3)" }));
	}

	namespace {
		[[nodiscard]] u32 assignsAfterSlice(StringView source_) {
			const auto mod = parseOk(source_);
			const auto resolved = resolveToggles(mod, ToggleSet {});
			EXPECT_TRUE(resolved.has_value());
			const std::array<String, 1> outputs { String { "depth" } };
			const auto sliced = slice(*resolved, std::span<const String> { outputs });
			return static_cast<u32>(std::ranges::count(sliced.stmts, StmtKind::eAssign, &Stmt::kind));
		}
	}

	TEST(TypecheckTest, SliceKeepsWritesThroughMutParam) {
		EXPECT_EQ(
			assignsAfterSlice(
				"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
				"fn F(a: &mut f32, b: f32, c: f32) { a = b + c; }\n"
				"fn main() {\n\tlet t = 0.0;\n\tF(t, 1.0, 2.0);\n\tdepth = t;\n}\n"
			),
			2u
		);
	}

	TEST(TypecheckTest, SliceKeepsWritesThroughMutAlias) {
		EXPECT_EQ(
			assignsAfterSlice(
				"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
				"fn main() {\n\tlet a = 0.0;\n\tlet l = &mut a;\n\tl = 1.0;\n\tdepth = a;\n}\n"
			),
			2u
		);
	}

	TEST(TypecheckTest, SliceKeepsTheCalledOverloadOnly) {
		const auto mod = parseOk(sliceSource);
		const auto resolved = resolveToggles(mod, ToggleSet {});
		ASSERT_TRUE(resolved.has_value());
		const std::array<String, 1> outputs { String { "depth" } };
		const auto sliced = slice(*resolved, std::span<const String> { outputs });
		Vector<String> names {};
		for (const auto& fn : sliced.functions) {
			names.emplace_back(signatureOf(sliced, fn));
		}
		std::ranges::sort(names);
		EXPECT_EQ(names, (Vector<String> { "f(f32vec3)", "main()" }));
	}

	namespace {
		[[nodiscard]] TypeRef addType(ref<Module> m_, TypeDesc d_) {
			m_.types.emplace_back(std::move(d_));
			return TypeRef { static_cast<u32>(m_.types.size() - 1uz) };
		}

		[[nodiscard]] ExprRef addExpr(ref<Module> m_, Expr e_) {
			m_.exprs.emplace_back(std::move(e_));
			return ExprRef { static_cast<u32>(m_.exprs.size() - 1uz) };
		}

		[[nodiscard]] StmtRef addStmt(ref<Module> m_, Stmt s_) {
			m_.stmts.emplace_back(std::move(s_));
			return StmtRef { static_cast<u32>(m_.stmts.size() - 1uz) };
		}

		[[nodiscard]] FunctionDecl bodied(
			ref<Module> m_,
			String name_,
			Vector<ParamDecl> params_,
			TypeRef ret_,
			StmtKind kind_,
			ExprRef value_
		) {
			const auto inner = addStmt(m_, Stmt { .kind = kind_, .lhs = value_ });
			const auto root = addStmt(m_, Stmt { .kind = StmtKind::eBlock, .children = { inner } });
			return FunctionDecl { .name = std::move(name_), .params = std::move(params_), .ret = ret_, .body = BodyRef { root } };
		}
	}

	TEST(TypecheckTest, UnresolvedNameRefIsReported) {
		Module mod {};
		const auto name = addExpr(mod, Expr { .kind = ExprKind::eNameRef, .name = "missing" });
		mod.functions.emplace_back(bodied(mod, "main", {}, {}, StmtKind::eExpr, name));

		const auto diagnostics = typecheck(mod);
		ASSERT_FALSE(diagnostics.empty());
		EXPECT_EQ(diagnostics.front().message(), "unknown name 'missing'");
	}

	TEST(TypecheckTest, IntegerMatrixIsNotNumeric) {
		Module mod {};
		const auto mat = addType(mod, TypeDesc { .kind = TypeKind::eMatrix, .scalar = ScalarKind::eInt, .n = 2uL, .m = 2uL });
		const auto x = addExpr(mod, Expr { .kind = ExprKind::eNameRef, .name = "x", .local = true });
		const auto neg = addExpr(mod, Expr { .kind = ExprKind::eUnary, .op = Op::eNeg, .operands = { x } });
		mod.functions.emplace_back(bodied(mod, "f", { ParamDecl { .name = "x", .type = mat } }, mat, StmtKind::eReturn, neg));

		const auto diagnostics = typecheck(mod);
		ASSERT_FALSE(diagnostics.empty());
		EXPECT_EQ(diagnostics.front().message(), "operand of '-' has type 's32mat2'");
		AccelLang::expectWording(diagnostics.front());
	}

	TEST(TypecheckTest, SameNamedStructsWithDifferentFieldsAreDistinct) {
		Module mod {};
		const auto f32t = addType(mod, TypeDesc { .kind = TypeKind::eScalar, .scalar = ScalarKind::eFloat });
		const auto i32t = addType(mod, TypeDesc { .kind = TypeKind::eScalar, .scalar = ScalarKind::eInt });
		const auto s1 = addType(mod, TypeDesc { .kind = TypeKind::eStruct, .name = "S", .fields = { FieldDesc { "a", f32t } } });
		const auto s2 = addType(mod, TypeDesc { .kind = TypeKind::eStruct, .name = "S", .fields = { FieldDesc { "a", i32t } } });

		const auto noop = addStmt(mod, Stmt { .kind = StmtKind::eBlock });
		mod.functions.emplace_back(
			FunctionDecl { .name = "F", .params = { ParamDecl { .name = "x", .type = s1 } }, .body = BodyRef { noop } }
		);
		mod.functions.emplace_back(
			FunctionDecl { .name = "F", .params = { ParamDecl { .name = "x", .type = s2 } }, .body = BodyRef { noop } }
		);

		const auto y = addExpr(mod, Expr { .kind = ExprKind::eNameRef, .name = "y", .local = true });
		const auto call = addExpr(mod, Expr { .kind = ExprKind::eCall, .name = "F", .operands = { y } });
		mod.functions.emplace_back(bodied(mod, "g", { ParamDecl { .name = "y", .type = s2 } }, {}, StmtKind::eExpr, call));

		EXPECT_TRUE(typecheck(mod).empty());
		EXPECT_EQ(mod.exprs[call.index].function.index, 1uL);
	}

	TEST(MutabilityTest, LetIsMutable) {
		parseOk("fn main() {\n\tlet v = 1.0;\n\tv = 2.0;\n}\n");
	}

	TEST(MutabilityTest, ConstIsImmutable) {
		EXPECT_TRUE(firstMessage("fn main() {\n\tconst k = 1.0;\n\tk = 2.0;\n}\n").contains("cannot assign to constant 'k'"));
	}

	TEST(MutabilityTest, ConstNeedsInitializer) {
		EXPECT_TRUE(firstMessage("fn main() {\n\tconst k: f32;\n}\n").contains("a 'const' local needs an initializer"));
	}

	TEST(MutabilityTest, ConstWithRuntimeInitializerIsValid) {
		const auto mod = parseOk(
			"@input (mode = forward, id = \"v\") f32vec3 v;\n"
			"fn normalize(x: f32vec3) -> f32vec3 { return x; }\n"
			"fn main() {\n\tconst n = normalize(v);\n}\n"
		);
		auto module2 = mod;
		const auto text = emitGlsl(module2);
		EXPECT_TRUE(text.contains("OpFunctionCall")) << text;
	}

	TEST(MutabilityTest, TypedLocalIsMutable) {
		parseOk("fn main() {\n\tf32 x = 1.0;\n\tx = 2.0;\n}\n");
	}

	TEST(MutabilityTest, ConstMutAliasIsDiagnostic) {
		EXPECT_TRUE(
			firstMessage("fn main() {\n\tlet a = 1.0;\n\tconst l = &mut a;\n}\n").contains("cannot take '&mut' into a 'const' alias")
		);
	}

	TEST(MutabilityTest, ValueParamIsImmutable) {
		const auto diagnostic = firstDiagnostic("fn f(x: f32) { x = 1.0; }\nfn main() {}\n");
		EXPECT_EQ(diagnostic.message(), "cannot assign to constant 'x'");
		EXPECT_EQ(spanOf(diagnostic).line, 1uL);
	}

	TEST(MutabilityTest, RefParamIsImmutable) {
		EXPECT_TRUE(firstMessage("fn f(x: &f32) { x = 1.0; }\nfn main() {}\n").contains("cannot assign through immutable reference 'x'"));
	}

	TEST(MutabilityTest, RefMutParamIsAssignable) {
		parseOk("fn f(x: &mut f32) { x = 1.0; }\nfn main() {}\n");
	}

	TEST(MutabilityTest, InputBindingIsReadOnly) {
		const auto head = String { "@input (mode = bind, id = \"camera\", class = storage) block camera { f32 x; };\n" };
		const auto diagnostic = firstDiagnostic(head + "fn main() {\n\tcamera.x = 1.0;\n}\n");
		EXPECT_EQ(diagnostic.message(), "cannot assign to read-only binding 'camera'");
		EXPECT_EQ(spanOf(diagnostic).line, 3uL);
		EXPECT_TRUE(
			firstMessage(head + "fn main() {\n\tlet r = &mut camera.x;\n}\n").contains("cannot borrow read-only binding 'camera' as mutable"
			)
		);
	}

	TEST(MutabilityTest, StorageReadWriteIsAssignable) {
		parseOk(
			"@input (mode = bind, id = \"camera\", class = storage, access = read_write) block camera { f32 x; };\nfn main() {\n\tcamera.x = 1.0;\n}\n"
		);
	}

	TEST(MutabilityTest, BorrowOfValueHasItsCode) {
		const auto res = parse("fn main() {\n\tlet r = &1.0;\n}\n");
		ASSERT_FALSE(res.has_value());
		ASSERT_FALSE(res.error().empty());
		EXPECT_EQ(res.error().front().code()->key, "not-borrowable");
	}

	TEST(MutabilityTest, AliasThroughMutRefIsDiagnostic) {
		EXPECT_EQ(
			firstMessage("fn F(x: &mut f32, y: &f32) {}\nfn main() {\n\tlet a = 1.0;\n\tlet l = &mut a;\n\tF(a, l);\n}\n"),
			"'&mut' argument 'a' overlaps argument 'a' of call to 'F'"
		);
	}

	TEST(MutabilityTest, ArgumentOverlapsLiveFieldBorrow) {
		EXPECT_EQ(
			messageOf("fn F(x: &mut f32, y: f32) {}\nfn main() {\n\tlet s = f32vec2(1.0);\n\tlet a = &mut s.x;\n\tF(s.x, 1.0);\n}\n"),
			"'&mut' argument 's.x' overlaps live borrow 's.x' of call to 'F'"
		);
	}

	TEST(MutabilityTest, AliasThroughReadRefIsDiagnostic) {
		EXPECT_EQ(
			firstMessage("fn F(x: &mut f32, y: &f32) {}\nfn main() {\n\tlet a = 1.0;\n\tlet r = &a;\n\tF(a, r);\n}\n"),
			"'&mut' argument 'a' overlaps argument 'a' of call to 'F'"
		);
	}

	TEST(MutabilityTest, FieldsOfOneRootAreDisjoint) {
		EXPECT_EQ(
			messageOf("fn F(x: &mut f32, y: &f32) {}\nfn main() {\n\tlet a = f32vec2(1.0);\n\tF(a.x, a.y);\n}\n"),
			""
		);
	}

	TEST(TypecheckTest, SwapDisjointConstantIndices) {
		EXPECT_EQ(
			messageOf(
				"fn swap(a: &mut u32, b: &mut u32) {\n\tlet t = a;\n\ta = b;\n\tb = t;\n}\n"
				"workgroup arr: u32[8];\nfn main() {\n\tswap(arr[0u], arr[1u]);\n}\n"
			),
			""
		);
	}

	TEST(TypecheckTest, RefMutWithDisjointFieldRead) {
		EXPECT_EQ(
			messageOf(
				"@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { f32 a; f32 b; };\n"
				"fn F(a: &mut f32, b: f32) {}\nfn main() {\n\tF(buf.a, buf.b);\n}\n"
			),
			""
		);
	}

	TEST(TypecheckTest, RefMutWithRuntimeIndicesRejected) {
		EXPECT_TRUE(
			messageOf(
				"fn F(a: &mut u32, b: u32) {}\nworkgroup arr: u32[8];\nfn main() {\n\tlet i: u32 = 0u;\n\tlet j: u32 = 1u;\n\tF(arr[i], arr[j]);\n}\n"
			).contains("'&mut' argument 'arr[i]' overlaps argument 'arr[j]' of call to 'F'")
		);
	}

	namespace {
		constexpr auto regionFn = "fn F(a: &mut u32[], b: &mut u32[]) {}\nworkgroup t: u32[16];\n";
	}

	TEST(TypecheckTest, OctalIndexIsSamePlace) {
		const auto message = messageOf(
			"fn swap(a: &mut u32, b: &mut u32) {\n\tlet t = a;\n\ta = b;\n\tb = t;\n}\n"
			"workgroup a: u32[16];\nfn main() {\n\tswap(a[010u], a[8u]);\n}\n"
		);
		EXPECT_TRUE(message.contains("overlaps argument")) << message;
	}

	TEST(TypecheckTest, OctalRangeBoundOverlaps) {
		const auto message = messageOf(String { regionFn } + "fn main() {\n\tF(t[0u .. 9u], t[010u .. 16u]);\n}\n");
		EXPECT_TRUE(message.contains("overlaps argument")) << message;
	}

	TEST(TypecheckTest, SharedConstBoundIsAccepted) {
		EXPECT_EQ(messageOf(String { regionFn } + "fn main() {\n\tconst n: u32 = 4u;\n\tF(t[0u .. n], t[n .. 16u]);\n}\n"), "");
	}

	TEST(TypecheckTest, SharedLetBoundIsRejected) {
		const auto message = messageOf(String { regionFn } + "fn main() {\n\tlet n: u32 = 4u;\n\tF(t[0u .. n], t[n .. 16u]);\n}\n");
		EXPECT_TRUE(message.contains("overlaps argument")) << message;
	}

	TEST(TypecheckTest, SharedByValueParameterBoundIsAccepted) {
		EXPECT_EQ(messageOf(String { regionFn } + "fn G(n: u32) {\n\tF(t[0u .. n], t[n .. 16u]);\n}\nfn main() {}\n"), "");
	}

	TEST(TypecheckTest, ShadowedBoundDoesNotAbut) {
		const auto message = messageOf(
			String { regionFn } +
			"fn main() {\n\tconst n: u32 = 4u;\n\tconst m: u32 = 8u;\n\tlet l = &mut t[n .. m];\n\t{\n\t\tconst n: u32 = 10u;\n\t\tF(l, t[0u .. n]);\n\t}\n}\n"
		);
		EXPECT_TRUE(message.contains("overlaps argument")) << message;
	}

	TEST(MutabilityTest, StorageOutputDefaultsToWritable) {
		auto out = parseOk("@output (mode = bind, id = \"buf\", class = storage) block buf { f32 x; };\nfn main() {\n\tbuf.x = 1.0;\n}\n");
		const auto text = emitGlsl(out);
		EXPECT_TRUE(text.contains("StorageBuffer")) << text;
		EXPECT_FALSE(text.contains("NonWritable")) << text;

		auto in = parseOk("@input (mode = bind, id = \"buf\", class = storage) block buf { f32 x; };\nfn main() {\n\tlet v = buf.x;\n}\n");
		EXPECT_TRUE(emitGlsl(in).contains("NonWritable"));
	}

	TEST(MutabilityTest, OverloadsDifferingOnlyInReferenceKindAreDiagnostic) {
		const auto diagnostic = firstDiagnostic("fn f(x: f32) {}\nfn f(x: &mut f32) {}\nfn main() {}\n");
		EXPECT_EQ(diagnostic.message(), "overloads of 'f' differ only in reference kind");
		EXPECT_EQ(spanOf(diagnostic).line, 2uL);
	}

	TEST(MutabilityTest, AliasingMutArgumentsIsDiagnostic) {
		EXPECT_TRUE(
			firstMessage("fn F(x: &mut f32, y: &f32) {}\nfn main() {\n\tlet a = 1.0;\n\tF(a, a);\n}\n")
			.contains("'&mut' argument 'a' overlaps argument 'a' of call to 'F'")
		);
	}

	TEST(TypecheckTest, ConstantTrueLoopIsDiagnostic) {
		const auto d8 = "loop condition is always true";
		EXPECT_TRUE(firstMessage("fn F(x: bool) {\n\twhile (true) { if (x) { break; } }\n}\n").contains(d8));
		EXPECT_TRUE(firstMessage("fn F(x: bool) {\n\tfor (;;) { if (x) { break; } }\n}\n").contains(d8));
		(void)parseOk("fn F(lod: f32) {\n\twhile (lod < 14.0) { break; }\n}\n");
	}

	TEST(TypecheckTest, BreakOutsideLoopIsDiagnostic) {
		EXPECT_TRUE(firstMessage("fn F() {\n\tbreak;\n}\n").contains("'break' outside a loop"));
	}

	TEST(TypecheckTest, WhileBodyIsChecked) {
		EXPECT_TRUE(
			firstMessage("fn F(x: bool) {\n\tconst k = 1.0;\n\twhile (x) { k = 2.0; }\n}\n").contains("cannot assign to constant 'k'")
		);
	}

	TEST(TypecheckTest, DiscardInVertexIsDiagnostic) {
		auto res = parseModule("M", "fn main() {\n\tdiscard;\n}\n", EntryKind::eVertex, ModuleResolver { noIncludes });
		ASSERT_FALSE(res.has_value());
		AccelLang::expectWording(res.error().front());
		EXPECT_TRUE(res.error().front().message().contains("'discard' is only valid in fragment stages"));
		(void)parseOk("fn main() {\n\tdiscard;\n}\n");
	}

	TEST(TypecheckTest, FloatModuloIsDiagnostic) {
		auto res = parse("fn F(a: f32) -> f32 {\n\treturn a % 2.0;\n}\n");
		ASSERT_FALSE(res.has_value());
		EXPECT_TRUE(
			res.error().front().message().contains("operator '%' needs integer operands, got 'f32'")
		) << res.error().front().message();
		AccelLang::expectWording(res.error().front());
		EXPECT_EQ(spanOf(res.error().front()).line, 2u);

		auto compound = parse("fn F(a: f32) -> f32 {\n\tlet b = a;\n\tb %= 2.0;\n\treturn b;\n}\n");
		ASSERT_FALSE(compound.has_value());
		EXPECT_TRUE(compound.error().front().message().contains("operator '%' needs integer operands, got 'f32'"));
		AccelLang::expectWording(compound.error().front());
		EXPECT_EQ(spanOf(compound.error().front()).line, 3u);

		(void)parseOk("fn F(a: u32) -> u32 {\n\tlet b = a;\n\tb %= 3u;\n\treturn b % 2u;\n}\n");
	}

	TEST(TypecheckTest, ConstArrayConstructorMatchesItsType) {
		const auto mod = parseOk(
			"const T: f32vec3[2] = f32vec3[2](f32vec3(1.0), f32vec3(0.0, 1.0, 0.0));\nfn F(i: u32) -> f32vec3 {\n\treturn T[i];\n}\n"
		);
		ASSERT_EQ(mod.constants.size(), 1uz);
	}

	TEST(TypecheckTest, ArrayConstructorCountMismatchIsDiagnostic) {
		const auto message = firstMessage("const T: f32vec3[3] = f32vec3[3](f32vec3(1.0), f32vec3(2.0));\n");
		EXPECT_TRUE(message.contains("array of 3 elements constructed from 2 values")) << message;
	}

	TEST(TypecheckTest, ArrayConstructorElementTypeMismatchIsDiagnostic) {
		const auto message = firstMessage("const T: f32vec3[2] = f32vec3[2](f32vec3(1.0), f32vec2(2.0));\n");
		EXPECT_TRUE(message.contains("array element 1 is 'f32vec2', expected 'f32vec3'")) << message;
	}

	namespace {
		/* the message for a stage that builds `value_`, "" when it checks */
		[[nodiscard]] String structMessage(StringView value_) {
			return messageOf(
				"struct S { f32vec3 color; f32 rough; }\nstruct Outer { S inner; f32 scale; }\nfn main() {\n\tlet s = " +
				String(value_) + ";\n}\n"
			);
		}
	}

	TEST(TypecheckTest, StructConstructorMatchesItsMembers) {
		EXPECT_EQ(structMessage("S(f32vec3(1.0), 0.5)"), "");
		// an integer literal adapts to the member, as in an array constructor
		EXPECT_EQ(structMessage("S(f32vec3(1.0), 1)"), "");
		EXPECT_EQ(structMessage("Outer(S(f32vec3(1.0), 0.5), 2.0)"), "");
	}

	TEST(TypecheckTest, StructConstructorCountMismatchIsDiagnostic) {
		EXPECT_EQ(structMessage("S(f32vec3(1.0))"), "struct 'S' of 2 members constructed from 1 values");
		EXPECT_EQ(structMessage("S(f32vec3(1.0), 0.5, 0.5)"), "struct 'S' of 2 members constructed from 3 values");
		EXPECT_EQ(structMessage("S()"), "struct 'S' of 2 members constructed from 0 values");
		EXPECT_EQ(structMessage("S(S(f32vec3(1.0), 0.5))"), "struct 'S' of 2 members constructed from 1 values");
	}

	TEST(TypecheckTest, StructConstructorMemberTypeMismatchIsDiagnostic) {
		EXPECT_EQ(structMessage("S(f32vec3(1.0), true)"), "member 'rough' of 'S' is 'bool', expected 'f32'");
		EXPECT_EQ(structMessage("S(0.5, 0.5)"), "member 'color' of 'S' is 'f32', expected 'f32vec3'");
	}

	TEST(TypecheckTest, StructConstructorDoesNotRepeatAnArgumentError) {
		const auto res = parseModule(
			"M",
			"struct S { f32 rough; }\nfn main() {\n\tlet s = S(missing);\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_FALSE(res.has_value());
		EXPECT_EQ(res.error().size(), 1uz);
	}

	TEST(TypecheckTest, NestedStructConstructorIsChecked) {
		EXPECT_EQ(structMessage("Outer(S(f32vec3(1.0), true), 2.0)"), "member 'rough' of 'S' is 'bool', expected 'f32'");
		EXPECT_EQ(structMessage("Outer(f32vec3(1.0), 2.0)"), "member 'inner' of 'Outer' is 'f32vec3', expected 'S'");
	}

	TEST(TypecheckTest, TernaryBranchTypesMustMatch) {
		(void)parseOk("fn F(a: f32) -> f32vec3 {\n\treturn a > 0.5 ? f32vec3(0.0, 0.0, 1.0) : f32vec3(1.0, 0.0, 0.0);\n}\n");
		const auto message = firstMessage("fn F(a: f32) -> f32vec3 {\n\treturn a > 0.5 ? f32vec3(1.0) : f32vec2(1.0);\n}\n");
		EXPECT_TRUE(message.contains("branches of '?:' have types")) << message;
	}

	namespace {
		constexpr auto arrayTextures = "@input (mode = bind, id = \"textures\", class = texture) texture2d[4] textures;\n";
		constexpr auto singleTexture = "@input (mode = bind, id = \"tex\", class = texture) texture2d tex;\n";

		/* key of the first error, "" when the module checks */
		[[nodiscard]] String keyOf(const StringView source_, const EntryKind entry_ = EntryKind::eFragment) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			return res.has_value() || res.error().empty() ? String {} : String { res.error().front().code()->key };
		}
	}

	TEST(TypecheckTest, OpaqueValueEscapes) {
		const String head { singleTexture };
		EXPECT_EQ(keyOf(head + "fn main() {\n\tlet t = tex;\n}\n"), "opaque-value-escape");
		EXPECT_EQ(keyOf(head + "fn f() -> texture2d {\n\treturn tex;\n}\nfn main() {}\n"), "opaque-value-escape");
		EXPECT_EQ(keyOf(head + "fn g(t: texture2d) {}\nfn main() {\n\tg(tex);\n}\n"), "opaque-value-escape");
		EXPECT_EQ(keyOf(head + "fn main() {\n\tlet t = &tex;\n}\n"), "opaque-value-escape");
	}

	TEST(TypecheckTest, InvalidDescriptorArrayCases) {
		const String forward { "@input (mode = forward, id = \"t\") texture2d[4] t;\nfn main() {}\n" };
		const String workgroup { "workgroup t: texture2d[4];\nfn main() {}\n" };
		const String member { "@input (mode = bind, id = \"u\", class = uniform) block u { texture2d[2] t; };\nfn main() {}\n" };
		const String push { "@input (mode = bind, id = \"p\", class = push) block p { texture2d[2] t; };\nfn main() {}\n" };
		const String local { "fn main() {\n\tlet a: texture2d[2];\n}\n" };
		const String param { "fn f(t: texture2d[4]) {}\nfn main() {}\n" };
		const String nested { "@input (mode = bind, id = \"t\", class = texture) texture2d[2][2] t;\nfn main() {}\n" };
		EXPECT_EQ(keyOf(workgroup, EntryKind::eCompute), "invalid-descriptor-array");
		for (const auto& source : { forward, member, push, local, param, nested }) {
			EXPECT_EQ(keyOf(source), "invalid-descriptor-array") << source;
		}
		EXPECT_EQ(keyOf(String { arrayTextures } + "fn main() {}\n"), "");
	}

	TEST(TypecheckTest, MisplacedNonuniformCases) {
		const String head { arrayTextures };
		const String buffer { "@input (mode = bind, id = \"buf\", class = storage) block buf { u32[4] data; };\n" };
		EXPECT_EQ(keyOf(buffer + "fn main() {\n\tlet i = 1u;\n\tlet x = buf.data[nonuniform(i)];\n}\n"), "misplaced-nonuniform");
		EXPECT_EQ(keyOf("fn main() {\n\tlet i = 1u;\n\tlet a = u32[4](0u, 0u, 0u, 0u);\n\tlet x = a[nonuniform(i)];\n}\n"), "misplaced-nonuniform");
		EXPECT_EQ(keyOf("fn main() {\n\tlet i = 1u;\n\tlet v = f32vec4(1.0);\n\tlet x = v[nonuniform(i)];\n}\n"), "misplaced-nonuniform");
		EXPECT_EQ(keyOf("fn main() {\n\tlet i = 1u;\n\tlet x = nonuniform(i);\n}\n"), "misplaced-nonuniform");
		auto res = parseModule(
			"M",
			head + "fn main() {\n\tlet i = 1u;\n\tlet t = textures[nonuniform(nonuniform(i))];\n}\n",
			EntryKind::eFragment,
			ModuleResolver { noIncludes }
		);
		ASSERT_FALSE(res.has_value());
		EXPECT_EQ(std::ranges::count_if(res.error(), [](const auto& d_) { return d_.code()->key == StringView { "misplaced-nonuniform" }; }), 1);
	}

	TEST(TypecheckTest, DescriptorArrayElementEscapes) {
		const String head { arrayTextures };
		EXPECT_EQ(keyOf(head + "fn main() {\n\tlet t = textures[0u];\n}\n"), "opaque-value-escape");
		EXPECT_EQ(keyOf(head + "fn f() -> texture2d {\n\treturn textures[0u];\n}\nfn main() {}\n"), "opaque-value-escape");
		EXPECT_EQ(keyOf(head + "fn g(t: texture2d) {}\nfn main() {\n\tg(textures[0u]);\n}\n"), "opaque-value-escape");
		EXPECT_EQ(keyOf(head + "fn main() {\n\tlet t = &textures[0u];\n}\n"), "opaque-value-escape");
	}

	TEST(TypecheckTest, DescriptorArrayIsNotBorrowable) {
		const String head { arrayTextures };
		EXPECT_EQ(keyOf(head + "fn main() {\n\tlet t = &textures;\n}\n"), "not-borrowable");
		EXPECT_EQ(keyOf(head + "fn main() {\n\tlet t = &textures[0 .. 4];\n}\n"), "not-borrowable");
	}

	TEST(TypecheckTest, DescriptorArrayIndexMustBeInteger) {
		EXPECT_EQ(keyOf(String { arrayTextures } + "fn main() {\n\tlet i = textures[1.0];\n}\n"), "type-mismatch");
	}

	TEST(TypecheckTest, LenOfDescriptorArrayIsNoMatchingOverload) {
		EXPECT_EQ(keyOf(String { arrayTextures } + "fn main() {\n\tlet n = len(textures);\n}\n"), "no-matching-overload");
	}

	TEST(TypecheckTest, ImageStoreIntoNonuniformElementIsAccepted) {
		const auto source = "@input (mode = bind, id = \"images\", class = image, access = write) image2d<rgba16f>[4] images;\n"
			"fn main() {\n\tlet k = local_invocation_id.x;\n\timage_store(images[nonuniform(k)], s32vec2(0, 0), f32vec4(1.0));\n}\n";
		EXPECT_EQ(keyOf(source, EntryKind::eCompute), "");
	}

	TEST(TypecheckTest, StructReturnTypechecks) {
		const auto mod = parseOk(
			structReturnSource
		);
		const auto fn = std::ranges::find(mod.functions, "surface", &FunctionDecl::name);
		ASSERT_NE(fn, mod.functions.end());
		EXPECT_EQ(describeType(mod.types, fn->ret), "Surface");
		EXPECT_EQ(typeNameOfLocal(mod, "s"), "Surface");
		EXPECT_EQ(typeNameOfLocal(mod, "surf"), "Surface");
	}
}
