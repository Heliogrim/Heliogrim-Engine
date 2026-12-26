#include "pch.h"

/**/

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.Loader;
import Engine.Graphics.Material;
import Engine.Graphics.Types;
import std;

using namespace hg;
using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg::engine::graphics::material;
using namespace hg::engine::graphics::loader;
using hg::engine::assets::GraphicsMaterialPrototype;
using hg::engine::assets::MaterialStaticSet;

namespace {
	using InputType = MaterialInputType;
	using InputKind = MaterialInputKind;
	using Float4 = std::array<f32, 4>;

	/* copy of material-v2-design 4.1 */
	constexpr StringView surfaceAsl = R"(
struct SurfaceInput {
	f32vec2 uv; f32vec2 uvDx; f32vec2 uvDy;
	f32vec3 position; f32vec3 positionDx; f32vec3 positionDy;
	f32vec3 normal;
	f32vec4 tangent;
};

struct Surface {
	f32vec3 baseColour; f32vec3 normal; f32vec3 emission;
	f32 occlusion; f32 metallic; f32 reflectance; f32 roughness; f32 opacity;
};

fn materialWord(index: u32) -> u32;
fn sampleMaterial2D(map: u32, uv: f32vec2, dx: f32vec2, dy: f32vec2) -> f32vec4;
fn sampleMaterial2DArray(map: u32, uv: f32vec2, layer: u32, dx: f32vec2, dy: f32vec2) -> f32vec4;
fn sampleMaterialCube(map: u32, direction: f32vec3, dx: f32vec3, dy: f32vec3) -> f32vec4;
fn sampleMaterial3D(map: u32, at: f32vec3, dx: f32vec3, dy: f32vec3) -> f32vec4;

const NO_TEXTURE: u32 = 0xFFFFFFFFu;

@redefine (allow = true)
fn surfaceDefaults() -> Surface {
	let s: Surface;
	s.baseColour = f32vec3(1.0, 1.0, 1.0);
	s.normal = f32vec3(0.0, 0.0, 0.0);
	s.emission = f32vec3(0.0, 0.0, 0.0);
	s.occlusion = 1.0;
	s.metallic = 0.0;
	s.reflectance = 0.5;
	s.roughness = 1.0;
	s.opacity = 1.0;
	return s;
}
)";

	constexpr StringView libAsl = "const LIB_SCALE: f32 = 2.0;\nfn libScale(x: f32) -> f32 { return x * LIB_SCALE; }\n";

	constexpr StringView includeSurface = "#include <material/surface.asl>\n#include <material/inputs.asl>\n";

	constexpr StringView stageBodies = R"(#include <material/surface.asl>
#include <lib.asl>
fn materialWord(index: u32) -> u32 { return index; }
fn sampleMaterial2D(map: u32, uv: f32vec2, dx: f32vec2, dy: f32vec2) -> f32vec4 { return f32vec4(1.0, 1.0, 1.0, 1.0); }
fn sampleMaterial2DArray(map: u32, uv: f32vec2, layer: u32, dx: f32vec2, dy: f32vec2) -> f32vec4 { return f32vec4(1.0, 1.0, 1.0, 1.0); }
fn sampleMaterialCube(map: u32, direction: f32vec3, dx: f32vec3, dy: f32vec3) -> f32vec4 { return f32vec4(1.0, 1.0, 1.0, 1.0); }
fn sampleMaterial3D(map: u32, at: f32vec3, dx: f32vec3, dy: f32vec3) -> f32vec4 { return f32vec4(1.0, 1.0, 1.0, 1.0); }
)";

	constexpr StringView plainBody =
		"fn surface(p: SurfaceInput) -> Surface {\n\tlet s: Surface = surfaceDefaults();\n\treturn s;\n}\n";

	[[nodiscard]] String material(const StringView body_);

	/* `surface` with `opacity_` as the value of its opacity, after the functions `before_` */
	[[nodiscard]] String opacityFrom(const StringView opacity_, const StringView before_ = "");

	[[nodiscard]] smr<GraphicsMaterialPrototype> prototypeOf(Vector<MaterialInput> inputs_ = {}, Vector<MaterialStaticSet> sets_ = {});

	[[nodiscard]] Result<smr<const engine::accel::MaterialFunctionSet>, Diagnostics> setOf(
		ref<const GraphicsMaterialPrototype> prototype_,
		const StringView source_,
		const MaterialFunction function_ = MaterialFunction::eSurface,
		const StringView staticSet_ = ""
	);

	[[nodiscard]] u64 hashOf(ref<const GraphicsMaterialPrototype> prototype_, const StringView source_, const StringView staticSet_ = "");

	/* the set merged behind a stage, toggles resolved; fails the test on any diagnostic */
	[[nodiscard]] Module linked(ref<const Module> set_, const StringView stageExtra_);

	void expectLowers(ref<const Module> mod_);

	void expectRefused(
		ref<const GraphicsMaterialPrototype> prototype_,
		const StringView source_,
		const StringView key_,
		const MaterialFunction function_ = MaterialFunction::eSurface,
		const StringView staticSet_ = ""
	);

	[[nodiscard]] bool calls(ref<const Module> mod_, const StringView name_);

	[[nodiscard]] bool declares(ref<const Module> mod_, const StringView name_);

	[[nodiscard]] Vector<MaterialInput> textured();

	[[nodiscard]] Vector<MaterialInput> coatInputs();

	/* the expressions reachable from the body of the function `name_` */
	[[nodiscard]] Vector<ptr<const Expr>> exprsOf(ref<const Module> mod_, const StringView name_);

	/* the signatures of the functions that the body of `name_` calls */
	[[nodiscard]] Vector<String> calledFrom(ref<const Module> mod_, const StringView name_);

	[[nodiscard]] bool hasLiteral(ref<const Module> mod_, const StringView function_, const f64 value_);
}

