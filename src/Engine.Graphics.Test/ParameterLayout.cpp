#include "pch.h"

/**/

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics.Material;
import Engine.Graphics.Types;
import std;

using namespace hg;
using namespace hg::engine::graphics::material;

namespace ir = hg::engine::accel::lang::ir;

namespace {
	using Type = MaterialInputType;
	using Kind = MaterialInputKind;
	using Float4 = std::array<f32, 4>;

	[[nodiscard]] MaterialInput instance(String label_, const Type type_);

	[[nodiscard]] MaterialInput fixed(String label_, const Type type_, MaterialValue fallback_);

	[[nodiscard]] Vector<MaterialInput> packed();

	[[nodiscard]] String textOf(ref<const Vector<MaterialInput>> inputs_, const std::span<const MaterialNamedValue> statics_ = {});

	[[nodiscard]] ir::Module parse(ref<const String> text_);

	[[nodiscard]] f32 evaluate(ref<const ir::Module> mod_, const u32 expr_);

	void expectConstant(ref<const ir::Module> mod_, const StringView name_, const std::initializer_list<f32> expected_);

	void expectRefused(ref<const Vector<MaterialInput>> inputs_, const StringView key_, const StringView label_);
}

namespace hg::test {
	TEST(ParameterLayoutTest, StartsAfterSummary) {
		const Vector<MaterialInput> inputs { instance("a", Type::eFloat) };
		const auto layout = layoutOf(inputs);

		ASSERT_TRUE(layout.has_value());
		ASSERT_EQ(layout.value().offsets.size(), 1uz);
		EXPECT_EQ(layout.value().offsets[0], 16u);
		EXPECT_EQ(layout.value().size, 32u);
	}

	TEST(ParameterLayoutTest, NoInputsIsSummaryOnly) {
		const auto layout = layoutOf({});

		ASSERT_TRUE(layout.has_value());
		EXPECT_TRUE(layout.value().offsets.empty());
		EXPECT_EQ(layout.value().size, 16u);
	}

	TEST(ParameterLayoutTest, NoOverlap) {
		const auto layout = layoutOf(packed());

		ASSERT_TRUE(layout.has_value());
		const auto& offsets = layout.value().offsets;
		ASSERT_EQ(offsets.size(), 4uz);
		EXPECT_EQ(offsets[0], 16u);
		EXPECT_EQ(offsets[1], 28u);
		EXPECT_EQ(offsets[2], 32u);
		EXPECT_EQ(offsets[3], 40u);
		EXPECT_EQ(layout.value().size, 48u);
	}

	TEST(ParameterLayoutTest, StaticInputsHaveNoOffset) {
		const Vector<MaterialInput> inputs {
			fixed("s", Type::eFloat, Float4 { 1.F }),
			instance("a", Type::eFloat),
			fixed("t", Type::eBool, true)
		};
		const auto layout = layoutOf(inputs);

		ASSERT_TRUE(layout.has_value());
		ASSERT_EQ(layout.value().offsets.size(), 1uz);
		EXPECT_EQ(layout.value().offsets[0], 16u);
	}

	TEST(ParameterLayoutTest, OverridableStaticFails) {
		auto input = fixed("tint", Type::eFloat, Float4 {});
		input.overridable = true;
		expectRefused({ input }, "overridable-static", "tint");
	}

	TEST(ParameterLayoutTest, StaticTextureFails) {
		expectRefused({ fixed("albedo", Type::eTexture2D, Guid {}) }, "static-texture", "albedo");
	}

	TEST(ParameterLayoutTest, InstanceBoolFails) {
		auto input = fixed("flag", Type::eBool, false);
		input.kind = Kind::eInstance;
		expectRefused({ input }, "instance-bool", "flag");
	}

	TEST(ParameterLayoutTest, DuplicateLabelFails) {
		expectRefused({ instance("twice", Type::eFloat), instance("twice", Type::eVec2) }, "duplicate-label", "twice");
	}

	TEST(ParameterLayoutTest, LabelMustBeIdentifier) {
		expectRefused({ instance("base colour", Type::eVec3) }, "label-not-identifier", "base colour");
		expectRefused({ instance("1st", Type::eVec3) }, "label-not-identifier", "1st");
		expectRefused({ instance("", Type::eVec3) }, "label-not-identifier", "''");
	}

