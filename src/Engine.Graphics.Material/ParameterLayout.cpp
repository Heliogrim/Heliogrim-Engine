#include "ParameterLayout.hpp"

#include "Diagnostic/Codes.hpp"

import std;

using namespace hg::engine::graphics::material;
using namespace hg;

namespace {
	/* The summary record at the start of every block */
	constexpr u32 summarySize = 16u;
	constexpr u32 blockAlignment = 16u;

	struct Shape {
		u32 components;
		StringView aslType;
	};

	[[nodiscard]] Shape shapeOf(const MaterialInputType type_) noexcept;

	[[nodiscard]] bool isTexture(const MaterialInputType type_) noexcept;

	[[nodiscard]] bool isIdentifier(const StringView label_) noexcept;

	[[nodiscard]] bool fits(ref<const MaterialValue> value_, const MaterialInputType type_) noexcept;

	/* `scalar_(i)` as is for one component, else as the arguments of a `type_` constructor */
	template <typename Fn_>
	[[nodiscard]] String construct(const MaterialInputType type_, Fn_&& scalar_);

	[[nodiscard]] String literalOf(const f32 value_);
}

Result<ParameterLayout, engine::diag::Diagnostics> hg::engine::graphics::material::layoutOf(const std::span<const MaterialInput> inputs_) {

	ParameterLayout layout { {}, summarySize };
	engine::diag::Diagnostics diagnostics {};

	for (auto it = inputs_.begin(); it != inputs_.end(); ++it) {
		const auto& input = *it;
		const auto refuse = [&](ref<const engine::diag::DiagnosticCodeInfo> code_, const StringView reason_) {
			diagnostics.emplace_back(
				engine::diag::Diagnostic::error(code_, std::format("material input '{}': {}", input.label, reason_))
			);
		};

		if (not isIdentifier(input.label)) {
			refuse(codes::mat("label-not-identifier"), "the label is not an identifier");
		}
		if (std::ranges::find(inputs_.begin(), it, input.label, &MaterialInput::label) != it) {
			refuse(codes::mat("duplicate-label"), "the label is used twice");
		}
		if (input.kind == MaterialInputKind::eStatic && input.overridable) {
			refuse(codes::mat("overridable-static"), "a static input cannot be overridable");
		}
		if (input.kind == MaterialInputKind::eStatic && isTexture(input.type)) {
			refuse(codes::mat("static-texture"), "a texture cannot be a static input");
		}
		if (input.kind == MaterialInputKind::eInstance && input.type == MaterialInputType::eBool) {
			refuse(codes::mat("instance-bool"), "a bool cannot be an instance input");
		}
		if (not fits(input.fallback, input.type)) {
			refuse(codes::mat("wrong-fallback"), "the fallback does not fit the type");
		}

		if (input.kind == MaterialInputKind::eInstance) {
			layout.offsets.push_back(layout.size);
			layout.size += shapeOf(input.type).components * static_cast<u32>(sizeof(u32));
		}
	}

	if (not diagnostics.empty()) {
		return Unexpected { std::move(diagnostics) };
	}

	layout.size = (layout.size + blockAlignment - 1u) & ~(blockAlignment - 1u);
	return layout;
}

