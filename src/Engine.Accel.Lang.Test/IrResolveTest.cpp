#include "pch.h"

/**/

#include "IrSame.hpp"
#include "IrSpirvText.hpp"
#include "IrWording.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::engine::accel::lang::ir;
using namespace hg;

namespace AccelLang {
	namespace {
		constexpr u32 unset = ~0uL;

		[[nodiscard]] Opt<String> noIncludes(StringView) {
			return None;
		}

		[[nodiscard]] Module parse(StringView source_, StringView name_ = "M", EntryKind entry_ = EntryKind::eFragment) {
			auto res = parseModule(name_, source_, entry_, ModuleResolver { noIncludes });
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : Module {};
		}

		[[nodiscard]] bool mentions(ref<const Diagnostic> diag_, StringView text_) {
			return diag_.message().find(text_) != String::npos;
		}

		[[nodiscard]] u32 functionIndex(ref<const Module> mod_, StringView name_) {
			const auto it = std::ranges::find(mod_.functions, name_, &FunctionDecl::name);
			EXPECT_NE(it, mod_.functions.end()) << "no function " << name_;
			return it == mod_.functions.end() ? unset : static_cast<u32>(it - mod_.functions.begin());
		}

		[[nodiscard]] u32 bindingIndex(ref<const Module> mod_, StringView id_) {
			const auto it = std::ranges::find(mod_.bindings, id_, &BindingDecl::id);
			EXPECT_NE(it, mod_.bindings.end()) << "no binding " << id_;
			return it == mod_.bindings.end() ? unset : static_cast<u32>(it - mod_.bindings.begin());
		}

		[[nodiscard]] FunctionDecl function(StringView name_, u32 root_) {
			FunctionDecl fn {};
			fn.name = name_;
			fn.body = BodyRef { StmtRef { root_ } };
			return fn;
		}

		[[nodiscard]] Vector<String> functionNames(ref<const Module> mod_) {
			Vector<String> names {};
			for (const auto& fn : mod_.functions) {
				names.emplace_back(fn.name);
			}
			return names;
		}

		[[nodiscard]] Vector<String> bindingIds(ref<const Module> mod_, bool inputsOnly_ = false) {
			Vector<String> ids {};
			for (const auto& binding : mod_.bindings) {
				if (not inputsOnly_ || binding.input) {
					ids.emplace_back(binding.id);
				}
			}
			return ids;
		}

		[[nodiscard]] ref<const Stmt> bodyRoot(ref<const Module> mod_, StringView function_) {
			const auto& fn = mod_.functions.at(functionIndex(mod_, function_));
			return mod_.stmts.at(fn.body.value().root.index);
		}

		/* every ref of the module is in range or unset */
		void expectConsistent(ref<const Module> mod_) {
			const auto check = [](u32 index_, size_t limit_, StringView what_) {
				EXPECT_TRUE(index_ == unset || index_ < limit_) << what_ << " ref " << index_ << " out of range " << limit_;
			};
			const auto types = mod_.types.size();
			for (const auto& type : mod_.types) {
				check(type.element.index, types, "type");
				for (const auto& field : type.fields) {
					check(field.type.index, types, "field type");
				}
			}
			for (const auto& binding : mod_.bindings) {
				check(binding.type.index, types, "binding type");
			}
			for (const auto& fn : mod_.functions) {
				check(fn.ret.index, types, "return type");
				for (const auto& param : fn.params) {
					check(param.type.index, types, "param type");
				}
				if (fn.body.has_value()) {
					check(fn.body->root.index, mod_.stmts.size(), "body root");
				}
			}
			for (const auto& e : mod_.exprs) {
				check(e.binding.index, mod_.bindings.size(), "expr binding");
				check(e.function.index, mod_.functions.size(), "expr function");
				check(e.type.index, types, "expr type");
				for (const auto& op : e.operands) {
					check(op.index, mod_.exprs.size(), "operand");
				}
			}
			for (const auto& s : mod_.stmts) {
				check(s.type.index, types, "stmt type");
				check(s.lhs.index, mod_.exprs.size(), "stmt lhs");
				check(s.rhs.index, mod_.exprs.size(), "stmt rhs");
				for (const auto& child : s.children) {
					check(child.index, mod_.stmts.size(), "stmt child");
				}
			}
		}

		/* consistent, and every arena node is reachable from a function body (no dead nodes left to hash) */
		void expectCompact(ref<const Module> mod_) {
			expectConsistent(mod_);
			Vector<bool> stmts(mod_.stmts.size(), false);
			Vector<bool> exprs(mod_.exprs.size(), false);
			Vector<u32> work {};
			for (const auto& fn : mod_.functions) {
				if (fn.body.has_value() && fn.body->root.index < stmts.size()) {
					work.emplace_back(fn.body->root.index);
				}
			}
			Vector<u32> exprWork {};
			while (not work.empty()) {
				const auto at = work.back();
				work.pop_back();
				if (stmts[at]) {
					continue;
				}
				stmts[at] = true;
				const auto& s = mod_.stmts[at];
				for (const auto ref : { s.lhs.index, s.rhs.index }) {
					if (ref < exprs.size()) {
						exprWork.emplace_back(ref);
					}
				}
				for (const auto& child : s.children) {
					if (child.index < stmts.size()) {
						work.emplace_back(child.index);
					}
				}
			}
			while (not exprWork.empty()) {
				const auto at = exprWork.back();
				exprWork.pop_back();
				if (exprs[at]) {
					continue;
				}
				exprs[at] = true;
				for (const auto& op : mod_.exprs[at].operands) {
					if (op.index < exprs.size()) {
						exprWork.emplace_back(op.index);
					}
				}
			}
			EXPECT_TRUE(std::ranges::all_of(stmts, std::identity {})) << "unreachable statement";
			EXPECT_TRUE(std::ranges::all_of(exprs, std::identity {})) << "unreachable expression";
		}

		[[nodiscard]] bool hasLiteral(ref<const Module> mod_, StringView text_) {
			return std::ranges::any_of(
				mod_.exprs,
				[&](ref<const Expr> e_) { return e_.kind == ExprKind::eLiteral && literalText(e_.literal) == text_; }
			);
		}

		[[nodiscard]] Module resolveOk(ref<const Module> mod_, ref<const ToggleSet> toggles_) {
			auto res = resolveToggles(mod_, toggles_);
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			if (not res.has_value()) {
				return Module {};
			}
			expectCompact(*res);
			return std::move(res).value();
		}

		[[nodiscard]] Diagnostics resolveFail(ref<const Module> mod_, ref<const ToggleSet> toggles_) {
			auto res = resolveToggles(mod_, toggles_);
			EXPECT_FALSE(res.has_value());
			if (not res.has_value()) {
				for (const auto& d : res.error()) {
					expectWording(d);
				}
			}
			return res.has_value() ? Diagnostics {} : std::move(res).error();
		}

		[[nodiscard]] ResolveResult fixOk(ref<const Module> mod_, ref<const ToggleSources> sources_) {
			auto res = fixToggles(mod_, sources_);
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			return res.has_value() ? std::move(res).value() : ResolveResult {};
		}

		[[nodiscard]] Diagnostics fixFail(ref<const Module> mod_, ref<const ToggleSources> sources_) {
			auto res = fixToggles(mod_, sources_);
			EXPECT_FALSE(res.has_value());
			if (not res.has_value()) {
				for (const auto& d : res.error()) {
					expectWording(d);
				}
			}
			return res.has_value() ? Diagnostics {} : std::move(res).error();
		}

		[[nodiscard]] Module sliceChecked(ref<const Module> mod_, std::initializer_list<String> required_) {
			const Vector<String> required { required_ };
			const auto copy = mod_;
			auto result = slice(mod_, required);
			EXPECT_TRUE(same(copy, mod_)) << "slice mutated its input";
			expectConsistent(result);
			return result;
		}

