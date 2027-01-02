#include "pch.h"

/**/

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg;

namespace AccelLang {
	namespace {
		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Module parseOk(StringView source_, EntryKind entry_ = EntryKind::eFragment) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : Module {};
		}

		/* uniformity of the first statement of kind `kind_` whose `name_`/operand text matches; see callers */
		[[nodiscard]] bool uniformOfCall(ref<const Module> mod_, const Uniformity& u_, StringView callee_) {
			for (auto i = 0uz; i < mod_.stmts.size(); ++i) {
				const auto& s = mod_.stmts[i];
				if (s.kind == StmtKind::eExpr && s.lhs.index < mod_.exprs.size() && mod_.exprs[s.lhs.index].name == callee_) {
					return u_.uniformStmt[i];
				}
			}
			ADD_FAILURE() << "no call statement " << callee_;
			return false;
		}

		/* `divergedBy` of the first call statement to `callee_` */
		[[nodiscard]] SourceLoc divergedOfCall(ref<const Module> mod_, const Uniformity& u_, StringView callee_) {
			for (auto i = 0uz; i < mod_.stmts.size(); ++i) {
				const auto& s = mod_.stmts[i];
				if (s.kind == StmtKind::eExpr && s.lhs.index < mod_.exprs.size() && mod_.exprs[s.lhs.index].name == callee_) {
					EXPECT_FALSE(u_.uniformStmt[i]);
					return u_.divergedBy[i];
				}
			}
			ADD_FAILURE() << "no call statement " << callee_;
			return {};
		}

		/* `at_` spans exactly the first occurrence of `text_` in `source_` */
		void expectSpans(ref<const SourceLoc> at_, const StringView source_, const StringView text_) {
			const auto pos = source_.find(text_);
			ASSERT_NE(pos, StringView::npos);
			EXPECT_EQ(at_.offset, pos);
			EXPECT_EQ(at_.length, text_.size());
		}

		/* errors of a failed parse, else the warnings of the parsed module */
		[[nodiscard]] engine::diag::Diagnostics diagsOf(const StringView source_, const EntryKind entry_ = EntryKind::eFragment) {
			auto res = parseModule("M", source_, entry_, ModuleResolver { noIncludes });
			return res.has_value() ? res->warnings : std::move(res).error();
		}

		[[nodiscard]] String keyOfFirst(ref<const engine::diag::Diagnostics> d_) {
			return d_.empty() ? String {} : String { d_.front().code()->key };
		}

		constexpr auto desc =
			"@input (mode = bind, id = \"p\", class = push) block p { u32 k; f32 x; };\n"
			"@input (mode = bind, id = \"textures\", class = texture) texture2d[4] textures;\n"
			"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
			"@input (mode = forward, id = \"material\") u32 material;\n"
			"const C: u32 = 2u;\n@spec (id = \"s\") const S: u32 = 1u;\n";

		constexpr auto subgroupHead =
			"@input (mode = bind, id = \"p\", class = push) block p { f32 x; };\n"
			"fn a() {}\n";

		/* scope and cause of the call to `a` in a compute `main` with `body_` */
		void expectScopeOfCall(const StringView body_, const UniformScope scope_, const StringView cause_);

		/* the only diagnostic of `textures[index_]` is missing-nonuniform, its label covers `leaf_` inside the index */
		void expectIndexLabel(const StringView index_, const StringView pre_, const StringView leaf_, const StringView message_);

		[[nodiscard]] String sampled(const StringView index_, const StringView pre_ = "") {
			return String { desc } + "fn main() {\n" + String { pre_ } + "\tlet c = sample(textures[" + String { index_ } +
				"], smp, f32vec2(0.5, 0.5));\n}\n";
		}

		constexpr auto ubo = "@input (mode = bind, id = \"u\", class = uniform) block u { f32 k; };\n";