namespace hg::test {
	TEST(PrototypeFunctionsTest, PrototypeLinksIntoAStage) {
		const auto source = material(
			"fn surface(p: SurfaceInput) -> Surface {\n"
			"\tlet s: Surface = surfaceDefaults();\n"
			"\ts.baseColour = sampleMaterial2D(input_baseColour(), p.uv, p.uvDx, p.uvDy).xyz;\n"
			"\ts.opacity = sampleMaterial2D(input_opacity(), p.uv, p.uvDx, p.uvDy).x;\n"
			"\treturn s;\n}\n"
		);
		const auto prototype = prototypeOf(textured());

		const auto surface = setOf(*prototype, source);
		ASSERT_TRUE(surface.has_value()) << surface.error().front().message();
		expectLowers(linked(surface.value()->module(), "fn surface(p: SurfaceInput) -> Surface;\nfn main() { let p: SurfaceInput; let s = surface(p); }\n"));

		const auto coverage = setOf(*prototype, source, MaterialFunction::eCoverage);
		ASSERT_TRUE(coverage.has_value()) << coverage.error().front().message();
		expectLowers(linked(coverage.value()->module(), "fn coverage(p: SurfaceInput) -> f32;\nfn main() { let p: SurfaceInput; let a = coverage(p); }\n"));
	}

	TEST(PrototypeFunctionsTest, CoverageDropsColourTexture) {
		const auto source = material(
			"fn surface(p: SurfaceInput) -> Surface {\n"
			"\tlet s: Surface = surfaceDefaults();\n"
			"\ts.baseColour = sampleMaterial2D(input_baseColour(), p.uv, p.uvDx, p.uvDy).xyz;\n"
			"\ts.normal = p.normal;\n"
			"\ts.opacity = sampleMaterial2D(input_opacity(), p.uv, p.uvDx, p.uvDy).x;\n"
			"\treturn s;\n}\n"
		);

		const auto set = setOf(*prototypeOf(textured()), source, MaterialFunction::eCoverage);

		ASSERT_TRUE(set.has_value()) << set.error().front().message();
		const auto& mod = set.value()->module();
		EXPECT_FALSE(calls(mod, "material_input_baseColour"));
		EXPECT_TRUE(calls(mod, "material_input_opacity"));
	}

	TEST(PrototypeFunctionsTest, SharesALibraryWithTheStage) {
		const auto source = material(opacityFrom("libScale(LIB_SCALE)", "#include <lib.asl>\n"));

		const auto set = setOf(*prototypeOf(), source);

		ASSERT_TRUE(set.has_value()) << set.error().front().message();
		EXPECT_TRUE(declares(set.value()->module(), "material_libScale"));
		expectLowers(
			linked(
				set.value()->module(),
				"fn surface(p: SurfaceInput) -> Surface;\nfn main() { let p: SurfaceInput; let s = surface(p); let x = libScale(1.0); }\n"
			)
		);
	}