	TEST(ParameterLayoutTest, FallbackOfWrongTypeFails) {
		auto input = instance("rough", Type::eFloat);
		input.fallback = u32 { 1u };
		expectRefused({ input }, "wrong-fallback", "rough");

		input.fallback = Float4 { std::numeric_limits<f32>::infinity() };
		expectRefused({ input }, "wrong-fallback", "rough");

		input.fallback = Float4 { .5F, 7.F, 7.F, 7.F };
		expectRefused({ input }, "wrong-fallback", "rough");

		expectRefused({ fixed("flag", Type::eBool, Float4 {}) }, "wrong-fallback", "flag");

		auto count = instance("count", Type::eUint);
		count.fallback = Float4 {};
		expectRefused({ count }, "wrong-fallback", "count");

		auto tint = instance("tint", Type::eVec3);
		tint.fallback = u32 {};
		expectRefused({ tint }, "wrong-fallback", "tint");

		auto albedo = instance("albedo", Type::eTexture2D);
		albedo.fallback = Float4 {};
		expectRefused({ albedo }, "wrong-fallback", "albedo");
	}

	TEST(ParameterLayoutTest, AllBadInputsAreReported) {
		const auto layout = layoutOf(Vector<MaterialInput> { instance("a b", Type::eFloat), instance("c d", Type::eFloat) });

		ASSERT_FALSE(layout.has_value());
		EXPECT_EQ(layout.error().size(), 2uz);

		auto twice = instance("e f", Type::eFloat);
		twice.fallback = u32 {};
		const auto both = layoutOf(Vector<MaterialInput> { twice });

		ASSERT_FALSE(both.has_value());
		ASSERT_EQ(both.error().size(), 2uz);
		EXPECT_EQ(both.error()[0].code()->key, StringView { "label-not-identifier" });
		EXPECT_EQ(both.error()[1].code()->key, StringView { "wrong-fallback" });
	}

	TEST(ParameterLayoutTest, InputSourceParses) {
		auto inputs = packed();
		inputs.push_back(fixed("Shadows", Type::eBool, false));
		inputs.push_back(fixed("gain", Type::eFloat, Float4 { 2.F }));

		const auto mod = parse(textOf(inputs));
		ASSERT_EQ(mod.toggles.size(), 1uz);
		EXPECT_EQ(mod.toggles[0].name, "Shadows");
		EXPECT_EQ(mod.toggles[0].defaultValue, "Off");

		const Vector<MaterialNamedValue> statics { MaterialNamedValue { "Shadows", true } };
		const auto overridden = parse(textOf(inputs, statics));
		ASSERT_EQ(overridden.toggles.size(), 1uz);
		EXPECT_EQ(overridden.toggles[0].defaultValue, "On");
	}

	TEST(ParameterLayoutTest, EveryInstanceTypeParses) {
		const Vector<MaterialInput> inputs {
			instance("a", Type::eFloat),
			instance("b", Type::eVec2),
			instance("c", Type::eVec3),
			instance("d", Type::eVec4),
			instance("e", Type::eUint),
			instance("f", Type::eTexture2D),
			instance("g", Type::eTexture2DArray),
			instance("h", Type::eTextureCube),
			instance("i", Type::eTexture3D)
		};
		const auto text = textOf(inputs);
		for (const auto& input : inputs) {
			EXPECT_NE(text.find(std::format("fn input_{}()", input.label)), String::npos) << input.label;
		}
		static_cast<void>(parse(text));
	}

	TEST(ParameterLayoutTest, StaticNumberIsAConstant) {
		const Vector<MaterialInput> inputs { fixed("gain", Type::eFloat, Float4 { 2.F }), fixed("count", Type::eUint, u32 { 1u }) };
		const Vector<MaterialNamedValue> statics {
			MaterialNamedValue { "gain", Float4 { 0.25F } },
			MaterialNamedValue { "count", u32 { 7u } }
		};
		const auto text = textOf(inputs, statics);

		EXPECT_NE(text.find("const input_gain: f32 = 0.25;"), String::npos) << text;
		EXPECT_NE(text.find("const input_count: u32 = 7u;"), String::npos) << text;
		EXPECT_EQ(text.find("materialWord("), text.find("materialWord(index")) << text;
		EXPECT_EQ(text.rfind("materialWord("), text.find("materialWord(")) << text;
	}