		constexpr StringView shading = "toggle Shading : { Forward, Deferred } = Forward;\n";
		constexpr StringView shadows = "toggle Shadows : { Off, On } = Off;\n";

		/* depth + lighting + shadow-map functions */
		constexpr StringView litSource =
			"@input (mode = forward) f32vec3 normal;\n"
			"@input (mode = forward) f32vec2 uv;\n"
			"@input (mode = bind, id = \"light\", class = uniform) block light { f32vec3 dir; };\n"
			"@input (mode = bind, id = \"shadow_map\", class = texture) texture2d shadow_map;\n"
			"@input (mode = bind, id = \"shadow_sampler\", class = sampler) sampler shadow_sampler;\n"
			"@input (mode = forward) f32 depth_bias;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
			"fn ShadowFactor() -> f32 { return sample(shadow_map, shadow_sampler, uv).x; }\n"
			"fn Lighting() -> f32vec3 { return light.dir * normal * ShadowFactor(); }\n"
			"fn Depth() -> f32 { return 0.5 + depth_bias; }\n"
			"fn main() {\n"
			"\tlet lit = Lighting();\n"
			"\tcolor = f32vec4(lit, 1.0);\n"
			"\tfrag_depth = Depth();\n"
			"}\n";

		[[nodiscard]] Module material(StringView functions_);

		[[nodiscard]] Module surfaceOf(StringView body_);

		[[nodiscard]] Module cutToOpacity(ref<const Module> mod_);

		[[nodiscard]] bool calls(ref<const Module> mod_, StringView name_);

		[[nodiscard]] std::ptrdiff_t writes(ref<const Module> mod_, StringView member_);
	}

	/* The brief's contract */

	TEST(ResolveTest, PassValueWinsOverMaterialWithWarning) {
		const auto mod = parse(shading);
		const auto fixed = fixOk(
			mod,
			ToggleSources { .pass = { { "Shading", "Deferred" } }, .profile = {}, .material = { { "Shading", "Forward" } } }
		);
		EXPECT_EQ(fixed.toggles, (ToggleSet { { "Shading", "Deferred" } }));
		ASSERT_EQ(fixed.warnings.size(), 1uz);
		EXPECT_EQ(fixed.warnings[0].severity(), Severity::eWarning);
		expectWording(fixed.warnings[0]);
		EXPECT_EQ(fixed.warnings[0].message(), "the material sets toggle 'Shading' to 'Forward', but the pass fixes it to 'Deferred'");
	}

	TEST(ResolveTest, DefaultsApplyWhenUnset) {
		const auto mod = parse(String(shadows) + String(shading));
		const auto fixed = fixOk(mod, ToggleSources { .pass = {}, .profile = { { "Shadows", "On" } }, .material = {} });
		// sorted by name, every declared toggle present
		EXPECT_EQ(fixed.toggles, (ToggleSet { { "Shading", "Forward" }, { "Shadows", "On" } }));
		EXPECT_TRUE(fixed.warnings.empty());

		const auto none = fixOk(mod, {});
		EXPECT_EQ(none.toggles, (ToggleSet { { "Shading", "Forward" }, { "Shadows", "Off" } }));
	}

	TEST(ResolveTest, ExhaustivenessErrorNamesCombination) {
		const auto mod = parse(
			String(shading) + String(shadows) +
			"fn GetWorldPosition() -> f32vec4;\n"
			"@when (Shading == Forward) fn GetWorldPosition() -> f32vec4 { return f32vec4(1.0); }\n"
			"@when (Shading == Deferred && Shadows == On) fn GetWorldPosition() -> f32vec4 { return f32vec4(0.5); }\n"
			"fn main() {\n\tposition = GetWorldPosition();\n}\n",
			"M",
			EntryKind::eVertex
		);
		// checked ahead of time: the requested combination itself is covered
		const auto diags = resolveFail(mod, { { "Shading", "Forward" }, { "Shadows", "Off" } });
		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(diags[0].message(), "no body for 'GetWorldPosition()' at Shading=Deferred, Shadows=Off");
	}

	TEST(ResolveTest, WhenBlockInputsAreInterfaceOfThatVariant) {
		const auto mod = parse(
			String(shading) +
			"@input (mode = forward) f32vec3 normal;\n"
			"@when (Shading == Forward) {\n"
			"\t@input (mode = forward) f32vec3 light;\n"
			"\tfn Lit() -> f32vec3 { return light * normal; }\n"
			"}\n"
			"@when (Shading == Deferred) {\n"
			"\tfn Lit() -> f32vec3 { return normal; }\n"
			"}\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() {\n\tcolor = f32vec4(Lit(), 1.0);\n}\n"
		);

		const auto forward = resolveOk(mod, { { "Shading", "Forward" } });
		EXPECT_EQ(bindingIds(forward, true), (Vector<String> { "normal", "light" }));
		EXPECT_EQ(functionNames(forward), (Vector<String> { "Lit", "main" }));
		EXPECT_EQ(
			usageOf(forward, functionIndex(forward, "Lit")).readBindings,
			(Vector<u32> { bindingIndex(forward, "normal"), bindingIndex(forward, "light") })
		);

		const auto deferred = resolveOk(mod, { { "Shading", "Deferred" } });
		EXPECT_EQ(bindingIds(deferred, true), (Vector<String> { "normal" }));
		EXPECT_EQ(usageOf(deferred, functionIndex(deferred, "main")).calledFunctions, (Vector<u32> { functionIndex(deferred, "Lit") }));
		EXPECT_EQ(usageOf(deferred, functionIndex(deferred, "Lit")).readBindings, (Vector<u32> { bindingIndex(deferred, "normal") }));
		// a resolved module carries no conditions
		for (const auto& binding : deferred.bindings) {
			EXPECT_EQ(binding.when.kind, ConditionKind::eTrue);
		}
		for (const auto& fn : deferred.functions) {
			EXPECT_EQ(fn.when.kind, ConditionKind::eTrue);
		}
	}

	TEST(SliceTest, DepthOnlyDropsLightingAndItsFunctionsAndBindings) {
		const auto mod = parse(litSource);
		const auto sliced = sliceChecked(mod, { "depth" });
		expectCompact(sliced);

		EXPECT_EQ(functionNames(sliced), (Vector<String> { "Depth", "main" }));
		EXPECT_EQ(bindingIds(sliced), (Vector<String> { "depth_bias", "depth" }));
		const auto main = functionIndex(sliced, "main");
		EXPECT_EQ(bodyRoot(sliced, "main").children.size(), 1uz);// frag_depth = Depth();
		const std::array roots { main };
		EXPECT_EQ(reachableFunctions(sliced, roots), (Vector<u32> { functionIndex(sliced, "Depth"), main }));
		EXPECT_EQ(usageOf(sliced, functionIndex(sliced, "Depth")).readBindings, (Vector<u32> { bindingIndex(sliced, "depth_bias") }));

		// color keeps lighting and the shadow map, and the depth path (frag_depth is a builtin, always kept)
		const auto color = sliceChecked(mod, { "color" });
		expectCompact(color);
		EXPECT_EQ(functionNames(color), (Vector<String> { "ShadowFactor", "Lighting", "Depth", "main" }));
		EXPECT_EQ(
			bindingIds(color),
			(Vector<String> { "normal", "uv", "light", "shadow_map", "shadow_sampler", "depth_bias", "color" })
		);
	}

	TEST(SliceTest, DropsUnusedConstant) {
		const auto mod = parse(
			"const USED: f32 = 1.0;\nconst DEAD: f32 = 2.0;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() {\n\tcolor = f32vec4(USED);\n}\n"
		);
		ASSERT_EQ(mod.constants.size(), 2uz);
		const auto sliced = sliceChecked(mod, { "color" });
		ASSERT_EQ(sliced.constants.size(), 1uz);
		EXPECT_EQ(sliced.constants[0].name, "USED");
	}