	TEST(PrototypeFunctionsTest, HelperNamesArePrivate) {
		const auto source = material(
			opacityFrom(
				"outer(1.0) + helper(f32vec2(1.0, 1.0))",
				"fn helper(x: f32) -> f32 { return x * 3.0; }\n"
				"fn helper(x: f32vec2) -> f32 { return x.x; }\n"
				"fn outer(x: f32) -> f32 { return helper(x); }\n"
			)
		);

		const auto set = setOf(*prototypeOf(), source);

		ASSERT_TRUE(set.has_value()) << set.error().front().message();
		const auto mod = linked(
			set.value()->module(),
			"fn helper(x: f32) -> f32 { return x * 5.0; }\n"
			"fn surface(p: SurfaceInput) -> Surface;\n"
			"fn main() { let p: SurfaceInput; let s = surface(p); let x = helper(1.0); }\n"
		);
		EXPECT_TRUE(calls(mod, "helper"));
		EXPECT_TRUE(calls(mod, "material_helper"));
		EXPECT_EQ(std::ranges::count(mod.functions, "helper", &FunctionDecl::name), 1);
		EXPECT_EQ(std::ranges::count(mod.functions, "material_helper", &FunctionDecl::name), 2);
		EXPECT_EQ(calledFrom(mod, "material_outer"), (Vector<String> { "material_helper(f32)" }));
		const auto fromMain = calledFrom(mod, "main");
		EXPECT_TRUE(std::ranges::contains(fromMain, String { "helper(f32)" }));
		EXPECT_FALSE(std::ranges::contains(fromMain, String { "material_helper(f32)" }));
		expectLowers(mod);
	}

	TEST(PrototypeFunctionsTest, SurfaceReplacesAStageDefault) {
		const auto source = material(String { "@redefine (allow = true)\n" } + String { plainBody });

		const auto set = setOf(*prototypeOf(), source);

		ASSERT_TRUE(set.has_value()) << set.error().front().message();
		for (const auto& function : set.value()->module().functions) {
			EXPECT_FALSE(function.redefineAllowed) << function.name;
		}
		const auto mod = linked(
			set.value()->module(),
			"@redefine (allow = true)\n"
			"fn surface(p: SurfaceInput) -> Surface { let s: Surface = surfaceDefaults(); s.opacity = stageOnly(); return s; }\n"
			"fn stageOnly() -> f32 { return 0.0; }\n"
			"fn main() { let p: SurfaceInput; let s = surface(p); }\n"
		);
		EXPECT_FALSE(calls(mod, "stageOnly"));
	}

	TEST(PrototypeFunctionsTest, CoverageWithNormalFails) {
		const String sources[] {
			material(opacityFrom("p.normal.x")),
			material(opacityFrom("p.tangent.w")),
			material(opacityFrom("read(p)", "fn read(q: SurfaceInput) -> f32 { return q.normal.x; }\n")),
			material(opacityFrom("copy(p)", "fn copy(q: SurfaceInput) -> f32 { let r = q; return r.tangent.x; }\n"))
		};

		for (const auto& source : sources) {
			EXPECT_TRUE(setOf(*prototypeOf(), source).has_value()) << source;
			expectRefused(*prototypeOf(), source, "coverage-reads-frame", MaterialFunction::eCoverage);
		}
		const auto passed = material(opacityFrom("read(p)", "fn read(q: SurfaceInput) -> f32 { return q.uv.x; }\n"));
		EXPECT_TRUE(setOf(*prototypeOf(), passed, MaterialFunction::eCoverage).has_value());
	}