		constexpr auto head =
			"@input (mode = bind, id = \"p\", class = push) block p { f32 x; };\n"
			"@input (mode = forward, id = \"in_x\") f32 in_x;\n"
			"fn a() {}\nfn b() {}\nfn c() {}\n";
	}

	TEST(UniformityTest, ModuleAndSpecConstantsAreUniform) {
		const auto m = parseOk(
			String { head } + "const K: f32 = 1.0;\n@spec (id = \"s\") const S: f32 = 2.0;\n"
			"fn main() {\n\tif (K > 0.0) { a(); }\n\tif (S > 0.0) { b(); }\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_TRUE(uniformOfCall(m, u, "a"));
		EXPECT_TRUE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, SparseTexelIsLaneDependent) {
		const auto m = parseOk(
			String { head } +
			"@input (mode = bind, id = \"t2\", class = texture) texture2d t2;\n"
			"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
			"fn main() {\n\tlet texel = f32vec4(0.0);\n\tlet r = sample_sparse(t2, smp, f32vec2(0.5, 0.5), texel);\n"
			"\tif (texel.x > 0.0) { a(); }\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
	}

	TEST(UniformityTest, PushConditionIsUniform) {
		const auto m = parseOk(String { head } + "fn main() {\n\tif (p.x > 0.0) { a(); }\n}\n");
		const auto u = analyzeUniformity(m);
		EXPECT_TRUE(uniformOfCall(m, u, "a"));
	}

	TEST(UniformityTest, CameraRelativeFollowsItsArguments) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n"
			"\tif (cameraRelative(s32vec3(0), f32vec3(p.x), s32vec3(0), f32vec3(0.0), 256.0).x > 0.0) { a(); }\n"
			"\tif (cameraRelative(s32vec3(0), f32vec3(in_x), s32vec3(0), f32vec3(0.0), 256.0).x > 0.0) { b(); }\n"
			"\tif (cameraRelative(s32vec3(s32(in_x)), f32vec3(0.0), s32vec3(0), f32vec3(0.0), 256.0).x > 0.0) { c(); }\n"
			"}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_TRUE(uniformOfCall(m, u, "a"));
		EXPECT_FALSE(uniformOfCall(m, u, "b"));
		EXPECT_FALSE(uniformOfCall(m, u, "c"));
	}

	TEST(UniformityTest, ForwardInputConditionIsLaneDependent) {
		const auto m = parseOk(String { head } + "fn main() {\n\tif (in_x > 0.0) { a(); }\n}\n");
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
	}

	TEST(UniformityTest, DivergentBreakTaintsRestOfLoop) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\twhile (p.x > 0.0) {\n\t\tif (in_x > 0.0) { break; }\n\t\ta();\n\t}\n\tb();\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
		EXPECT_TRUE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, ForDivergentContinueTaintsStepAndBody) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\tfor (let i = 0.0; i < p.x; i += 2.0) {\n\t\tif (in_x > 0.0) { continue; }\n\t\ta();\n\t}\n\tb();\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
		EXPECT_TRUE(uniformOfCall(m, u, "b"));
		auto found = false;
		for (auto i = 0uz; i < m.stmts.size(); ++i) {
			const auto& s = m.stmts[i];
			if (s.kind == StmtKind::eAssign && s.op == Op::eAdd) {
				found = true;
				EXPECT_FALSE(u.uniformStmt[i]);
			}
		}
		EXPECT_TRUE(found);
	}

	TEST(UniformityTest, InnerLoopBreakDoesNotTaintOuterBody) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\twhile (p.x > 0.0) {\n\t\twhile (p.x > 1.0) {\n\t\t\tif (in_x > 0.0) { break; }\n\t\t\ta();\n\t\t}\n\t\tb();\n\t}\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
		EXPECT_TRUE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, ReturnInLoopTaintsAfterLoop) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\twhile (p.x > 0.0) {\n\t\tif (in_x > 0.0) { return; }\n\t}\n\tb();\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, DivergentReturnInLoopTaintsEarlierBody) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\twhile (p.x > 0.0) {\n\t\ta();\n\t\tif (in_x > 0.0) { return; }\n\t}\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
	}

	TEST(UniformityTest, UniformIfWrappingDivergentBreak) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\twhile (p.x > 0.0) {\n\t\tif (p.x > 2.0) {\n\t\t\tif (in_x > 0.0) { break; }\n\t\t}\n\t\ta();\n\t}\n\tb();\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
		EXPECT_TRUE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, WriteThroughAliasTaintsRoot) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\tlet x = 0.0;\n\tlet r = &mut x;\n\tif (in_x > 0.0) { r = 1.0; }\n\tif (x > 0.0) { a(); }\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
	}

	TEST(UniformityTest, BuiltinUnderDivergentLocalDeclIsDetected) {
		const auto m = parseOk(
			String { head } + "fn d() {\n\tif (in_x > 0.0) { let s = position; }\n}\nfn main() {\n\ta();\n}\n",
			EntryKind::eVertex
		);
		const auto u = analyzeUniformity(m, [](StringView n_) { return n_ == "position"; });
		auto count = 0uz;
		for (const auto flag : u.requiresUniform) {
			count += flag ? 1uz : 0uz;
		}
		EXPECT_EQ(count, 1uz);
	}

	TEST(UniformityTest, DivergentReturnTaintsRestOfFunction) {
		const auto m = parseOk(
			String { head } + "fn main() {\n\ta();\n\tif (in_x > 0.0) { return; }\n\tb();\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_TRUE(uniformOfCall(m, u, "a"));
		EXPECT_FALSE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, LocalAssignedUnderDivergenceIsLaneDependent) {
		const auto m = parseOk(
			String { head } +
			"fn main() {\n\tlet v = 0.0;\n\tif (in_x > 0.0) { v = 1.0; }\n\tif (v > 0.0) { a(); }\n\tlet w = 0.0;\n\tif (w > 0.0) { b(); }\n}\n"
		);
		const auto u = analyzeUniformity(m);
		EXPECT_FALSE(uniformOfCall(m, u, "a"));
		EXPECT_TRUE(uniformOfCall(m, u, "b"));
	}

	TEST(UniformityTest, RequiresUniformPropagatesOverCalls) {
		const auto m = parseOk(
			String { head } + "fn d() { let s = position; }\nfn e() { d(); }\nfn main() {\n\ta();\n}\n",
			EntryKind::eVertex
		);
		const auto none = analyzeUniformity(m);
		for (const auto flag : none.requiresUniform) {
			EXPECT_FALSE(flag);
		}
		const auto u = analyzeUniformity(m, [](StringView n_) { return n_ == "position"; });
		auto count = 0uz;
		for (const auto flag : u.requiresUniform) {
			count += flag ? 1uz : 0uz;
		}
		EXPECT_EQ(count, 2uz);
	}

	TEST(UniformityTest, DivergedByPointsAtOutermostCondition) {
		const String source = String { ubo } + "fn a() {}\nfn main() {\n\tif (local_invocation_id.x == 0u) {\n\t\tif (u.k > 1.0) {\n\t\t\ta();\n\t\t}\n\t}\n}\n";
		const auto m = parseOk(source, EntryKind::eCompute);
		const auto u = analyzeUniformity(m);
		expectSpans(divergedOfCall(m, u, "a"), source, "local_invocation_id.x == 0u");
	}

	TEST(UniformityTest, DivergedByOuterWhenInnerIsLaneDependent) {
		const String source = "fn a() {}\nfn main() {\n\tif (local_invocation_id.x == 0u) {\n\t\tif (local_invocation_id.y == 1u) {\n\t\t\ta();\n\t\t}\n\t}\n}\n";
		const auto m = parseOk(source, EntryKind::eCompute);
		const auto u = analyzeUniformity(m);
		expectSpans(divergedOfCall(m, u, "a"), source, "local_invocation_id.x == 0u");
	}

	TEST(UniformityTest, DivergedByLoopCondition) {
		const String source = "fn a() {}\nfn main() {\n\tlet i: u32 = 0u;\n\twhile (i < local_invocation_id.x) {\n\t\ta();\n\t\ti += 1u;\n\t}\n}\n";
		const auto m = parseOk(source, EntryKind::eCompute);
		const auto u = analyzeUniformity(m);
		expectSpans(divergedOfCall(m, u, "a"), source, "i < local_invocation_id.x");
	}

	TEST(UniformityTest, DivergedByEarlyReturn) {
		const String source = "fn a() {}\nfn main() {\n\tif (local_invocation_id.x == 0u) {\n\t\treturn;\n\t}\n\ta();\n}\n";
		const auto m = parseOk(source, EntryKind::eCompute);
		const auto u = analyzeUniformity(m);
		expectSpans(divergedOfCall(m, u, "a"), source, "local_invocation_id.x == 0u");
	}

	TEST(UniformityTest, MissingNonuniformFromForwardInput) {
		const auto source = sampled("material");
		const auto d = diagsOf(source);
		ASSERT_EQ(keyOfFirst(d), "missing-nonuniform");
		const auto* primary = std::get_if<engine::diag::SourceSpan>(&d.front().primary());
		ASSERT_NE(primary, nullptr);
		EXPECT_EQ(primary->begin, source.rfind("material"));
		EXPECT_EQ(primary->end - primary->begin, 8uz);
		ASSERT_EQ(d.front().labels().size(), 1uz);
		EXPECT_EQ(d.front().labels().front().message, "'material' is a forward input, its value differs per invocation");
		ASSERT_EQ(d.front().notes().size(), 1uz);
		EXPECT_EQ(d.front().notes().front(), "write 'textures[nonuniform(material)]'");
	}

	TEST(UniformityTest, MissingNonuniformCases) {
		const String buf = "@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32[] data; };\n";
		const String vertex = String { desc } + "fn main() {\n\tlet n = texture_size(textures[instance_index], smp, 0);\n}\n";
		EXPECT_EQ(keyOfFirst(diagsOf(vertex, EntryKind::eVertex)), "missing-nonuniform");
		const auto storage = buf + sampled("buf.data[0u]");
		EXPECT_EQ(keyOfFirst(diagsOf(storage)), "missing-nonuniform");
		const auto divergent = sampled("i", "\tlet i = 0u;\n\tif (p.x > 0.0 && frag_coord.x > 1.0) {\n\t\ti = 1u;\n\t}\n");
		EXPECT_EQ(keyOfFirst(diagsOf(divergent)), "missing-nonuniform");
		const String param = String { desc } + "fn f(i: u32) {\n\tlet c = sample(textures[i], smp, f32vec2(0.5, 0.5));\n}\nfn main() {\n\tf(0u);\n}\n";
		const auto d = diagsOf(param);
		ASSERT_EQ(keyOfFirst(d), "missing-nonuniform");
		EXPECT_EQ(d.front().labels().front().message, "'i' is a parameter, its value differs per invocation");
	}

	TEST(UniformityTest, IndexAssignedInDivergentLoopIsMissingNonuniform) {
		const auto source = sampled(
			"i", "\tlet i = 0u;\n\twhile (i < u32(frag_coord.x)) {\n\t\ti += 1u;\n\t}\n"
		);
		EXPECT_EQ(keyOfFirst(diagsOf(source)), "missing-nonuniform");
	}

	TEST(UniformityTest, UniformIndicesNeedNoMarking) {
		const String ubuf = "@input (mode = bind, id = \"ub\", class = uniform) block ub { u32 k; };\n";
		for (const auto* index : { "1u", "C", "S", "p.k" }) {
			EXPECT_EQ(keyOfFirst(diagsOf(sampled(index))), "") << index;
		}
		EXPECT_EQ(keyOfFirst(diagsOf(ubuf + sampled("ub.k"))), "");
	}

	TEST(UniformityTest, NeedlessNonuniformOnPushConstant) {
		const auto source = sampled("nonuniform(p.k)");
		const auto d = diagsOf(source);
		ASSERT_EQ(keyOfFirst(d), "needless-nonuniform");
		EXPECT_EQ(d.front().severity(), engine::diag::Severity::eWarning);
		const auto* primary = std::get_if<engine::diag::SourceSpan>(&d.front().primary());
		ASSERT_NE(primary, nullptr);
		EXPECT_EQ(primary->begin, source.find("nonuniform"));
		EXPECT_EQ(primary->end - primary->begin, 10uz);
	}

	TEST(UniformityTest, MarkedParameterDoesNotWarn) {
		const String param = String { desc } +
			"fn f(i: u32) {\n\tlet c = sample(textures[nonuniform(i)], smp, f32vec2(0.5, 0.5));\n}\nfn main() {\n\tf(0u);\n}\n";
		EXPECT_EQ(keyOfFirst(diagsOf(param)), "");
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("nonuniform(material)"))), "");
	}

	TEST(UniformityTest, WritableStorageReadIsLaneDependent) {
		const String rw = "@input (mode = bind, id = \"buf\", class = storage, access = read_write) block buf { u32 k; };\n";
		const String ro = "@input (mode = bind, id = \"buf\", class = storage, access = read) block buf { u32 k; };\n";
		EXPECT_EQ(keyOfFirst(diagsOf(rw + sampled("buf.k"))), "missing-nonuniform");
		EXPECT_EQ(keyOfFirst(diagsOf(ro + sampled("buf.k"))), "");
	}

	TEST(UniformityTest, BuiltinOfUniformOperandsIsUniform) {
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("min(p.k, 3u)"))), "");
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("nonuniform(min(p.k, 3u))"))), "needless-nonuniform");
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("min(p.k, 3u, 4u)"))), "");
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("min(p.k, 3u, material)"))), "missing-nonuniform");
	}

	TEST(UniformityTest, PerExpressionVerdicts) {
		const String source = String { desc } +
			"fn main() {\n\tlet b = f32(p.k);\n\tlet c = frag_coord.x;\n\tlet d = sample(textures[nonuniform(u32(c))], smp, f32vec2(0.5, 0.5));\n}\n";
		const auto m = parseOk(source);
		const auto u = analyzeUniformity(m);
		auto seenPush = false;
		auto seenFrag = false;
		for (auto i = 0uz; i < m.exprs.size(); ++i) {
			const auto& e = m.exprs[i];
			if (e.kind == ExprKind::eField && e.name == "k") {
				EXPECT_TRUE(u.uniformExpr[i]);
				seenPush = true;
			}
			if (e.name == "frag_coord") {
				EXPECT_FALSE(u.uniformExpr[i]);
				seenFrag = true;
				EXPECT_EQ(u.laneSource[i].offset, e.loc.offset);
				EXPECT_EQ(m.exprs[u.laneLeaf[i].index].name, "frag_coord");
			}
		}
		EXPECT_TRUE(seenPush);
		EXPECT_TRUE(seenFrag);
	}

	TEST(UniformityTest, FwidthIndexIsMissingNonuniform) {
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("u32(fwidth(p.x))"))), "missing-nonuniform");
	}

	TEST(UniformityTest, ScopesMirrorTheUniformFlags) {
		const auto m = parseOk(
			"fn a() {}\nfn b() {}\nfn main() {\n"
			"\tif (workgroup_id.x == 0u) { a(); }\n\tif (local_invocation_id.x == 0u) { b(); }\n}\n",
			EntryKind::eCompute
		);
		const auto u = analyzeUniformity(m);
		ASSERT_EQ(u.stmtScope.size(), m.stmts.size());
		ASSERT_EQ(u.exprScope.size(), m.exprs.size());
		auto calls = 0uz;
		for (auto i = 0uz; i < m.stmts.size(); ++i) {
			EXPECT_EQ(u.uniformStmt[i], u.stmtScope[i] == UniformScope::eWorkgroup) << i;

			const auto& s = m.stmts[i];
			if (s.kind == StmtKind::eExpr) {
				const auto expected = m.exprs[s.lhs.index].name == "a" ? UniformScope::eWorkgroup : UniformScope::eLane;
				EXPECT_EQ(u.stmtScope[i], expected) << m.exprs[s.lhs.index].name;
				++calls;
			}
		}
		EXPECT_EQ(calls, 2uz);
		for (auto i = 0uz; i < m.exprs.size(); ++i) {
			EXPECT_EQ(u.uniformExpr[i], u.exprScope[i] == UniformScope::eWorkgroup) << i;
		}
	}

	/* a user function may write anything into a `&mut` argument */
	TEST(UniformityTest, MutArgumentOfUserCallIsLaneDependent) {
		const String helpers =
			"struct S { u32 a; }\n"
			"fn write(x: &mut u32) { x = local_invocation_index; }\n"
			"fn read(x: &u32) {}\n";
		const auto keyOf = [&helpers](const StringView body_) {
			const auto source = helpers + String { body_ };
			return keyOfFirst(diagsOf(source, EntryKind::eCompute));
		};
		constexpr auto use = "if (x > 0u) { barrier(); } }\n";

		EXPECT_EQ(keyOf(String { "fn main() { let x = 0u; write(x); " } + use), "divergent-control");
		EXPECT_EQ(keyOf(String { "fn main() { let x = 0u; let r = &mut x; write(r); " } + use), "divergent-control");
		EXPECT_EQ(keyOf("fn main() { let s = S(0u); write(s.a); if (s.a > 0u) { barrier(); } }\n"), "divergent-control");
		EXPECT_EQ(keyOf("fn main() { u32[2] a; write(a[1]); if (a[0] > 0u) { barrier(); } }\n"), "divergent-control");
		EXPECT_EQ(
			keyOf(String { "fn pass(x: &mut u32) { write(x); " } + use + "fn main() {}\n"),
			"divergent-control"
		);
		EXPECT_EQ(keyOf(String { "fn main() { let x = 0u; read(x); " } + use), "");
		EXPECT_EQ(
			keyOf(String { "fn main() { let x = 0u; let r = &mut x; let q = &mut r; write(q); " } + use),
			"divergent-control"
		);
		/* the use stands before the call in the loop body */
		EXPECT_EQ(
			keyOf(
				"fn main() { let x = 0u; let i = 0u; while (i < 2u) { "
				"if (x > 0u) { barrier(); } write(x); i = i + 1u; } }\n"
			),
			"divergent-control"
		);
		/* an inner alias of the same name must not hide the outer one */
		constexpr auto shadowed = "fn main() { let x = 0u; let y = 0u; let r = &mut x; { let r = &mut y; } ";
		EXPECT_EQ(keyOf(String { shadowed } + "write(r); " + use), "divergent-control");
		EXPECT_EQ(keyOf(String { shadowed } + "r = local_invocation_index; " + use), "divergent-control");
		EXPECT_EQ(
			keyOf(
				"fn main() { let y = 0u; { let r = &mut y; } let r = 0u; let q = &mut r; q = local_invocation_index; "
				"if (r > 0u) { barrier(); } }\n"
			),
			"divergent-control"
		);
		/* a lane-dependent index decides which element is written, directly or through a reference */
		EXPECT_EQ(
			keyOf("fn main() { u32[2] a; a[local_invocation_index & 1u] = 1u; if (a[0] > 0u) { barrier(); } }\n"),
			"divergent-control"
		);
		EXPECT_EQ(
			keyOf(
				"fn main() { u32[2] a; let r = &mut a[local_invocation_index & 1u]; r = 1u; "
				"if (a[0] > 0u) { barrier(); } }\n"
			),
			"divergent-control"
		);
		EXPECT_EQ(keyOf("fn main() { u32[2] a; a[1] = 1u; if (a[0] > 0u) { barrier(); } }\n"), "");
	}

	/* multiview gives no dynamic-uniformity guarantee within an invocation group */
	TEST(UniformityTest, ViewIndexIndexIsLaneDependent) {
		EXPECT_EQ(keyOfFirst(diagsOf(sampled("u32(view_index)"))), "missing-nonuniform");
	}

	/* range of a nested call/index covers up to the closing `)`; a dangling ref falls back */
	TEST(UniformityTest, ExprRangeSpansNestedCallAndFallsBack) {
		const auto source = sampled("0u");
		const auto m = parseOk(source);
		auto found = false;
		for (auto i = 0uz; i < m.exprs.size(); ++i) {
			if (m.exprs[i].name != "sample") {
				continue;
			}

			found = true;
			const auto loc = exprRange(m, ExprRef { static_cast<u32>(i) }, SourceLoc {});
			expectSpans(loc, source, "sample(textures[0u], smp, f32vec2(0.5, 0.5))");
		}
		EXPECT_TRUE(found);

		SourceLoc fallback {};
		fallback.offset = 7uL;
		fallback.length = 3uL;
		const auto out = exprRange(m, ExprRef { static_cast<u32>(m.exprs.size()) }, fallback);
		EXPECT_EQ(out.offset, 7uL);
		EXPECT_EQ(out.length, 3uL);
	}

	TEST(UniformityTest, SubgroupValueKeepsItsScope) {
		expectScopeOfCall(
			"let s = 0u;\nif (subgroup_id == 1u) { s = 1u; }\nif (s == 1u) { a(); }\n",
			UniformScope::eSubgroup,
			""
		);
	}

	TEST(UniformityTest, LaneBreakAfterSubgroupBreakWins) {
		expectScopeOfCall(
			"while (p.x > 0.0) {\na();\nif (subgroup_id == 0u) { break; }\n"
			"if (local_invocation_id.x == 0u) { break; }\n}\n",
			UniformScope::eLane,
			"local_invocation_id.x == 0u"
		);
	}

	TEST(UniformityTest, SubgroupBreakStaysSubgroup) {
		expectScopeOfCall(
			"while (p.x > 0.0) {\na();\nif (subgroup_id == 0u) { break; }\n}\n",
			UniformScope::eSubgroup,
			"subgroup_id == 0u"
		);
	}

	TEST(UniformityTest, LaneInsideSubgroupNamesTheLaneCondition) {
		expectScopeOfCall(
			"if (subgroup_id == 0u) {\nif (local_invocation_id.x == 0u) { a(); }\n}\n",
			UniformScope::eLane,
			"local_invocation_id.x == 0u"
		);
	}

	TEST(UniformityTest, SubgroupLocalReadIsASubgroupLeaf) {
		const auto m = parseOk("fn main() {\n\tlet s = subgroup_id;\n\tlet t = s;\n}\n", EntryKind::eCompute);
		const auto u = analyzeUniformity(m);
		auto reads = 0uz;
		for (auto i = 0uz; i < m.exprs.size(); ++i) {
			if (m.exprs[i].kind == ExprKind::eNameRef && m.exprs[i].name == "s") {
				EXPECT_EQ(u.laneKind[i], LaneSource::eSubgroup);
				++reads;
			}
		}
		EXPECT_EQ(reads, 1uz);
	}

	TEST(UniformityTest, SubgroupIndexNeedsNonuniform) {
		expectIndexLabel("subgroup_id", "", "subgroup_id", "'subgroup_id' is the same only within a subgroup");
	}

	TEST(UniformityTest, SubgroupLocalIndexNamesTheSubgroup) {
		expectIndexLabel("s", "\tlet s = subgroup_id;\n", "s", "'s' is the same only within a subgroup");
	}

	TEST(UniformityTest, LocalWithSubgroupAndLaneValueIsLaneDependent) {
		expectIndexLabel(
			"s",
			"\tlet s = subgroup_id;\n\ts = local_invocation_index;\n",
			"s",
			"'s' is a local that holds a per-invocation value, its value differs per invocation"
		);
	}

	TEST(UniformityTest, LaneOperandBesideSubgroupOperandIsNamed) {
		expectIndexLabel(
			"subgroup_id + local_invocation_index",
			"",
			"local_invocation_index",
			"'local_invocation_index' is a builtin variable, its value differs per invocation"
		);
	}

	TEST(UniformityTest, SubgroupCallIsNamedAsTheCause) {
		constexpr auto call = StringView { "subgroup_count(local_invocation_index > 3u)" };
		expectIndexLabel(call, "", "subgroup_count", "'subgroup_count' is the same only within a subgroup");
	}

	TEST(UniformityTest, LaneMaskOfSubgroupCountIsNamed) {
		expectIndexLabel(
			"subgroup_count(u32vec4(local_invocation_index, 0u, 0u, 0u))",
			"",
			"local_invocation_index",
			"'local_invocation_index' is a builtin variable, its value differs per invocation"
		);
	}

	TEST(UniformityTest, SubgroupResultScopes) {
		constexpr std::pair<StringView, UniformScope> calls[] {
			{ "subgroup_any(local_invocation_index > 3u)", UniformScope::eSubgroup },
			{ "subgroup_all(local_invocation_index > 3u)", UniformScope::eSubgroup },
			{ "subgroup_ballot(local_invocation_index > 3u)", UniformScope::eSubgroup },
			{ "subgroup_count(local_invocation_index > 3u)", UniformScope::eSubgroup },
			{ "subgroup_broadcast_first(local_invocation_index)", UniformScope::eSubgroup },
			{ "subgroup_any(p.k > 0u)", UniformScope::eWorkgroup },
			{ "subgroup_all(p.k > 0u)", UniformScope::eWorkgroup },
			{ "subgroup_broadcast_first(p.k)", UniformScope::eWorkgroup },
			{ "subgroup_ballot(p.k > 0u)", UniformScope::eSubgroup },
			{ "subgroup_count(p.k > 0u)", UniformScope::eSubgroup },
			{ "subgroup_elect()", UniformScope::eLane },
			{ "subgroup_inclusive_count(p.k > 0u)", UniformScope::eLane },
			{ "subgroup_exclusive_count(p.k > 0u)", UniformScope::eLane },
			{ "subgroup_count(subgroup_ballot(local_invocation_index > 3u))", UniformScope::eSubgroup },
			{ "subgroup_count(u32vec4(1u << (local_invocation_index & 31u), 0u, 0u, 0u))", UniformScope::eLane },
			{ "subgroup_add(p.k)", UniformScope::eSubgroup },
			{ "subgroup_min(p.k)", UniformScope::eWorkgroup },
			{ "subgroup_max(p.k)", UniformScope::eWorkgroup },
			{ "subgroup_min(s32(p.k))", UniformScope::eWorkgroup },
			{ "subgroup_max(s32(p.k))", UniformScope::eWorkgroup },
			{ "subgroup_min(s32vec2(s32(p.k)))", UniformScope::eWorkgroup },
			{ "subgroup_max(s32vec2(s32(p.k)))", UniformScope::eWorkgroup },
			{ "subgroup_min(p.x)", UniformScope::eSubgroup },
			{ "subgroup_max(local_invocation_index)", UniformScope::eSubgroup },
			{ "subgroup_inclusive_add(p.k)", UniformScope::eLane },
			{ "subgroup_inclusive_min(p.k)", UniformScope::eLane },
			{ "subgroup_exclusive_add(p.k)", UniformScope::eLane },
			{ "subgroup_exclusive_max(p.k)", UniformScope::eLane }
		};
		for (const auto& [call, scope] : calls) {
			const auto source = String { desc } + "fn main() {\n\tlet r = " + String { call } + ";\n}\n";
			const auto m = parseOk(source, EntryKind::eCompute);
			const auto u = analyzeUniformity(m);
			const auto name = call.substr(0uz, call.find('('));
			const auto it = std::ranges::find_if(m.exprs, [&](ref<const Expr> e_) { return e_.name == name; });
			ASSERT_NE(it, m.exprs.end()) << source;
			EXPECT_EQ(u.exprScope[static_cast<size_t>(it - m.exprs.begin())], scope) << source;
		}
	}

	TEST(UniformityTest, BarrierUnderVoteIsError) {
		const auto source = [](const StringView condition_) {
			return String { desc } + "fn main() {\n\tif (" + String { condition_ } + ") { barrier(); }\n}\n";
		};

		const auto diags = diagsOf(source("subgroup_any(local_invocation_index > 3u)"), EntryKind::eCompute);
		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(keyOfFirst(diags), "divergent-control");
		EXPECT_TRUE(diags.front().message().ends_with("under a condition that is the same only within a subgroup"))
			<< diags.front().message();
		EXPECT_TRUE(diagsOf(source("subgroup_any(p.k > 0u)"), EntryKind::eCompute).empty());
	}
}