	TEST(SliceTest, EmptyRequiredKeepsEverything) {
		const auto mod = parse(litSource);
		EXPECT_TRUE(same(sliceChecked(mod, {}), mod));
	}

	TEST(SliceTest, ImplicitOutputOnlyShaderSlicesToEmptyBody) {
		const auto mod = parse(
			"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@input (mode = forward) f32vec4 tint;\n"
			"fn main() {\n\tcolor = tint;\n}\n"
		);
		const auto sliced = sliceChecked(mod, { "depth" });
		expectCompact(sliced);
		EXPECT_EQ(functionNames(sliced), (Vector<String> { "main" }));
		EXPECT_EQ(bindingIds(sliced), (Vector<String> { "depth" }));
		EXPECT_TRUE(sliced.bindings[0].implicit);
		const auto& root = bodyRoot(sliced, "main");
		EXPECT_EQ(root.kind, StmtKind::eBlock);
		EXPECT_TRUE(root.children.empty());

		// the pre-depth shape: empty main plus only the implicit output stays as it is
		const auto empty = parse("@output (mode = forward, id = \"depth\") implicit f32 depth;\nfn main() {}\n");
		const auto again = sliceChecked(empty, { "depth" });
		EXPECT_TRUE(same(again, empty));
	}

	/* Rulings: toggle fixing */

	TEST(ResolveTest, UnknownToggleOrValueNamesSource) {
		const auto mod = parse(shading);
		struct Case {
			ToggleSources sources;
			StringView message;
		};
		const std::array cases {
			Case { { .pass = { { "Nope", "X" } }, .profile = {}, .material = {} }, "unknown toggle 'Nope', set by the pass" },
			Case {
				{ .pass = {}, .profile = { { "Shading", "Clustered" } }, .material = {} },
				"toggle 'Shading' has no value 'Clustered', set by the profile"
			},
			Case {
				{ .pass = {}, .profile = {}, .material = { { "Shading", "" } } }, "toggle 'Shading' has no value '', set by the material"
			},
			Case {
				{ .pass = { { "Shading", "Forward" }, { "Shading", "Forward" } }, .profile = {}, .material = {} },
				"toggle 'Shading' is set twice by the pass"
			}
		};
		for (const auto& c : cases) {
			const auto diags = fixFail(mod, c.sources);
			ASSERT_EQ(diags.size(), 1uz);
			EXPECT_EQ(diags[0].severity(), Severity::eError);
			EXPECT_EQ(diags[0].message(), c.message);
		}

		// resolveToggles validates the fixed set the same way
		const auto diags = resolveFail(mod, { { "Shading", "Clustered" } });
		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(diags[0].message(), "toggle 'Shading' has no value 'Clustered', set by the toggle set");
	}

	TEST(ResolveTest, PassValueWinsOverProfileWithWarning) {
		const auto mod = parse(shading);
		const auto fixed = fixOk(
			mod,
			ToggleSources {
				.pass = { { "Shading", "Deferred" } }, .profile = { { "Shading", "Forward" } }, .material = { { "Shading", "Deferred" } }
			}
		);
		EXPECT_EQ(fixed.toggles, (ToggleSet { { "Shading", "Deferred" } }));
		ASSERT_EQ(fixed.warnings.size(), 1uz);// the material agrees with the winning pass value
		expectWording(fixed.warnings[0]);
		EXPECT_EQ(fixed.warnings[0].message(), "the pass sets toggle 'Shading' to 'Deferred' over the profile value 'Forward'");

		const auto materialOnly = fixOk(mod, ToggleSources { .pass = {}, .profile = {}, .material = { { "Shading", "Deferred" } } });
		EXPECT_EQ(materialOnly.toggles, (ToggleSet { { "Shading", "Deferred" } }));
		EXPECT_TRUE(materialOnly.warnings.empty());
	}

	/* Rulings: resolving */

	TEST(ResolveTest, OverlappingVariantsAreError) {
		const auto mod = parse(
			String(shading) + String(shadows) +
			"@when (Shading == Forward) fn F() -> f32 { return 1.0; }\n"
			"@when (Shadows == On) fn F() -> f32 { return 0.5; }\n"
			"@when (Shading == Deferred && Shadows == Off) fn F() -> f32 { return 0.25; }\n"
			"fn main() {\n\tfrag_depth = F();\n}\n"
		);
		const auto diags = resolveFail(mod, { { "Shading", "Forward" }, { "Shadows", "On" } });
		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(diags[0].message(), "overlapping bodies for 'F()' at Shading=Forward, Shadows=On");

		const auto resolved = resolveOk(mod, { { "Shading", "Forward" }, { "Shadows", "Off" } });
		EXPECT_EQ(functionNames(resolved), (Vector<String> { "F", "main" }));
		EXPECT_TRUE(hasLiteral(resolved, "1.0"));
		EXPECT_FALSE(hasLiteral(resolved, "0.5"));
		EXPECT_FALSE(hasLiteral(resolved, "0.25"));
	}

	TEST(ResolveTest, CallInSurvivingCodeWithoutBodyIsError) {
		const auto mod = parse(
			String(shading) + "@when (Shading == Forward) fn F() -> f32 { return 1.0; }\nfn main() {\n\tfrag_depth = F();\n}\n"
		);
		const auto diags = resolveFail(mod, { { "Shading", "Deferred" } });
		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(diags[0].message(), "no body for 'F()' at Shading=Deferred");
		static_cast<void>(resolveOk(mod, { { "Shading", "Forward" } }));

		// a conditional function nobody calls in that variant is simply dropped
		const auto guarded = parse(
			String(shading) + "@when (Shading == Forward) fn F() -> f32 { return 1.0; }\n"
			"fn main() {\n\t@when (Shading == Forward) frag_depth = F();\n}\n"
		);
		EXPECT_EQ(functionNames(resolveOk(guarded, { { "Shading", "Deferred" } })), (Vector<String> { "main" }));
	}

	TEST(MergeConstantTest, DifferentTypeOrValueIsDiagnosticNamingBothModules) {
		const auto base = parse("const K: f32 = 1.0;\nfn main() {}\n", "P");
		for (const auto* other : { "const K: u32 = 1u;\nfn main() {}\n", "const K: f32 = 2.0;\nfn main() {}\n" }) {
			const auto second = parse(other, "S");
			const Vector<const Module*> list { &base, &second };
			const auto merged = merge(list);
			ASSERT_FALSE(merged.has_value());
			EXPECT_TRUE(
				mentions(merged.error().front(), "'P'") && mentions(merged.error().front(), "'S'") && mentions(merged.error().front(), "'K'"
				)
			)
				<< merged.error().front().message();
		}
	}

	TEST(MergeConstantTest, IdenticalConstantsCollapse) {
		const auto a = parse("const K: f32 = 1.0;\nfn helper() {}\n", "P");
		const auto b = parse("const K: f32 = 1.0;\nfn main() {}\n", "S");
		const Vector<const Module*> list { &a, &b };
		const auto merged = merge(list);
		ASSERT_TRUE(merged.has_value());
		EXPECT_EQ(merged->constants.size(), 1uz);
	}

	TEST(SliceTest, KeepsConstantUsedByKeptConstantInitializer) {
		const auto mod = parse(
			"const BASE: f32 = 1.0;\nconst DERIVED: f32 = BASE * 2.0;\nconst UNRELATED: f32 = 3.0;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() {\n\tcolor = f32vec4(DERIVED);\n}\n"
		);
		const auto sliced = sliceChecked(mod, { "color" });
		ASSERT_EQ(sliced.constants.size(), 2uz);
		EXPECT_EQ(sliced.constants[0].name, "BASE");
		EXPECT_EQ(sliced.constants[1].name, "DERIVED");
	}