	TEST(PrototypeFunctionsTest, StaticSetsGiveTwoModules) {
		const auto source = material(
			opacityFrom(
				"factor()",
				"@when (coat == On) fn factor() -> f32 { return 0.5; }\n"
				"@when (coat == Off) fn factor() -> f32 { return 0.25; }\n"
			)
		);
		const auto prototype = prototypeOf(
			coatInputs(),
			{ { "plain", { { "coat", false } } }, { "coated", { { "coat", true } } } }
		);

		EXPECT_NE(hashOf(*prototype, source, "plain"), hashOf(*prototype, source, "coated"));
		EXPECT_EQ(hashOf(*prototype, source, "coated"), hashOf(*prototype, source, "coated"));
		EXPECT_EQ(hashOf(*prototype, source, ""), hashOf(*prototype, source, "plain"));

		const auto factorIs = [&](ref<const GraphicsMaterialPrototype> of_, const StringView set_, const f64 value_) {
			const auto set = setOf(of_, source, MaterialFunction::eSurface, set_);
			ASSERT_TRUE(set.has_value()) << set.error().front().message();
			EXPECT_TRUE(hasLiteral(set.value()->module(), "material_factor", value_)) << set_;
		};
		factorIs(*prototype, "plain", 0.25);
		factorIs(*prototype, "coated", 0.5);

		auto inputs = coatInputs();
		inputs.front().fallback = true;
		const auto on = prototypeOf(std::move(inputs), { { "off", { { "coat", false } } } });
		factorIs(*on, "", 0.5);
		factorIs(*on, "off", 0.25);
	}

	TEST(PrototypeFunctionsTest, StaticNumberReachesTheModule) {
		const auto source = material(opacityFrom("input_gain"));
		const auto prototype = prototypeOf(
			{ { "gain", InputType::eFloat, InputKind::eStatic, false, Float4 {} } },
			{ { "low", { { "gain", Float4 { 0.25F } } } }, { "high", { { "gain", Float4 { 0.75F } } } } }
		);

		EXPECT_NE(hashOf(*prototype, source, "low"), hashOf(*prototype, source, "high"));

		for (const auto& [name, value] : { std::pair { StringView { "low" }, 0.25 }, std::pair { StringView { "high" }, 0.75 } }) {
			const auto set = setOf(*prototype, source, MaterialFunction::eSurface, name);
			ASSERT_TRUE(set.has_value()) << set.error().front().message();
			const auto& mod = set.value()->module();
			const auto gain = std::ranges::find(mod.constants, "input_gain", &ConstantDecl::name);
			ASSERT_NE(gain, mod.constants.end());
			const auto& literal = mod.exprs[gain->value.index].literal.value;
			ASSERT_TRUE(std::holds_alternative<f64>(literal));
			EXPECT_EQ(std::get<f64>(literal), value) << name;
		}
	}

	TEST(PrototypeFunctionsTest, EqualPrototypesShare) {
		auto first = prototypeOf();
		first->setAssetName("first");
		auto second = prototypeOf();
		second->setAssetName("second");

		EXPECT_EQ(hashOf(*first, material(plainBody)), hashOf(*second, material(plainBody)));
		second->setModule("other.asl");
		EXPECT_EQ(hashOf(*first, material(plainBody)), hashOf(*second, material(plainBody)));
	}

	TEST(PrototypeFunctionsTest, UnknownStaticSetFails) {
		expectRefused(*prototypeOf(), material(plainBody), "static-set-name", MaterialFunction::eSurface, "none");
	}

	TEST(PrototypeFunctionsTest, DoubleStaticSetFails) {
		const auto prototype = prototypeOf({}, { { "a", {} }, { "a", {} } });
		expectRefused(*prototype, material(plainBody), "static-set-name", MaterialFunction::eSurface, "a");
	}

	TEST(PrototypeFunctionsTest, UnknownValueLabelFails) {
		const auto prototype = prototypeOf(coatInputs(), { { "a", { { "nope", true } } } });
		expectRefused(*prototype, material(plainBody), "unknown-value-label", MaterialFunction::eSurface, "a");
	}

	TEST(PrototypeFunctionsTest, InstanceValueFails) {
		const auto prototype = prototypeOf(textured(), { { "a", { { "opacity", 1u } } } });
		expectRefused(*prototype, material(plainBody), "instance-value", MaterialFunction::eSurface, "a");
	}

	TEST(PrototypeFunctionsTest, WrongValueFails) {
		const Vector<MaterialInput> inputs { { "gain", InputType::eFloat, InputKind::eStatic, false, Float4 {} } };
		const MaterialValue values[] {
			true,
			Float4 { std::numeric_limits<f32>::infinity() },
			Float4 { 1.F, 1.F }
		};

		for (const auto& value : values) {
			const auto prototype = prototypeOf(inputs, { { "a", { { "gain", value } } } });
			expectRefused(*prototype, material(plainBody), "wrong-value", MaterialFunction::eSurface, "a");
		}
	}

