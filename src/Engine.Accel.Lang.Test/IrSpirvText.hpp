#pragma once

#include <gtest/gtest.h>
#include <spirv-tools/libspirv.hpp>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import std;
#endif

namespace AccelLang {
	struct SpirvText {
		hg::engine::accel::lang::ir::Diagnostics diagnostics;
		/* disassembly of the validated module; empty when there are diagnostics */
		hg::String text;
		/* what the emitter returned beside its diagnostics; empty when it did not get that far */
		hg::engine::accel::lang::ir::spirv::EmitResult result {};
	};

	/* lowers references, lays out and emits at `tier_`; a parsed module goes in */
	[[nodiscard]] inline SpirvText spirvAt(
		hg::ref<const hg::engine::accel::lang::ir::Module> parsed_,
		const hg::engine::accel::lang::ir::Tier tier_
	) {
		using namespace hg::engine::accel::lang::ir;
		auto lowered = lowerReferences(parsed_);
		if (not lowered.has_value()) {
			return SpirvText { std::move(lowered).error(), {} };
		}

		auto layout = assignLayout(computeInterface(*lowered), lowered->types, {});
		layout.specConstants = assignSpecConstants(lowered->constants);
		auto res = spirv::emit(*lowered, layout, tier_);
		if (not res.diagnostics.empty()) {
			return SpirvText { std::move(res.diagnostics), {} };
		}

		spvtools::SpirvTools tools { SPV_ENV_VULKAN_1_3 };
		std::string text {};
		EXPECT_TRUE(tools.Disassemble(res.words, &text, SPV_BINARY_TO_TEXT_OPTION_NO_HEADER | SPV_BINARY_TO_TEXT_OPTION_FRIENDLY_NAMES));
		return SpirvText { {}, hg::String { text }, std::move(res) };
	}

	/* emits at the Dev tier (which validates) */
	[[nodiscard]] inline SpirvText spirvOf(hg::ref<const hg::engine::accel::lang::ir::Module> parsed_) {
		return spirvAt(parsed_, hg::engine::accel::lang::ir::Tier::eDev);
	}

	/* disassembly of a module that must emit cleanly */
	[[nodiscard]] inline hg::String spirvTextOf(hg::ref<const hg::engine::accel::lang::ir::Module> parsed_) {
		auto out = spirvOf(parsed_);
		for (const auto& diagnostic : out.diagnostics) {
			ADD_FAILURE() << diagnostic.message();
		}
		EXPECT_FALSE(out.text.empty());
		return std::move(out.text);
	}

	/* one function that returns a struct, shared by the typecheck, lowering and emit tests */
	inline constexpr auto structReturnSource = "struct Surface { f32vec3 base; f32 opacity; f32 rough; };\n"
		"fn surface(uv: f32vec2) -> Surface {\n"
		"\tlet s: Surface;\n"
		"\ts.base = f32vec3(uv, 0.0);\n"
		"\ts.opacity = uv.x;\n"
		"\ts.rough = uv.y;\n"
		"\treturn s;\n"
		"}\n"
		"@input (mode = forward, id = \"uv\") f32vec2 uv;\n"
		"@output (mode = forward, id = \"color\") f32vec3 color;\n"
		"fn main() {\n"
		"\tlet surf = surface(uv);\n"
		"\tcolor = surf.base * surf.opacity + f32vec3(surf.rough);\n"
		"}\n";

	/* text of the function `name_` from its OpFunction to its OpFunctionEnd */
	[[nodiscard]] inline hg::String functionText(hg::ref<const hg::String> text_, hg::StringView name_) {
		const auto begin = text_.find(hg::String { "%" } + hg::String { name_ } + " = OpFunction ");
		if (begin == hg::String::npos) {
			return {};
		}

		return text_.substr(begin, text_.find("OpFunctionEnd", begin) - begin);
	}