	TEST(ResolveTest, MergedCallsResolveToSurvivingVariant) {
		const auto profile = parse(
			String(shading) +
			"@input (mode = forward) f32vec3 local_position;\n"
			"@input (mode = forward) f32vec4 gbuffer_position;\n"
			"@when (Shading == Forward) fn GetWorldPosition() -> f32vec4 { return f32vec4(local_position, 1.0); }\n"
			"@when (Shading == Deferred) fn GetWorldPosition() -> f32vec4 { return gbuffer_position; }\n",
			"P"
		);
		const auto shader = parse(
			"fn GetWorldPosition() -> f32vec4;\nfn main() {\n\tposition = GetWorldPosition();\n}\n",
			"S",
			EntryKind::eVertex
		);
		const Vector<const Module*> list { &profile, &shader };
		const auto merged = merge(list);
		ASSERT_TRUE(merged.has_value());

		// the merge froze the call to the last variant (Deferred); Forward must re-resolve
		for (const auto& [value, input] : { std::pair { "Forward", "local_position" }, std::pair { "Deferred", "gbuffer_position" } }) {
			const auto resolved = resolveOk(*merged, { { "Shading", value } });
			EXPECT_EQ(functionNames(resolved), (Vector<String> { "GetWorldPosition", "main" }));
			const auto main = functionIndex(resolved, "main");
			const auto world = functionIndex(resolved, "GetWorldPosition");
			EXPECT_EQ(usageOf(resolved, main).calledFunctions, (Vector<u32> { world }));
			EXPECT_EQ(usageOf(resolved, world).readBindings, (Vector<u32> { bindingIndex(resolved, input) }));
			const std::array roots { main };
			EXPECT_EQ(reachableFunctions(resolved, roots), (Vector<u32> { world, main }));
		}
	}

	TEST(ResolveTest, BindingUsesReResolveToSurvivingVariant) {
		const auto mod = parse(
			String(shading) +
			"@when (Shading == Forward) @input (mode = forward, id = \"light_forward\") f32vec3 light;\n"
			"@when (Shading == Deferred) @input (mode = forward, id = \"light_deferred\") f32vec3 light;\n"
			"@output (mode = forward, id = \"color\") f32vec3 color;\n"
			"fn main() {\n\tcolor = light;\n}\n"
		);
		const auto deferred = resolveOk(mod, { { "Shading", "Deferred" } });
		EXPECT_EQ(bindingIds(deferred), (Vector<String> { "light_deferred", "color" }));
		const auto usage = usageOf(deferred, functionIndex(deferred, "main"));
		EXPECT_EQ(usage.readBindings, (Vector<u32> { bindingIndex(deferred, "light_deferred") }));
		EXPECT_EQ(usage.writtenBindings, (Vector<u32> { bindingIndex(deferred, "color") }));
	}

	TEST(ResolveTest, ResultIsCompactAndCanonical) {
		constexpr StringView live = "@when (Shading == Forward) fn F() -> f32 { return 1.0; }\n";
		const auto a = parse(
			String(shading) + "@when (Shading == Deferred) fn F() -> f32 { return 0.5; }\n" + String(live) +
			"fn main() {\n\tfrag_depth = F();\n}\n"
		);
		// differs only in the dead variant, which also sits elsewhere in the arena
		const auto b = parse(
			String(shading) + String(live) + "@when (Shading == Deferred) fn F() -> f32 { return 0.25 * (2.0 + 0.5); }\n" +
			"fn main() {\n\tfrag_depth = F();\n}\n"
		);
		const ToggleSet forward { { "Shading", "Forward" } };
		const auto first = resolveOk(a, forward);
		EXPECT_TRUE(same(first, resolveOk(a, forward)));
		EXPECT_TRUE(same(first, resolveOk(b, forward)));
		// resolving a resolved module changes nothing
		EXPECT_TRUE(same(first, resolveOk(first, forward)));
	}