	TEST(PrototypeFunctionsTest, DoubleValueFails) {
		const auto prototype = prototypeOf(coatInputs(), { { "a", { { "coat", true }, { "coat", false } } } });
		expectRefused(*prototype, material(plainBody), "duplicate-value", MaterialFunction::eSurface, "a");
	}

	TEST(PrototypeFunctionsTest, ForeignToggleFails) {
		const auto source = material(String { "toggle Own : { Off, On } = Off;\n" } + String { plainBody });
		expectRefused(*prototypeOf(), source, "foreign-toggle");

		// without the generated module, nothing refuses a toggle named like a static input
		const auto shadowing = "#include <material/surface.asl>\ntoggle coat : { Off, On } = Off;\n" + opacityFrom(
			"factor()",
			"@when (coat == On) fn factor() -> f32 { return 0.5; }\n"
			"@when (coat == Off) fn factor() -> f32 { return 0.25; }\n"
		);
		const auto prototype = prototypeOf(coatInputs(), { { "coated", { { "coat", true } } } });
		expectRefused(*prototype, shadowing, "foreign-toggle", MaterialFunction::eSurface, "coated");
	}

	TEST(PrototypeFunctionsTest, BodilessFunctionFails) {
		const auto helper = material(opacityFrom("helper(1.0)", "fn helper(x: f32) -> f32;\n"));
		const auto probe = material(opacityFrom("probe(p)", "fn probe(p: SurfaceInput) -> f32;\n"));

		expectRefused(*prototypeOf(), helper, "missing-body");
		expectRefused(*prototypeOf(), probe, "missing-body", MaterialFunction::eCoverage);
	}

	TEST(PrototypeFunctionsTest, BodilessOverloadFails) {
		const auto source = material(
			opacityFrom("helper(1.0)", "fn helper(x: f32) -> f32 { return x; }\nfn helper(x: f32vec2) -> f32;\n")
		);
		expectRefused(*prototypeOf(), source, "missing-body");
	}

	TEST(PrototypeFunctionsTest, ForwardDeclarationIsAccepted) {
		const auto source = material(
			opacityFrom("helper(1.0)", "fn helper(x: f32) -> f32;\n") + "fn helper(x: f32) -> f32 { return x; }\n"
		);

		for (const auto function : { MaterialFunction::eSurface, MaterialFunction::eCoverage }) {
			const auto set = setOf(*prototypeOf(), source, function);
			ASSERT_TRUE(set.has_value()) << set.error().front().message();
			expectLowers(
				linked(
					set.value()->module(),
					function == MaterialFunction::eSurface ?
					"fn surface(p: SurfaceInput) -> Surface;\nfn main() { let p: SurfaceInput; let s = surface(p); }\n" :
					"fn coverage(p: SurfaceInput) -> f32;\nfn main() { let p: SurfaceInput; let a = coverage(p); }\n"
				)
			);
		}
	}

	TEST(PrototypeFunctionsTest, BindingInMaterialFails) {
		const auto source = material(
			String { "@input (mode = bind, id = \"t\", class = texture) texture2d t;\n" } + String { plainBody }
		);
		expectRefused(*prototypeOf(), source, "binding-in-material");
	}

	TEST(PrototypeFunctionsTest, MainInMaterialFails) {
		const auto source = material(String { plainBody } + "fn main() {}\n");
		expectRefused(*prototypeOf(), source, "main-in-material");
	}

	TEST(PrototypeFunctionsTest, MissingSurfaceFails) {
		expectRefused(*prototypeOf(), material("fn other() {}\n"), "wrong-surface");
	}

	TEST(PrototypeFunctionsTest, WrongSurfaceSignatureFails) {
		const auto wrongReturn = material("fn surface(p: SurfaceInput) -> f32 { return 1.0; }\n");
		const auto wrongParam = material("fn surface(x: f32) -> Surface { return surfaceDefaults(); }\n");
		const auto overload = material(String { plainBody } + "fn surface(x: f32) -> f32 { return x; }\n");

		expectRefused(*prototypeOf(), wrongReturn, "wrong-surface");
		expectRefused(*prototypeOf(), wrongParam, "wrong-surface");
		expectRefused(*prototypeOf(), overload, "wrong-surface");
		expectRefused(*prototypeOf(), material("fn surface(p: SurfaceInput) { }\n"), "wrong-surface");

		const auto bodiless = setOf(
			*prototypeOf(),
			material("fn surface(p: SurfaceInput) -> Surface;\nfn surface(x: f32) -> f32 { return x; }\n")
		);
		ASSERT_FALSE(bodiless.has_value());
		EXPECT_TRUE(bodiless.error().front().message().contains("overloaded")) << bodiless.error().front().message();
	}