/**/

namespace AccelLang {
	namespace {
		void expectScopeOfCall(const StringView body_, const UniformScope scope_, const StringView cause_) {
			const auto source = String { subgroupHead } + "fn main() {\n" + String { body_ } + "}\n";
			const auto m = parseOk(source, EntryKind::eCompute);
			const auto u = analyzeUniformity(m);
			for (auto i = 0uz; i < m.stmts.size(); ++i) {
				const auto& s = m.stmts[i];
				if (s.kind == StmtKind::eExpr && s.lhs.index < m.exprs.size() && m.exprs[s.lhs.index].name == "a") {
					EXPECT_EQ(u.stmtScope[i], scope_) << source;
					if (not cause_.empty()) {
						expectSpans(u.divergedBy[i], source, cause_);
					}
					return;
				}
			}
			ADD_FAILURE() << "no call statement a";
		}

		void expectIndexLabel(const StringView index_, const StringView pre_, const StringView leaf_, const StringView message_) {
			const auto source = String { desc } + "fn main() {\n" + String { pre_ } + "\tlet c = sample_lod(textures[" +
				String { index_ } + "], smp, f32vec2(0.5, 0.5), 0.0);\n}\n";
			const auto diags = diagsOf(source, EntryKind::eCompute);
			ASSERT_EQ(diags.size(), 1uz) << source;
			ASSERT_EQ(keyOfFirst(diags), "missing-nonuniform") << source;
			ASSERT_EQ(diags.front().labels().size(), 1uz) << source;
			const auto& label = diags.front().labels().front();
			EXPECT_EQ(label.message, message_) << source;
			const auto* span = std::get_if<engine::diag::SourceSpan>(&label.at);
			ASSERT_NE(span, nullptr);
			EXPECT_EQ(span->begin, source.find(leaf_, source.rfind("textures[") + StringView { "textures[" }.size())) << source;
			EXPECT_EQ(span->end - span->begin, leaf_.size()) << source;
		}
	}
}