	TEST(ResolveTest, NestedWhenStatementsInline) {
		const auto mod = parse(
			"toggle A : { Off, On } = Off;\ntoggle B : { Off, On } = Off;\n"
			"fn main() {\n"
			"\t@when (A == On) {\n"
			"\t\t@when (B == On) frag_depth = 1.0;\n"
			"\t\t@when (B == Off) frag_depth = 0.5;\n"
			"\t}\n"
			"\t@when (A == Off) frag_depth = 0.25;\n"
			"}\n"
		);
		const auto resolved = resolveOk(mod, { { "A", "On" }, { "B", "Off" } });
		EXPECT_FALSE(std::ranges::any_of(resolved.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eWhen; }));
		const auto& root = bodyRoot(resolved, "main");
		ASSERT_EQ(root.children.size(), 1uz);
		const auto& inner = resolved.stmts.at(root.children[0].index);
		ASSERT_EQ(inner.kind, StmtKind::eBlock);// the inlined `{ ... }` keeps its scope
		ASSERT_EQ(inner.children.size(), 1uz);
		EXPECT_EQ(resolved.stmts.at(inner.children[0].index).kind, StmtKind::eAssign);
		EXPECT_TRUE(hasLiteral(resolved, "0.5"));
		EXPECT_FALSE(hasLiteral(resolved, "1.0"));
		EXPECT_FALSE(hasLiteral(resolved, "0.25"));
	}

	TEST(ResolveTest, DegenerateInputIsSafe) {
		EXPECT_TRUE(same(resolveOk(Module {}, {}), Module {}));
		const auto declsOnly = parse(String(shading) + "@input (mode = forward) f32 x;\n");
		EXPECT_TRUE(same(resolveOk(declsOnly, {}), declsOnly));

		// hand-built: out-of-range refs, a statement cycle and a `when` with an else arm
		Module hand {};
		hand.toggles.emplace_back(Toggle { "A", { "Off", "On" }, "Off" });
		auto& lit = hand.exprs.emplace_back();
		lit.name = "1.0";
		lit.operands.emplace_back(ExprRef { 99u });
		auto& call = hand.exprs.emplace_back();
		call.kind = ExprKind::eCall;
		call.name = "main";
		call.function = FunctionRef { 42u };
		hand.stmts.resize(5uz);
		hand.stmts[0].kind = StmtKind::eBlock;
		hand.stmts[0].children = { StmtRef { 1u }, StmtRef { 0u }, StmtRef { 77u }, StmtRef { 3u } };
		hand.stmts[1].kind = StmtKind::eWhen;
		hand.stmts[1].when = Condition::equals("A", "On");
		hand.stmts[1].children = { StmtRef { 2u }, StmtRef { 4u } };
		hand.stmts[2].lhs = ExprRef { 0u };
		hand.stmts[3].lhs = ExprRef { 1u };
		hand.stmts[3].rhs = ExprRef { 1234u };
		hand.stmts[4].kind = StmtKind::eReturn;
		hand.functions.emplace_back(function("main", 0u));
		hand.functions.back().ret = TypeRef { 5u };
		hand.functions.emplace_back(function("lost", 500u));

		const auto off = resolveOk(hand, { { "A", "Off" } });
		// the else arm (return) replaced the `when`
		const auto& root = bodyRoot(off, "main");
		ASSERT_FALSE(root.children.empty());
		EXPECT_EQ(off.stmts.at(root.children[0].index).kind, StmtKind::eReturn);
		static_cast<void>(resolveOk(hand, { { "A", "On" } }));
	}

	/* Rulings: slicing */

	TEST(SliceTest, RemovesStatementsWritingDroppedOutputs) {
		const auto mod = parse(
			"@input (mode = forward) f32vec3 normal;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"normal_out\") f32vec3 normal_out;\n"
			"fn Write() {\n\tcolor = f32vec4(1.0);\n\tnormal_out = normal;\n}\n"
			"fn Tint() -> f32vec4 { return f32vec4(0.5); }\n"
			"fn main() {\n\tlet unused = Tint();\n\tWrite();\n\tTint();\n\tcolor = unused;\n\tcolor.x = 1.0;\n}\n"
		);
		const auto sliced = sliceChecked(mod, { "normal_out" });
		expectCompact(sliced);
		EXPECT_EQ(functionNames(sliced), (Vector<String> { "Write", "main" }));
		EXPECT_EQ(bindingIds(sliced), (Vector<String> { "normal", "normal_out" }));
		EXPECT_EQ(bodyRoot(sliced, "Write").children.size(), 1uz);
		EXPECT_EQ(bodyRoot(sliced, "main").children.size(), 1uz);// Write(): it writes a kept output
		EXPECT_EQ(usageOf(sliced, functionIndex(sliced, "Write")).writtenBindings, (Vector<u32> { bindingIndex(sliced, "normal_out") }));
	}

	TEST(SliceTest, StatementsCallingAKeptOutputWriterStay) {
		constexpr StringView decls =
			"@input (mode = forward) f32vec3 normal;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"normal_out\") f32vec3 normal_out;\n"
			"fn Shade() -> f32vec4 { normal_out = normal; return f32vec4(1.0); }\n"
			"fn WriteN() -> bool { normal_out = normal; return true; }\n"
			"fn Get() -> f32vec4 { return Shade(); }\n";
		struct Case {
			StringView main;
			StringView writer;
		};
		const std::array cases {
			Case { "fn main() {\n\tcolor = Shade();\n}\n", "Shade" },// a write to a dropped output
			Case { "fn main() {\n\tif (WriteN()) {\n\t\tcolor = f32vec4(1.0);\n\t}\n}\n", "WriteN" },// a condition
			Case { "fn main() {\n\tcolor = Get();\n}\n", "Shade" },// through a return
			Case { "fn main() {\n\tShade();\n}\n", "Shade" }// a call statement
		};
		for (const auto& c : cases) {
			const auto mod = parse(String(decls) + String(c.main));
			const auto sliced = sliceChecked(mod, { "normal_out" });
			expectCompact(sliced);
			EXPECT_EQ(bodyRoot(sliced, "main").children.size(), 1uz) << c.main;
			const auto writer = functionIndex(sliced, c.writer);
			ASSERT_NE(writer, unset) << c.main;
			EXPECT_TRUE(std::ranges::contains(usageOf(sliced, writer).writtenBindings, bindingIndex(sliced, "normal_out"))) << c.main;
		}
	}

	TEST(SliceTest, LocalsFeedingKeptCodeStay) {
		const auto mod = parse(
			"@input (mode = forward) f32 bias;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
			"fn main() {\n"
			"\tlet d = bias;\n"
			"\tlet c = d * 2.0;\n"
			"\tif (d > 0.0) {\n\t\tcolor = f32vec4(c);\n\t}\n"
			"\td = d + 0.5;\n"
			"\tfrag_depth = d;\n"
			"}\n"
		);
		const auto sliced = sliceChecked(mod, { "depth" });
		expectCompact(sliced);
		// `let c` and the `if` that only wrote color are gone; d's definitions stay
		const auto& root = bodyRoot(sliced, "main");
		ASSERT_EQ(root.children.size(), 3uz);
		EXPECT_EQ(sliced.stmts.at(root.children[0].index).kind, StmtKind::eDeclareLocal);
		EXPECT_EQ(sliced.stmts.at(root.children[0].index).name, "d");
		EXPECT_EQ(sliced.stmts.at(root.children[1].index).kind, StmtKind::eAssign);
		EXPECT_EQ(sliced.stmts.at(root.children[2].index).kind, StmtKind::eAssign);
		EXPECT_EQ(bindingIds(sliced), (Vector<String> { "bias", "depth" }));
	}

	TEST(SliceTest, NestedWhenInsideKeptFunction) {
		const auto mod = parse(
			String(shadows) + String(litSource.substr(0, litSource.find("fn main"))) +
			"fn main() {\n"
			"\t@when (Shadows == On) {\n\t\tlet s = ShadowFactor();\n\t\tcolor = f32vec4(s);\n\t}\n"
			"\tfrag_depth = 0.5;\n"
			"}\n"
		);
		const auto on = resolveOk(mod, { { "Shadows", "On" } });
		const auto depth = sliceChecked(on, { "depth" });
		expectCompact(depth);
		EXPECT_EQ(functionNames(depth), (Vector<String> { "main" }));
		EXPECT_EQ(bindingIds(depth), (Vector<String> { "depth" }));
		EXPECT_EQ(bodyRoot(depth, "main").children.size(), 1uz);

		// sliced before resolving, the `when` stays and keeps what it uses
		const auto unresolved = sliceChecked(mod, { "color" });
		EXPECT_EQ(functionNames(unresolved), (Vector<String> { "ShadowFactor", "main" }));
		EXPECT_EQ(bindingIds(unresolved), (Vector<String> { "uv", "shadow_map", "shadow_sampler", "color" }));
		const auto& root = bodyRoot(unresolved, "main");
		ASSERT_EQ(root.children.size(), 2uz);
		EXPECT_EQ(unresolved.stmts.at(root.children[0].index).kind, StmtKind::eWhen);
	}

	TEST(SliceTest, DegenerateInputIsSafe) {
		EXPECT_TRUE(same(sliceChecked(Module {}, { "depth" }), Module {}));

		// unknown ids are no error (Task 11 validates them against the interface): every output is dropped
		const auto mod = parse(litSource);
		const auto unknown = sliceChecked(mod, { "nope" });
		EXPECT_EQ(functionNames(unknown), (Vector<String> { "Depth", "main" }));
		EXPECT_EQ(bindingIds(unknown), (Vector<String> { "depth_bias" }));

		// no entry: only the required outputs remain
		const auto noMain = parse(
			"@input (mode = forward) f32 x;\n@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn Helper() -> f32 { return x; }\n"
		);
		const auto sliced = sliceChecked(noMain, { "color" });
		EXPECT_TRUE(sliced.functions.empty());
		EXPECT_TRUE(sliced.exprs.empty());
		EXPECT_EQ(bindingIds(sliced), (Vector<String> { "color" }));

		// hand-built: out-of-range refs and a statement cycle
		Module hand {};
		auto& out = hand.bindings.emplace_back();
		out.id = "out";
		out.type = TypeRef { 9u };
		out.input = false;
		out.localName = "out";
		auto& target = hand.exprs.emplace_back();
		target.kind = ExprKind::eNameRef;
		target.name = "out";
		target.binding = BindingRef { 0u };
		auto& bad = hand.exprs.emplace_back();
		bad.kind = ExprKind::eField;
		bad.operands = { ExprRef { 1u }, ExprRef { 50u } };// cycle onto itself and out of range
		hand.stmts.resize(3uz);
		hand.stmts[0].kind = StmtKind::eBlock;
		hand.stmts[0].children = { StmtRef { 1u }, StmtRef { 0u }, StmtRef { 2u }, StmtRef { 8u } };
		hand.stmts[1].kind = StmtKind::eAssign;
		hand.stmts[1].lhs = ExprRef { 0u };
		hand.stmts[1].rhs = ExprRef { 1u };
		hand.stmts[2].kind = StmtKind::eAssign;
		hand.stmts[2].lhs = ExprRef { 1u };
		hand.functions.emplace_back(function("main", 0u));
		static_cast<void>(sliceChecked(hand, { "out" }));
		static_cast<void>(sliceChecked(hand, { "other" }));
	}

	TEST(SliceTest, KeepsLoopFeedingOutput) {
		const auto mod = parse(
			"@input (mode = forward) f32 bias;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
			"fn main() {\n\tlet a = 0.0;\n\tfor (let i = 0u; i < 4u; ++i) { a += bias; }\n\tfrag_depth = a;\n}\n"
		);
		const auto sliced = sliceChecked(mod, { "depth" });
		expectCompact(sliced);
		EXPECT_TRUE(std::ranges::any_of(sliced.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eFor; }));
	}

	TEST(SliceTest, DropsDeadLoop) {
		const auto mod = parse(
			"@input (mode = forward) f32 bias;\n"
			"@output (mode = forward, id = \"color\") f32 color;\n"
			"@output (mode = forward, id = \"depth\") implicit f32 depth;\n"
			"fn main() {\n\tfor (let i = 0u; i < 4u; ++i) { color += bias; }\n\tfrag_depth = 1.0;\n}\n"
		);
		const auto sliced = sliceChecked(mod, { "depth" });
		expectCompact(sliced);
		EXPECT_FALSE(std::ranges::any_of(sliced.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eFor; }));
	}

	/**/

	/* sliceResult: a material's surface cut to what the depth passes need */

	namespace {
		/* a fragment stage with a kept `depth` and a dropped `color`; `call_` is the first statement of `main` */
		[[nodiscard]] Module depthOf(StringView functions_, StringView call_) {
			const auto mod = parse(
				"@output (mode = forward, id = \"color\") f32vec4 color;\n"
				"@output (mode = forward, id = \"depth\") f32 depth;\n" + String(functions_) +
				"@fragment\nfn main() {\n\t" + String(call_) + "\n\tdepth = 1.0;\n\tcolor = f32vec4(1.0);\n}\n"
			);
			return sliceChecked(mod, { "depth" });
		}

		/* a tessellation control stage sliced to all of its outputs; `call_` stands between writing and reading `q` */
		[[nodiscard]] Module controlOf(StringView functions_, StringView call_) {
			const auto mod = parse(
				"@input (mode = forward, id = \"world-pos\") f32vec4[] p;\n"
				"@output (mode = forward, id = \"ctrl-pos\") f32vec4[] q;\n"
				"@output (mode = forward, id = \"level\", patch = true) f32 lvl;\n" + String(functions_) +
				"@tess_ctrl (output_vertices = 3)\nfn main() {\n\tq[invocation_id] = p[invocation_id];\n\t" + String(call_) +
				"\n\tlvl = q[0].x;\n}\n",
				"M",
				EntryKind::eTessCtrl
			);
			return sliceChecked(mod, { "ctrl-pos", "level" });
		}

		constexpr StringView clipSource = "fn clip(a: f32) {\n\tif (a < 0.5) {\n\t\tdiscard;\n\t}\n}\n";
	}

	TEST(SliceTest, KeepsCallThatOnlyDiscards) {
		const auto sliced = depthOf(clipSource, "clip(frag_coord.x);");
		EXPECT_EQ(functionNames(sliced), (Vector<String> { "clip", "main" }));
		EXPECT_EQ(bindingIds(sliced), (Vector<String> { "depth" }));
		EXPECT_EQ(std::ranges::count(sliced.stmts, StmtKind::eDiscard, &Stmt::kind), 1);
	}

	TEST(SliceTest, KeepsDiscardTwoCallsDeep) {
		const auto sliced = depthOf(String(clipSource) + "fn outer(a: f32) {\n\tclip(a);\n}\n", "outer(frag_coord.x);");
		EXPECT_EQ(functionNames(sliced), (Vector<String> { "clip", "outer", "main" }));
		EXPECT_EQ(std::ranges::count(sliced.stmts, StmtKind::eDiscard, &Stmt::kind), 1);
	}

	TEST(SliceTest, KeepsBarrier) {
		const auto sliced = controlOf("", "barrier();");
		EXPECT_EQ(std::ranges::count(sliced.stmts, StmtKind::eExpr, &Stmt::kind), 1);
	}

	TEST(SliceTest, KeepsSharedMemoryBarrier) {
		const auto mod = parse("@compute (local_size = [1, 1, 1])\nfn main() {\n\tmemory_barrier_shared();\n}\n", "M", EntryKind::eCompute);
		// a compute stage has no outputs, so any target turns slicing on
		const auto sliced = sliceChecked(mod, { "any" });
		EXPECT_EQ(std::ranges::count(sliced.stmts, StmtKind::eExpr, &Stmt::kind), 1);
	}

	TEST(SliceTest, DropsUnusedLen) {
		// `len` is the one builtin outside the builtin table
		const auto mod = parse(
			"workgroup scratch: u32[8];\n"
			"@compute (local_size = [1, 1, 1])\nfn main() {\n\tlet r = &mut scratch[0u .. 4u];\n\tlet n = len(r);\n}\n",
			"M",
			EntryKind::eCompute
		);
		const auto sliced = sliceChecked(mod, { "any" });
		EXPECT_EQ(std::ranges::count(sliced.stmts, StmtKind::eDeclareLocal, &Stmt::kind), 0);
	}

	TEST(SliceTest, KeepsCallThatOnlyWaitsAtABarrier) {
		const auto sliced = controlOf("fn wait() {\n\tbarrier();\n}\n", "wait();");
		EXPECT_EQ(functionNames(sliced), (Vector<String> { "wait", "main" }));
		EXPECT_EQ(std::ranges::count(sliced.stmts, StmtKind::eExpr, &Stmt::kind), 2);
	}

	TEST(SliceTest, ResultKeepsOneField) {
		const auto cut = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.base = sample(t, smp, uv).rgb;\n\ts.opacity = uv.x;\n\treturn s;\n")
		);
		EXPECT_FALSE(calls(cut, "sample"));
		EXPECT_EQ(writes(cut, "base"), 0);
		EXPECT_EQ(writes(cut, "opacity"), 1);
		EXPECT_EQ(bindingIds(cut), (Vector<String> { "uv" }));
	}

	TEST(SliceTest, ResultDropsLocalChain) {
		const auto cut = cutToOpacity(
			surfaceOf(
				"\tlet s: Surface;\n\tlet c = sample(t, smp, uv);\n\ts.base = c.rgb;\n\ts.opacity = uv.x;\n\treturn s;\n"
			)
		);
		EXPECT_FALSE(calls(cut, "sample"));
		EXPECT_FALSE(std::ranges::any_of(cut.stmts, [](ref<const Stmt> s_) { return s_.name == "c"; }));
	}

	TEST(SliceTest, ResultCutsConstructor) {
		const auto cut = cutToOpacity(surfaceOf("\treturn Surface(sample(t, smp, uv).rgb, uv.x);\n"));
		EXPECT_FALSE(calls(cut, "sample"));
		EXPECT_FALSE(std::ranges::any_of(cut.exprs, [](ref<const Expr> e_) { return e_.kind == ExprKind::eConstruct; }));
		EXPECT_EQ(bindingIds(cut), (Vector<String> { "uv" }));
	}

	TEST(SliceTest, ResultKeepsBranchThatWritesField) {
		const auto cut = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.opacity = 1.0;\n\tif (uv.x > 0.5) {\n\t\ts.opacity = 0.0;\n\t}\n\treturn s;\n")
		);
		EXPECT_EQ(writes(cut, "opacity"), 2);
		EXPECT_TRUE(std::ranges::any_of(cut.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eIf; }));
	}

	TEST(SliceTest, ResultKeepsWholeStructCall) {
		const auto cut = cutToOpacity(
			material(
				"fn other(p: f32vec2) -> Surface {\n\treturn Surface(sample(t, smp, p).rgb, p.x);\n}\n"
				"fn surface() -> Surface {\n\tlet s: Surface;\n\ts.base = f32vec3(1.0);\n\ts = other(uv);\n\treturn s;\n}\n"
			)
		);
		EXPECT_TRUE(calls(cut, "other"));
		EXPECT_TRUE(calls(cut, "sample"));
		EXPECT_EQ(writes(cut, "base"), 0);
		ASSERT_EQ(cut.warnings.size(), 1uz);
		EXPECT_TRUE(mentions(cut.warnings.front(), "'other'")) << cut.warnings.front().message();
	}

	TEST(SliceTest, ResultRewritesEveryReturn) {
		const auto cut = cutToOpacity(
			surfaceOf(
				"\tlet s: Surface;\n\ts.opacity = uv.x;\n"
				"\tif (uv.x > 0.5) {\n\t\treturn Surface(f32vec3(0.0), 0.0);\n\t}\n\treturn s;\n"
			)
		);
		auto returns = 0uz;
		for (const auto& s : cut.stmts) {
			if (s.kind == StmtKind::eReturn) {
				++returns;
				EXPECT_EQ(quotedType(cut.types, cut.exprs[s.lhs.index].type), "'f32'");
			}
		}
		EXPECT_EQ(returns, 2uz);
	}

	TEST(SliceTest, ResultDropsCallOfDeclaredFunction) {
		const auto cut = cutToOpacity(
			material(
				"fn lookup(p: f32vec2) -> f32vec3;\n"
				"fn surface() -> Surface {\n\tlet s: Surface;\n\ts.base = lookup(uv);\n\ts.opacity = uv.x;\n\treturn s;\n}\n"
			)
		);
		EXPECT_FALSE(calls(cut, "lookup"));
		EXPECT_EQ(functionNames(cut), (Vector<String> { "surface" }));

		const auto kept = cutToOpacity(
			material(
				"fn tap(p: &mut f32) -> f32vec3;\n"
				"fn surface() -> Surface {\n\tlet s: Surface;\n\tlet x = 0.0;\n\ts.base = tap(x);\n\ts.opacity = uv.x;\n"
				"\treturn s;\n}\n"
			)
		);
		EXPECT_TRUE(calls(kept, "tap"));
		EXPECT_EQ(functionNames(kept), (Vector<String> { "tap", "surface" }));
	}

	TEST(SliceTest, ResultKeepsFieldReadByResult) {
		const auto cut = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.base = f32vec3(uv.x);\n\ts.opacity = s.base.x;\n\treturn s;\n")
		);
		EXPECT_EQ(writes(cut, "base"), 1);
	}

	TEST(SliceTest, ResultKeepsWritesOfABorrowedLocal) {
		const auto passed = cutToOpacity(
			material(
				"fn adjust(s: &mut Surface) {\n\ts.opacity = s.base.x;\n}\n"
				"fn surface() -> Surface {\n\tlet s: Surface;\n\ts.base = f32vec3(uv.x);\n\tadjust(s);\n\treturn s;\n}\n"
			)
		);
		EXPECT_EQ(writes(passed, "base"), 1);

		const auto aliased = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.base = f32vec3(uv.x);\n\tlet r = &mut s;\n\tr.opacity = r.base.x;\n\treturn s;\n")
		);
		EXPECT_EQ(writes(aliased, "base"), 1);

		const auto copied = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.base = f32vec3(uv.x);\n\tlet c = s;\n\ts.opacity = c.base.x;\n\treturn s;\n")
		);
		EXPECT_EQ(writes(copied, "base"), 1);
	}

	TEST(SliceTest, ResultKeepsNestedMemberWrite) {
		const auto cut = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.base.x = uv.y;\n\ts.opacity = s.base.x;\n\treturn s;\n")
		);
		EXPECT_EQ(writes(cut, "x"), 1);
	}

	TEST(SliceTest, ResultOfConstantDefaultsIsQuiet) {
		const auto cut = cutToOpacity(
			material(
				"fn defaults() -> Surface {\n\treturn Surface(f32vec3(0.0), 1.0);\n}\n"
				"fn surface() -> Surface {\n\tlet s: Surface = defaults();\n\treturn s;\n}\n"
			)
		);
		EXPECT_TRUE(calls(cut, "defaults"));
		EXPECT_TRUE(cut.warnings.empty());
	}

	TEST(SliceTest, ResultUnknownFieldFails) {
		const auto res = sliceResult(surfaceOf("\treturn Surface(f32vec3(0.0), 1.0);\n"), "surface", "missing");
		ASSERT_FALSE(res.has_value());
		ASSERT_EQ(res.error().size(), 1uz);
		EXPECT_TRUE(mentions(res.error().front(), "'surface'"));
		EXPECT_TRUE(mentions(res.error().front(), "'missing'"));
	}

	TEST(SliceTest, ResultNeedsOneFunctionWithABody) {
		for (const auto functions : {
			StringView { "" },
			StringView { "fn surface() -> Surface;\n" },
			StringView { "fn surface() -> Surface { let s: Surface; return s; }\nfn surface(x: f32) -> Surface { let s: Surface; return s; }\n" }
		}) {
			const auto res = sliceResult(material(functions), "surface", "opacity");
			ASSERT_FALSE(res.has_value()) << functions;
			EXPECT_TRUE(mentions(res.error().front(), "no single function 'surface' with a body")) << functions;
		}
	}

	TEST(SliceTest, ResultNeedsAStructReturn) {
		const auto res = sliceResult(material("fn surface() -> f32 { return 1.0; }\n"), "surface", "opacity");
		ASSERT_FALSE(res.has_value());
		EXPECT_TRUE(mentions(res.error().front(), "'surface' does not return a struct"));
	}

	TEST(SliceTest, ResultStillTypechecks) {
		// the dropped constructor operand writes x, so it has to run before the kept one is read
		auto cut = cutToOpacity(
			material(
				"fn bump(x: &mut f32) -> f32vec3 {\n\tx += 1.0;\n\treturn f32vec3(x);\n}\n"
				"fn surface() -> Surface {\n\tlet x = uv.x;\n\tif (uv.y > 0.5) {\n\t\treturn Surface(bump(x), x);\n\t}\n"
				"\tlet a: Surface = Surface(bump(x), x);\n\tlet b = a;\n\treturn uv.x > 0.5 ? a : b;\n}\n"
			)
		);
		EXPECT_TRUE(calls(cut, "bump"));
		EXPECT_EQ(cut.warnings.size(), 1uz);
		const auto diags = typecheck(cut);
		EXPECT_TRUE(diags.empty()) << (diags.empty() ? "" : diags.front().message());
	}

	TEST(SliceTest, ResultKeepsDiscardOfACall) {
		constexpr auto clip = "fn clip(a: f32) {\n\tif (a < 0.5) {\n\t\tdiscard;\n\t}\n}\n";
		constexpr auto shade = "fn shade(a: f32) -> f32vec3 {\n\tif (a < 0.5) {\n\t\tdiscard;\n\t}\n\treturn f32vec3(a);\n}\n";

		const auto called = cutToOpacity(
			material(String(clip) + "fn surface() -> Surface {\n\tlet s: Surface;\n\tclip(uv.x);\n\ts.opacity = uv.x;\n\treturn s;\n}\n")
		);
		EXPECT_TRUE(calls(called, "clip"));
		EXPECT_EQ(functionNames(called), (Vector<String> { "clip", "surface" }));

		const auto stored = cutToOpacity(
			material(String(shade) + "fn surface() -> Surface {\n\tlet s: Surface;\n\ts.base = shade(uv.y);\n\ts.opacity = uv.x;\n\treturn s;\n}\n")
		);
		EXPECT_TRUE(calls(stored, "shade"));

		const auto operand = cutToOpacity(
			material(String(shade) + "fn surface() -> Surface {\n\treturn Surface(shade(uv.y), uv.x);\n}\n")
		);
		EXPECT_TRUE(calls(operand, "shade"));

		const auto nested = cutToOpacity(
			material(
				String(clip) + "fn outer(a: f32) {\n\tclip(a);\n}\n"
				"fn surface() -> Surface {\n\tlet s: Surface;\n\touter(uv.x);\n\ts.opacity = uv.x;\n\treturn s;\n}\n"
			)
		);
		EXPECT_TRUE(calls(nested, "outer"));
		EXPECT_TRUE(calls(nested, "clip"));
	}

	TEST(SliceTest, ResultKeepsDiscardBehindTheKeptOperand) {
		const auto res = sliceResult(
			material(
				"fn fade(a: f32) -> f32 {\n\tif (a < 0.5) {\n\t\tdiscard;\n\t}\n\treturn a;\n}\n"
				"fn surface() -> Surface {\n\treturn Surface(f32vec3(uv.x), fade(uv.y));\n}\n"
			),
			"surface",
			"base"
		);
		ASSERT_TRUE(res.has_value());
		EXPECT_TRUE(calls(*res, "fade"));
	}

	TEST(SliceTest, ResultWarnsForAKeptConstructor) {
		const auto later = sliceResult(
			material(
				"fn bump(x: &mut f32) -> f32 {\n\tx += 1.0;\n\treturn x;\n}\n"
				"fn surface() -> Surface {\n\tlet x = uv.x;\n\treturn Surface(f32vec3(x), bump(x));\n}\n"
			),
			"surface",
			"base"
		);
		ASSERT_TRUE(later.has_value());
		ASSERT_EQ(later->warnings.size(), 1uz);
		EXPECT_TRUE(mentions(later->warnings.front(), "constructor")) << later->warnings.front().message();

		// the literal adapts to the member, so nothing holds the constructor
		const auto literal = cutToOpacity(surfaceOf("\treturn Surface(sample(t, smp, uv).rgb, 1);\n"));
		EXPECT_TRUE(literal.warnings.empty());
	}

	TEST(SliceTest, ResultWarnsForEveryTernaryReturn) {
		const auto cut = cutToOpacity(
			surfaceOf(
				"\tlet a: Surface = Surface(f32vec3(uv.x), uv.x);\n\tlet b = a;\n"
				"\tif (uv.y > 0.5) {\n\t\treturn uv.x > 0.5 ? a : b;\n\t}\n\treturn uv.x > 0.5 ? b : a;\n"
			)
		);
		EXPECT_EQ(cut.warnings.size(), 2uz);
	}

	TEST(SliceTest, ResultKeepsDirectDiscard) {
		const auto cut = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\tif (uv.x < 0.5) {\n\t\tdiscard;\n\t}\n\ts.opacity = uv.x;\n\treturn s;\n")
		);
		EXPECT_TRUE(std::ranges::any_of(cut.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eDiscard; }));
		EXPECT_TRUE(std::ranges::any_of(cut.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eIf; }));
	}

	TEST(SliceTest, ResultKeepsLoopExits) {
		const auto cut = cutToOpacity(
			surfaceOf(
				"\tlet s: Surface;\n\ts.opacity = 0.0;\n\tlet i = 0;\n\twhile (i < 4) {\n\t\ti += 1;\n"
				"\t\tif (uv.x > 0.5) {\n\t\t\tcontinue;\n\t\t}\n\t\tif (uv.y > 0.5) {\n\t\t\tbreak;\n\t\t}\n"
				"\t\ts.opacity += 0.25;\n\t}\n\treturn s;\n"
			)
		);
		EXPECT_TRUE(std::ranges::any_of(cut.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eBreak; }));
		EXPECT_TRUE(std::ranges::any_of(cut.stmts, [](ref<const Stmt> s_) { return s_.kind == StmtKind::eContinue; }));
		EXPECT_EQ(writes(cut, "opacity"), 2);
	}

	TEST(SliceTest, ResultKeepsLaterWriteReadByTheNextIteration) {
		const auto cut = cutToOpacity(
			surfaceOf(
				"\tlet s: Surface;\n\ts.base = f32vec3(0.0);\n\tlet i = 0;\n\twhile (i < 2) {\n"
				"\t\ts.opacity = s.base.x;\n\t\ts.base = f32vec3(uv.x);\n\t\ti += 1;\n\t}\n\treturn s;\n"
			)
		);
		EXPECT_EQ(writes(cut, "base"), 2);
	}

	TEST(SliceTest, ResultKeepsCompoundWrite) {
		const auto cut = cutToOpacity(
			surfaceOf("\tlet s: Surface;\n\ts.opacity = uv.x;\n\ts.opacity *= 0.5;\n\treturn s;\n")
		);
		EXPECT_EQ(writes(cut, "opacity"), 2);
	}

	TEST(SliceTest, ResultEmitsValidSpirv) {
		auto cut = cutToOpacity(
			material(
				"fn clip(a: f32) {\n\tif (a < 0.5) {\n\t\tdiscard;\n\t}\n}\n"
				"fn surface() -> Surface {\n\tlet s: Surface;\n\ts.base = sample(t, smp, uv).rgb;\n\tclip(uv.x);\n"
				"\ts.opacity = uv.y;\n\treturn s;\n}\n"
			)
		);

		// the cut keeps no caller, so give the fragment stage one
		auto call = Expr {};
		call.kind = ExprKind::eCall;
		call.name = "surface";
		call.function = FunctionRef { functionIndex(cut, "surface") };
		call.type = cut.functions[call.function.index].ret;
		auto use = Stmt {};
		use.kind = StmtKind::eExpr;
		use.lhs = ExprRef { static_cast<u32>(cut.exprs.size()) };
		cut.exprs.emplace_back(std::move(call));
		auto block = Stmt {};
		block.kind = StmtKind::eBlock;
		block.children.emplace_back(StmtRef { static_cast<u32>(cut.stmts.size()) });
		cut.stmts.emplace_back(std::move(use));
		cut.functions.emplace_back(function("main", static_cast<u32>(cut.stmts.size())));
		cut.stmts.emplace_back(std::move(block));

		const auto text = spirvTextOf(cut);
		EXPECT_TRUE(functionText(text, "main").contains("OpFunctionCall %float %surface")) << text;
		EXPECT_TRUE(text.contains("OpKill") || text.contains("OpTerminateInvocation") || text.contains("OpDemoteToHelperInvocation")) << text;
	}

	/**/

	namespace {
		[[nodiscard]] Module material(StringView functions_) {
			return parse(
				"struct Surface { f32vec3 base; f32 opacity; }\n"
				"@input (mode = bind, id = \"t\", class = texture) texture2d t;\n"
				"@input (mode = bind, id = \"smp\", class = sampler) sampler smp;\n"
				"@input (mode = forward) f32vec2 uv;\n" + String(functions_) + "fn main() {}\n"
			);
		}

		[[nodiscard]] Module surfaceOf(StringView body_) {
			return material("fn surface() -> Surface {\n" + String(body_) + "}\n");
		}

		[[nodiscard]] Module cutToOpacity(ref<const Module> mod_) {
			auto res = sliceResult(mod_, "surface", "opacity");
			EXPECT_TRUE(res.has_value()) << (res.has_value() || res.error().empty() ? "" : res.error().front().message());
			if (not res.has_value()) {
				return Module {};
			}

			auto cut = std::move(res).value();
			expectCompact(cut);
			const auto index = functionIndex(cut, "surface");
			if (index != unset) {
				EXPECT_EQ(quotedType(cut.types, cut.functions[index].ret), "'f32'");
			}
			return cut;
		}

		[[nodiscard]] bool calls(ref<const Module> mod_, StringView name_) {
			return std::ranges::any_of(
				mod_.exprs,
				[&](ref<const Expr> e_) { return (e_.kind == ExprKind::eCall || e_.kind == ExprKind::eBuiltin) && e_.name == name_; }
			);
		}

		[[nodiscard]] std::ptrdiff_t writes(ref<const Module> mod_, StringView member_) {
			return std::ranges::count_if(
				mod_.stmts,
				[&](ref<const Stmt> s_) {
					return s_.kind == StmtKind::eAssign && mod_.exprs[s_.lhs.index].kind == ExprKind::eField &&
						mod_.exprs[s_.lhs.index].name == member_;
				}
			);
		}
	}
}