	TEST(PrototypeFunctionsTest, ReservedNameFails) {
		for (const auto extra : {
			StringView { "fn materialWord(index: u32) -> u32 { return 0u; }\n" },
			StringView { "fn materialWord(x: f32) -> u32 { return 0u; }\n" },
			StringView { "fn coverage(p: SurfaceInput) -> f32 { return 1.0; }\n" }
		}) {
			expectRefused(*prototypeOf(), material(String { plainBody } + String { extra }), "reserved-name");
		}
	}

	TEST(PrototypeFunctionsTest, BodilessReservedNameWithOtherSignatureFails) {
		const auto source = material(String { plainBody } + "fn materialWord(x: f32) -> u32;\n");
		expectRefused(*prototypeOf(), source, "reserved-name");
	}

	TEST(PrototypeFunctionsTest, MutableSurfaceParameterFails) {
		const auto source = material("fn surface(p: &mut SurfaceInput) -> Surface { return surfaceDefaults(); }\n");
		expectRefused(*prototypeOf(), source, "wrong-surface");
	}

	TEST(PrototypeFunctionsTest, OwnSurfaceWithoutOpacityFails) {
		constexpr StringView source =
			"struct SurfaceInput { f32vec2 uv; }\n"
			"struct Surface { f32vec3 baseColour; }\n"
			"fn surface(p: SurfaceInput) -> Surface { let s: Surface; s.baseColour = f32vec3(0.0); return s; }\n";
		expectRefused(*prototypeOf(), source, "unknown-name", MaterialFunction::eCoverage);

		const auto set = setOf(*prototypeOf(), source, MaterialFunction::eCoverage);

		ASSERT_FALSE(set.has_value());
		EXPECT_TRUE(
			std::ranges::any_of(set.error().front().notes(), [](const auto& note_) { return note_.contains("'proto'"); })
		) << set.error().front().message();
	}

	TEST(PrototypeFunctionsTest, SpecConstantFails) {
		const auto own = material("@spec (id = \"own\") const OWN: f32 = 1.0;\n" + String { plainBody });
		const auto included = material("#include <spec.asl>\n" + String { plainBody });

		expectRefused(*prototypeOf(), own, "spec-in-material");
		expectRefused(*prototypeOf(), included, "spec-in-material");
	}

	TEST(PrototypeFunctionsTest, WrongSharedReturnFails) {
		for (const auto extra : {
			StringView { "fn materialWord(index: u32) -> f32;\n" },
			StringView { "fn sampleMaterial3D(map: u32, at: f32vec3, dx: f32vec3, dy: f32vec3) -> f32;\n" }
		}) {
			expectRefused(*prototypeOf(), material(String { plainBody } + String { extra }), "reserved-name");
		}
	}

	TEST(PrototypeFunctionsTest, TwoSurfaceBodiesFail) {
		const auto source = material(String { plainBody } + String { plainBody });

		expectRefused(*prototypeOf(), source, "overlapping-variant-bodies");
		expectRefused(*prototypeOf(), source, "overlapping-variant-bodies", MaterialFunction::eCoverage);
	}

	TEST(PrototypeFunctionsTest, ModuleNameNoteOnlyOnModuleErrors) {
		const auto aliased = [](ref<const Diagnostics> diagnostics_) {
			return std::ranges::any_of(
				diagnostics_.front().notes(),
				[](const auto& note_) { return note_.contains("is called `material`"); }
			);
		};
		const auto early = setOf(*prototypeOf(), material(plainBody), MaterialFunction::eSurface, "none");
		ASSERT_FALSE(early.has_value());
		EXPECT_FALSE(aliased(early.error()));

		const auto parsed = setOf(*prototypeOf(), "fn broken( {\n");
		ASSERT_FALSE(parsed.has_value());
		EXPECT_TRUE(aliased(parsed.error()));

		const auto checked = setOf(*prototypeOf(), material("fn main() {}\n"));
		ASSERT_FALSE(checked.has_value());
		EXPECT_TRUE(aliased(checked.error()));
	}