	TEST(ParameterLayoutTest, StaticNumbersKeepTheirBits) {
		const Vector<MaterialInput> inputs {
			fixed("one", Type::eFloat, Float4 { 1.F }),
			fixed("negative", Type::eFloat, Float4 { -.5F }),
			fixed("tenth", Type::eFloat, Float4 { .1F }),
			fixed("tiny", Type::eFloat, Float4 { 1e-30F }),
			fixed("huge", Type::eFloat, Float4 { std::numeric_limits<f32>::max() }),
			fixed("pair", Type::eVec2, Float4 { -0.F, 3.F }),
			fixed("triple", Type::eVec3, Float4 { .1F, -2.F, 1e-30F }),
			fixed("quad", Type::eVec4, Float4 { 1.F, 2.F, 3.F, 4.F }),
			fixed("count", Type::eUint, u32 { 4000000000u }),
			fixed("denormal", Type::eFloat, Float4 { std::numeric_limits<f32>::denorm_min() })
		};
		const auto text = textOf(inputs);
		const auto mod = parse(text);

		expectConstant(mod, "input_one", { 1.F });
		expectConstant(mod, "input_negative", { -.5F });
		expectConstant(mod, "input_tenth", { .1F });
		expectConstant(mod, "input_tiny", { 1e-30F });
		expectConstant(mod, "input_huge", { std::numeric_limits<f32>::max() });
		expectConstant(mod, "input_pair", { -0.F, 3.F });
		expectConstant(mod, "input_triple", { .1F, -2.F, 1e-30F });
		expectConstant(mod, "input_quad", { 1.F, 2.F, 3.F, 4.F });
		expectConstant(mod, "input_denormal", { std::numeric_limits<f32>::denorm_min() });
		EXPECT_NE(text.find("const input_count: u32 = 4000000000u;"), String::npos) << text;
	}

	TEST(ParameterLayoutTest, TextReadsTheLaidOutWords) {
		const Vector<MaterialInput> inputs {
			fixed("first", Type::eFloat, Float4 { 1.F }),
			instance("a", Type::eVec3),
			fixed("between", Type::eVec2, Float4 {}),
			instance("b", Type::eFloat),
			instance("c", Type::eVec2),
			instance("d", Type::eTexture2D),
			instance("e", Type::eVec4),
			instance("f", Type::eUint),
			instance("g", Type::eTexture2DArray),
			instance("h", Type::eTextureCube),
			instance("i", Type::eTexture3D)
		};
		struct Accessor {
			StringView label;
			StringView type;
			u32 word;
			u32 components;
		};
		constexpr std::array<Accessor, 9> expected { {
			{ "a", "f32vec3", 4u, 3u },
			{ "b", "f32", 7u, 1u },
			{ "c", "f32vec2", 8u, 2u },
			{ "d", "u32", 10u, 1u },
			{ "e", "f32vec4", 11u, 4u },
			{ "f", "u32", 15u, 1u },
			{ "g", "u32", 16u, 1u },
			{ "h", "u32", 17u, 1u },
			{ "i", "u32", 18u, 1u }
		} };
		const auto layout = layoutOf(inputs);
		ASSERT_TRUE(layout.has_value());
		ASSERT_EQ(layout.value().offsets.size(), expected.size());
		const auto text = textOf(inputs);
		static_cast<void>(parse(text));

		for (const auto [offset, entry] : std::views::zip(layout.value().offsets, expected)) {
			EXPECT_EQ(offset, entry.word * 4u) << entry.label;

			const auto begin = text.find(std::format("fn input_{}()", entry.label));
			ASSERT_NE(begin, String::npos) << text;
			const auto accessor = StringView { text }.substr(begin, text.find('}', begin) - begin);
			EXPECT_TRUE(accessor.starts_with(std::format("fn input_{}() -> {} {{", entry.label, entry.type))) << accessor;

			auto at = 0uz;
			for (auto component = 0u; component < entry.components; ++component) {
				const auto word = std::format("materialWord({}u)", entry.word + component);
				const auto next = accessor.find("materialWord(", at);
				ASSERT_NE(next, StringView::npos) << accessor;
				EXPECT_EQ(accessor.substr(next, word.size()), word) << accessor;
				at = next + 1uz;
			}
			EXPECT_EQ(accessor.find("materialWord(", at), StringView::npos) << accessor;
		}
	}
}