String hg::engine::graphics::material::inputSource(
	const std::span<const MaterialInput> inputs_,
	ref<const ParameterLayout> layout_,
	const std::span<const MaterialNamedValue> statics_
) {

	String text { "fn materialWord(index: u32) -> u32;\n" };
	auto offset = layout_.offsets.begin();

	for (const auto& input : inputs_) {
		const auto type = shapeOf(input.type).aslType;

		if (input.kind == MaterialInputKind::eInstance) {
			const auto first = *offset++ / static_cast<u32>(sizeof(u32));
			const auto isFloat = type.starts_with('f');
			const auto value = construct(
				input.type,
				[&](const u32 component_) {
					const auto word = std::format("materialWord({}u)", first + component_);
					return isFloat ? std::format("bitcast<f32>({})", word) : word;
				}
			);
			text += std::format("fn input_{}() -> {} {{ return {}; }}\n", input.label, type, value);
			continue;
		}

		const auto given = std::ranges::find(statics_, input.label, &MaterialNamedValue::label);
		const auto& value = given != statics_.end() ? given->value : input.fallback;

		if (input.type == MaterialInputType::eBool) {
			text += std::format("toggle {} : {{ Off, On }} = {};\n", input.label, value.as<bool>() ? "On" : "Off");
			continue;
		}

		const auto literal = input.type == MaterialInputType::eUint ?
			std::format("{}u", value.as<u32>()) :
			construct(
				input.type,
				[&](const u32 component_) {
					return literalOf(value.as<std::array<f32, 4>>()[component_]);
				}
			);
		text += std::format("const input_{}: {} = {};\n", input.label, type, literal);
	}

	return text;
}

/**/

namespace {
	Shape shapeOf(const MaterialInputType type_) noexcept {
		// No `default`, so that the compiler reports a new type
		switch (type_) {
			case MaterialInputType::eBool: return { 1u, "bool" };
			case MaterialInputType::eFloat: return { 1u, "f32" };
			case MaterialInputType::eVec2: return { 2u, "f32vec2" };
			case MaterialInputType::eVec3: return { 3u, "f32vec3" };
			case MaterialInputType::eVec4: return { 4u, "f32vec4" };
			case MaterialInputType::eUint:
			case MaterialInputType::eTexture2D:
			case MaterialInputType::eTexture2DArray:
			case MaterialInputType::eTextureCube:
			case MaterialInputType::eTexture3D: return { 1u, "u32" };
		}
		std::unreachable();
	}

	bool isTexture(const MaterialInputType type_) noexcept {
		return type_ >= MaterialInputType::eTexture2D;
	}

	bool isIdentifier(const StringView label_) noexcept {
		constexpr auto isHead = [](const char c_) {
			return c_ == '_' || (c_ >= 'a' && c_ <= 'z') || (c_ >= 'A' && c_ <= 'Z');
		};
		return not label_.empty() && isHead(label_.front()) && std::ranges::all_of(
			label_,
			[&](const char c_) {
				return isHead(c_) || (c_ >= '0' && c_ <= '9');
			}
		);
	}

	bool fits(ref<const MaterialValue> value_, const MaterialInputType type_) noexcept {
		if (type_ == MaterialInputType::eBool) {
			return value_.is<bool>();
		}

		if (type_ == MaterialInputType::eUint) {
			return value_.is<u32>();
		}

		if (isTexture(type_)) {
			return value_.is<Guid>();
		}

		if (not value_.is<std::array<f32, 4>>()) {
			return false;
		}

		const auto& components = value_.as<std::array<f32, 4>>();
		const auto used = shapeOf(type_).components;
		// ASL has no literal for a value that is not finite
		return std::ranges::all_of(
			components,
			[](const f32 component_) {
				return std::isfinite(component_);
			}
		) && std::ranges::all_of(
			components | std::views::drop(used),
			[](const f32 component_) {
				return component_ == 0.F;
			}
		);
	}

	template <typename Fn_>
	String construct(const MaterialInputType type_, Fn_&& scalar_) {
		const auto [count, aslType] = shapeOf(type_);
		if (count == 1u) {
			return scalar_(0u);
		}

		String result { aslType };
		for (auto i = 0u; i < count; ++i) {
			result += i == 0u ? "(" : ", ";
			result += scalar_(i);
		}
		result += ")";
		return result;
	}

	String literalOf(const f32 value_) {
		// Widened, the text is exact also for a reader that parses f64 and narrows
		auto text = std::format("{}", static_cast<f64>(value_));
		if (text.find_first_of(".e") == String::npos) {
			text += ".0";
		}
		return text;
	}
}