	TEST(PrototypeFunctionsTest, MissingModuleFails) {
		auto prototype = prototypeOf();
		prototype->setModule("nowhere.asl");
		expectRefused(*prototype, material(plainBody), "missing-module");
		prototype->setModule("");
		expectRefused(*prototype, material(plainBody), "missing-module");
	}

	TEST(PrototypeFunctionsTest, RefusedInputsAreDiagnostics) {
		const auto prototype = prototypeOf({ { "not a name", InputType::eFloat, InputKind::eInstance, false, Float4 {} } });
		expectRefused(*prototype, material(plainBody), "label-not-identifier");
	}

	TEST(PrototypeFunctionsTest, SourceErrorKeepsItsLine) {
		const auto set = setOf(*prototypeOf(), "// a\n// b\nfn broken( {\n");

		ASSERT_FALSE(set.has_value());
		const auto& diagnostic = set.error().front();
		const auto& where = diagnostic.primary();
		ASSERT_TRUE(where.is<engine::diag::SourceSpan>());
		EXPECT_EQ(where.as<engine::diag::SourceSpan>().line, 3u);
		for (const auto* part : { "'proto'", "'proto.asl'" }) {
			EXPECT_TRUE(
				std::ranges::any_of(diagnostic.notes(), [part](const auto& note_) { return note_.contains(part); })
			) << part;
		}
	}
}

/**/

namespace {
	String material(const StringView body_) {
		return String { includeSurface } + String { body_ };
	}

	String opacityFrom(const StringView opacity_, const StringView before_) {
		return String { before_ } + "fn surface(p: SurfaceInput) -> Surface {\n\tlet s: Surface = surfaceDefaults();\n"
			"\ts.opacity = " + String { opacity_ } + ";\n\treturn s;\n}\n";
	}

	smr<GraphicsMaterialPrototype> prototypeOf(Vector<MaterialInput> inputs_, Vector<MaterialStaticSet> sets_) {
		auto prototype = make_smr<GraphicsMaterialPrototype>();
		prototype->setAssetName("proto");
		prototype->setModule("proto.asl");
		prototype->setInputs(std::move(inputs_));
		prototype->setStaticSets(std::move(sets_));
		return prototype;
	}

	Result<smr<const engine::accel::MaterialFunctionSet>, Diagnostics> setOf(
		ref<const GraphicsMaterialPrototype> prototype_,
		const StringView source_,
		const MaterialFunction function_,
		const StringView staticSet_
	) {
		const auto resolve = [&](const StringView name_) -> Opt<String> {
			if (name_ == "proto.asl" || name_ == "other.asl") {
				return String { source_ };
			}

			if (name_ == "material/surface.asl") {
				return String { surfaceAsl };
			}

			if (name_ == "lib.asl") {
				return String { libAsl };
			}

			if (name_ == "spec.asl") {
				return String { "@spec (id = \"lib-spec\") const LIB_SPEC: f32 = 1.0;\n" };
			}

			return None;
		};
		return functionsOf(prototype_, staticSet_, function_, resolve);
	}

	u64 hashOf(ref<const GraphicsMaterialPrototype> prototype_, const StringView source_, const StringView staticSet_) {
		const auto set = setOf(prototype_, source_, MaterialFunction::eSurface, staticSet_);
		EXPECT_TRUE(set.has_value()) << (set.has_value() ? "" : set.error().front().message());
		return set.has_value() ? set.value()->hash() : 0uLL;
	}

	Module linked(ref<const Module> set_, const StringView stageExtra_) {
		const auto resolve = [](const StringView name_) -> Opt<String> {
			if (name_ == "material/surface.asl") {
				return String { surfaceAsl };
			}

			if (name_ == "lib.asl") {
				return String { libAsl };
			}

			return None;
		};
		const auto source = String { stageBodies } + String { stageExtra_ };
		auto stage = parseModule("stage", source, EntryKind::eFragment, resolve);
		EXPECT_TRUE(stage.has_value()) << (stage.has_value() ? "" : stage.error().front().message());
		if (not stage.has_value()) {
			return {};
		}

		const Module* const modules[] { &stage.value(), &set_ };
		auto merged = merge(modules);
		EXPECT_TRUE(merged.has_value()) << (merged.has_value() ? "" : merged.error().front().message());
		if (not merged.has_value()) {
			return {};
		}

		auto resolved = resolveToggles(merged.value(), {});
		EXPECT_TRUE(resolved.has_value());
		return resolved.has_value() ? std::move(resolved).value() : Module {};
	}