/**/

namespace {
	MaterialInput instance(String label_, const Type type_) {
		MaterialValue fallback { Float4 {} };
		if (type_ == Type::eUint) {
			fallback = u32 {};
		} else if (type_ >= Type::eTexture2D) {
			fallback = Guid {};
		}
		return MaterialInput { std::move(label_), type_, Kind::eInstance, false, fallback };
	}

	MaterialInput fixed(String label_, const Type type_, MaterialValue fallback_) {
		return MaterialInput { std::move(label_), type_, Kind::eStatic, false, fallback_ };
	}

	Vector<MaterialInput> packed() {
		return {
			instance("a", Type::eVec3),
			instance("b", Type::eFloat),
			instance("c", Type::eVec2),
			instance("d", Type::eTexture2D)
		};
	}

	String textOf(ref<const Vector<MaterialInput>> inputs_, const std::span<const MaterialNamedValue> statics_) {
		const auto layout = layoutOf(inputs_);
		EXPECT_TRUE(layout.has_value());
		return layout.has_value() ? inputSource(inputs_, layout.value(), statics_) : String {};
	}

	ir::Module parse(ref<const String> text_) {
		auto result = ir::parseModule(
			"material/inputs.asl",
			// The template defines `materialWord` and `main`
			text_ + "fn main() {}\n",
			ir::EntryKind::eFragment,
			ir::ModuleResolver { [](StringView) -> Opt<String> { return None; } }
		);
		if (not result.has_value()) {
			for (const auto& diagnostic : result.error()) {
				ADD_FAILURE() << diagnostic.message() << "\n" << text_;
			}
			return {};
		}

		EXPECT_TRUE(result.value().warnings.empty()) << text_;
		return std::move(result.value());
	}

	f32 evaluate(ref<const ir::Module> mod_, const u32 expr_) {
		const auto& expr = mod_.exprs[expr_];
		if (expr.kind == ir::ExprKind::eUnary) {
			EXPECT_EQ(expr.op, ir::Op::eNeg);
			return -evaluate(mod_, expr.operands[0].index);
		}

		EXPECT_EQ(expr.kind, ir::ExprKind::eLiteral);
		return static_cast<f32>(std::get<f64>(expr.literal.value));
	}

	void expectConstant(ref<const ir::Module> mod_, const StringView name_, const std::initializer_list<f32> expected_) {
		const auto it = std::ranges::find(mod_.constants, name_, &ir::ConstantDecl::name);
		ASSERT_NE(it, mod_.constants.end()) << name_;

		const auto& value = mod_.exprs[it->value.index];
		if (expected_.size() == 1uz) {
			EXPECT_EQ(std::bit_cast<u32>(evaluate(mod_, it->value.index)), std::bit_cast<u32>(*expected_.begin())) << name_;
			return;
		}

		ASSERT_EQ(value.operands.size(), expected_.size()) << name_;
		for (const auto [operand, expected] : std::views::zip(value.operands, expected_)) {
			EXPECT_EQ(std::bit_cast<u32>(evaluate(mod_, operand.index)), std::bit_cast<u32>(expected)) << name_;
		}
	}

	void expectRefused(ref<const Vector<MaterialInput>> inputs_, const StringView key_, const StringView label_) {
		const auto layout = layoutOf(inputs_);

		ASSERT_FALSE(layout.has_value()) << key_;
		ASSERT_EQ(layout.error().size(), 1uz) << key_;
		const auto& diagnostic = layout.error()[0];
		ASSERT_NE(diagnostic.code(), nullptr);
		EXPECT_EQ(diagnostic.code()->key, key_);
		EXPECT_NE(diagnostic.message().find(label_), String::npos) << diagnostic.message();
	}
}