	/* result id of the first instruction starting with `instruction_`; "<missing>" matches nothing */
	[[nodiscard]] inline hg::String resultOf(hg::ref<const hg::String> text_, hg::ref<const hg::String> instruction_) {
		const auto at = text_.find(" = " + instruction_);
		if (at == hg::String::npos) {
			return "<missing>";
		}

		const auto begin = text_.rfind('\n', at) + 1uz;
		return text_.substr(begin, at - begin);
	}

	/* matches of `needle_` that do not overlap */
	[[nodiscard]] inline std::size_t countOf(const hg::StringView text_, const hg::StringView needle_) {
		auto count = std::size_t {};
		for (auto at = text_.find(needle_); at != hg::StringView::npos; at = text_.find(needle_, at + needle_.size())) {
			++count;
		}
		return count;
	}

	/* every member value of `structReturnSource` flows from uv through the returned struct into color */
	inline void expectStructReturnFlow(hg::ref<const hg::String> text_) {
		const auto surface = functionText(text_, "surface");
		const auto param = resultOf(surface, "OpVariable %_ptr_Function_v2float Function\n");
		EXPECT_TRUE(surface.contains("OpStore " + param + " %uv_0\n")) << text_;

		const auto load = resultOf(surface, "OpLoad %Surface %s\n");
		EXPECT_TRUE(surface.contains("OpReturnValue " + load + "\n")) << text_;
		const auto loadAt = surface.find(load + " = OpLoad ");

		const auto expectMemberStore = [&](hg::ref<const hg::String> chain_, hg::ref<const hg::String> value_) {
			const auto member = resultOf(surface, "OpAccessChain " + chain_ + "\n");
			const auto storeAt = surface.find("OpStore " + member + " " + value_ + "\n");
			EXPECT_NE(storeAt, hg::String::npos) << chain_ << " <- " << value_ << "\n" << text_;
			EXPECT_LT(storeAt, loadAt) << chain_ << "\n" << text_;
		};
		const auto uvComponent = [&](hg::ref<const hg::String> index_) {
			const auto chain = resultOf(surface, "OpAccessChain %_ptr_Function_float " + param + " " + index_ + "\n");
			return resultOf(surface, "OpLoad %float " + chain + "\n");
		};
		expectMemberStore("%_ptr_Function_v3float %s %uint_0", resultOf(surface, "OpCompositeConstruct %v3float "));
		expectMemberStore("%_ptr_Function_float %s %uint_1", uvComponent("%uint_0"));
		expectMemberStore("%_ptr_Function_float %s %uint_2", uvComponent("%uint_1"));

		const auto main = functionText(text_, "main");
		const auto call = resultOf(main, "OpFunctionCall %Surface %surface ");
		const auto stored = main.find("OpStore %surf " + call + "\n");
		EXPECT_NE(stored, hg::String::npos) << text_;

		const auto member = [&](hg::ref<const hg::String> type_, hg::ref<const hg::String> index_) {
			const auto chain = resultOf(main, "OpAccessChain %_ptr_Function_" + type_ + " %surf " + index_ + "\n");
			const auto value = resultOf(main, "OpLoad %" + type_ + " " + chain + "\n");
			EXPECT_LT(stored, main.find(value + " = OpLoad ")) << index_ << "\n" << text_;
			return value;
		};
		const auto base = member("v3float", "%uint_0");
		const auto opacity = member("float", "%uint_1");
		const auto rough = member("float", "%uint_2");
		const auto scaled = resultOf(main, "OpVectorTimesScalar %v3float " + base + " " + opacity + "\n");
		const auto splat = resultOf(main, "OpCompositeConstruct %v3float " + rough + " " + rough + " " + rough + "\n");
		const auto sum = resultOf(main, "OpFAdd %v3float " + scaled + " " + splat + "\n");
		EXPECT_TRUE(main.contains("OpStore %color " + sum + "\n")) << text_;
	}
}