	void expectLowers(ref<const Module> mod_) {
		auto lowered = lowerReferences(mod_);
		ASSERT_TRUE(lowered.has_value()) << lowered.error().front().message();
		auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
		layout.specConstants = assignSpecConstants(lowered->constants);
		const auto result = spirv::emit(*lowered, layout, Tier::eDev);
		for (const auto& diagnostic : result.diagnostics) {
			ADD_FAILURE() << diagnostic.message();
		}
		EXPECT_FALSE(result.words.empty());
	}

	void expectRefused(
		ref<const GraphicsMaterialPrototype> prototype_,
		const StringView source_,
		const StringView key_,
		const MaterialFunction function_,
		const StringView staticSet_
	) {
		const auto set = setOf(prototype_, source_, function_, staticSet_);

		ASSERT_FALSE(set.has_value()) << key_;
		const auto& diagnostic = set.error().front();
		ASSERT_NE(diagnostic.code(), nullptr);
		EXPECT_EQ(diagnostic.code()->key, key_) << diagnostic.message();
		EXPECT_TRUE(
			std::ranges::any_of(diagnostic.notes(), [](const auto& note_) { return note_.contains("'proto'"); })
		) << key_;
	}

	bool calls(ref<const Module> mod_, const StringView name_) {
		return std::ranges::any_of(
			mod_.exprs,
			[&](ref<const Expr> expr_) {
				return expr_.kind == ExprKind::eCall && StringView { expr_.name } == name_;
			}
		);
	}

	bool declares(ref<const Module> mod_, const StringView name_) {
		return std::ranges::any_of(
			mod_.functions,
			[&](ref<const FunctionDecl> function_) {
				return StringView { function_.name } == name_;
			}
		);
	}

	Vector<MaterialInput> textured() {
		return {
			{ "baseColour", InputType::eTexture2D, InputKind::eInstance, false, Guid {} },
			{ "opacity", InputType::eTexture2D, InputKind::eInstance, false, Guid {} }
		};
	}

	Vector<MaterialInput> coatInputs() {
		return { { "coat", InputType::eBool, InputKind::eStatic, false, false } };
	}

	Vector<ptr<const Expr>> exprsOf(ref<const Module> mod_, const StringView name_) {
		Vector<ptr<const Expr>> found {};
		const auto expr = [&](this const auto& self_, const ExprRef at_) -> void {
			if (at_.index >= mod_.exprs.size()) {
				return;
			}

			const auto& node = mod_.exprs[at_.index];
			found.emplace_back(&node);
			for (const auto operand : node.operands) {
				self_(operand);
			}
		};
		const auto stmt = [&](this const auto& self_, const StmtRef at_) -> void {
			const auto& node = mod_.stmts[at_.index];
			expr(node.lhs);
			expr(node.rhs);
			for (const auto child : node.children) {
				self_(child);
			}
		};
		for (const auto& function : mod_.functions) {
			if (StringView { function.name } == name_ && function.body.has_value()) {
				stmt(function.body->root);
			}
		}
		return found;
	}

	Vector<String> calledFrom(ref<const Module> mod_, const StringView name_) {
		Vector<String> targets {};
		for (const auto* expr : exprsOf(mod_, name_)) {
			if (expr->kind == ExprKind::eCall) {
				targets.emplace_back(
					expr->function.index < mod_.functions.size() ?
					signatureOf(mod_, mod_.functions[expr->function.index]) :
					expr->name + " (unresolved)"
				);
			}
		}
		return targets;
	}

	bool hasLiteral(ref<const Module> mod_, const StringView function_, const f64 value_) {
		return std::ranges::any_of(
			exprsOf(mod_, function_),
			[&](const ptr<const Expr> expr_) {
				return expr_->kind == ExprKind::eLiteral && expr_->literal.value == decltype(expr_->literal.value) { value_ };
			}
		);
	}
}
