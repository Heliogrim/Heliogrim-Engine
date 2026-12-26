#include "PrototypeFunctions.hpp"

#include <Engine.Graphics.Material/ParameterLayout.hpp>
#include <Engine.Graphics.Material/Diagnostic/Codes.hpp>

import Engine.Common;
import std;

using namespace hg::engine::graphics::loader;
using namespace hg::engine::graphics::material;
using namespace hg;

namespace diag = hg::engine::diag;
namespace ir = hg::engine::accel::lang::ir;

namespace {
	constexpr StringView inputsModule = "material/inputs.asl";

	/* The functions the shared module only declares; each template gives them a body */
	constexpr std::array<StringView, 5> sharedSignatures {
		"materialWord(u32)",
		"sampleMaterial2D(u32, f32vec2, f32vec2, f32vec2)",
		"sampleMaterial2DArray(u32, f32vec2, u32, f32vec2, f32vec2)",
		"sampleMaterialCube(u32, f32vec3, f32vec3, f32vec3)",
		"sampleMaterial3D(u32, f32vec3, f32vec3, f32vec3)"
	};

	[[nodiscard]] ir::Diagnostics refusal(ref<const diag::DiagnosticCodeInfo> code_, String message_);

	/* The set called `name_`, or no values for an empty name; refuses values `inputSource` cannot print */
	[[nodiscard]] Result<std::span<const MaterialNamedValue>, ir::Diagnostics> staticsOf(
		ref<const hg::engine::assets::GraphicsMaterialPrototype> prototype_,
		const StringView name_
	);

	[[nodiscard]] bool isShared(const StringView name_);

	[[nodiscard]] ir::Diagnostics checkDeclarations(ref<const ir::Module> mod_, const std::span<const MaterialInput> inputs_);

	[[nodiscard]] ir::Diagnostics checkFunctions(ref<const ir::Module> mod_);

	[[nodiscard]] Result<ir::Module, ir::Diagnostics> build(
		ref<const hg::engine::assets::GraphicsMaterialPrototype> prototype_,
		const StringView staticSet_,
		const MaterialFunction function_,
		ir::ModuleResolver includes_
	);

	[[nodiscard]] bool readsFrame(ref<const ir::Module> mod_);

	void renamePrivate(ref<ir::Module> mod_);
}

Result<smr<const hg::engine::accel::MaterialFunctionSet>, ir::Diagnostics> hg::engine::graphics::loader::functionsOf(
	ref<const assets::GraphicsMaterialPrototype> prototype_,
	StringView staticSet_,
	MaterialFunction function_,
	ir::ModuleResolver includes_
) {

	auto mod = build(prototype_, staticSet_, function_, includes_);
	if (not mod.has_value()) {
		auto diagnostics = std::move(mod).error();
		for (auto& diagnostic : diagnostics) {
			diagnostic.addNote(std::format("in material prototype '{}'", prototype_.getAssetName()));
		}
		return Unexpected { std::move(diagnostics) };
	}

	return smr<const accel::MaterialFunctionSet> {
		make_smr<accel::MaterialFunctionSet>(make_smr<ir::Module>(std::move(mod).value()))
	};
}

/**/

namespace {
	ir::Diagnostics refusal(ref<const diag::DiagnosticCodeInfo> code_, String message_) {
		ir::Diagnostics diagnostics {};
		diagnostics.emplace_back(diag::Diagnostic::error(code_, std::move(message_)));
		return diagnostics;
	}

	Result<std::span<const MaterialNamedValue>, ir::Diagnostics> staticsOf(
		ref<const hg::engine::assets::GraphicsMaterialPrototype> prototype_,
		const StringView name_
	) {

		if (name_.empty()) {
			return std::span<const MaterialNamedValue> {};
		}

		const auto& sets = prototype_.staticSets();
		const auto matches = [&](const auto& set_) {
			return StringView { set_.name } == name_;
		};
		const auto set = FindIf(sets, matches);
		if (std::ranges::count_if(sets, matches) != 1) {
			return Unexpected {
				refusal(
					codes::mat("static-set-name"),
					std::format("static set '{}' {}", name_, set == sets.end() ? "does not exist" : "exists twice")
				)
			};
		}

		const auto& inputs = prototype_.inputs();
		for (auto it = set->values.begin(); it != set->values.end(); ++it) {
			const auto refuse = [&](ref<const diag::DiagnosticCodeInfo> code_, const StringView reason_) {
				return Unexpected {
					refusal(code_, std::format("static set '{}', value '{}': {}", name_, it->label, reason_))
				};
			};

			const auto input = std::ranges::find(inputs, it->label, &MaterialInput::label);
			if (input == inputs.end()) {
				return refuse(codes::mat("unknown-value-label"), "no input has this label");
			}

			if (input->kind == MaterialInputKind::eInstance) {
				return refuse(codes::mat("instance-value"), "the input is an instance input");
			}

			if (std::ranges::find(set->values.begin(), it, it->label, &MaterialNamedValue::label) != it) {
				return refuse(codes::mat("duplicate-value"), "the label is used twice");
			}

			// The rules for a fallback are the rules for a set value
			auto probe = *input;
			probe.fallback = it->value;
			if (not layoutOf(std::span { &probe, 1uz }).has_value()) {
				return refuse(codes::mat("wrong-value"), "the value does not fit the type");
			}
		}

		return std::span<const MaterialNamedValue> { set->values.data(), set->values.size() };
	}

	bool isShared(const StringView name_) {
		return std::ranges::any_of(
			sharedSignatures,
			[&](const StringView shared_) {
				return shared_.substr(0uz, shared_.find('(')) == name_;
			}
		);
	}

	ir::Diagnostics checkDeclarations(ref<const ir::Module> mod_, const std::span<const MaterialInput> inputs_) {

		if (not mod_.bindings.empty()) {
			return refusal(codes::mat("binding-in-material"), "a material module cannot declare a binding");
		}

		// without the generated module, a toggle of the author could take the name of a static input
		const auto generated = std::ranges::contains(mod_.sources, inputsModule);
		for (const auto& toggle : mod_.toggles) {
			const auto own = not generated || std::ranges::none_of(
				inputs_,
				[&](ref<const MaterialInput> input_) {
					return input_.label == toggle.name && input_.kind == MaterialInputKind::eStatic &&
						input_.type == MaterialInputType::eBool;
				}
			);
			if (own) {
				return refusal(
					codes::mat("foreign-toggle"),
					std::format("toggle '{}' is not declared by `{}` for a static input", toggle.name, inputsModule)
				);
			}
		}
		// static values are plain constants, fixed when the module is built
		if (std::ranges::any_of(mod_.constants, [](const auto& constant_) { return constant_.specId.has_value(); })) {
			return refusal(codes::mat("spec-in-material"), "a material module cannot declare `@spec` constants");
		}

		if (std::ranges::contains(mod_.functions, "main", &ir::FunctionDecl::name)) {
			return refusal(codes::mat("main-in-material"), "a material module cannot declare `main`");
		}

		// checked here: resolving the toggles keeps one declaration per signature, which leaves out the return type
		for (const auto& function : mod_.functions) {
			const auto expected = function.name == "materialWord" ? "'u32'" : "'f32vec4'";
			if (isShared(function.name) && ir::quotedType(mod_.types, function.ret) != expected) {
				return refusal(
					codes::mat("reserved-name"),
					std::format("'{}' uses a reserved function name", ir::signatureOf(mod_, function))
				);
			}
		}
		return {};
	}

	ir::Diagnostics checkFunctions(ref<const ir::Module> mod_) {

		auto surfaces = 0uz;
		auto otherSurfaces = 0uz;
		auto declared = false;
		for (const auto& function : mod_.functions) {
			const auto signature = ir::signatureOf(mod_, function);
			const auto shared = isShared(function.name);
			const auto reserved = function.name == "coverage" || (shared && (function.body.has_value() ||
				not std::ranges::contains(sharedSignatures, StringView { signature })));
			if (reserved) {
				return refusal(
					codes::mat("reserved-name"),
					std::format("'{}' uses a reserved function name", signature)
				);
			}

			if (function.name != "surface") {
				const auto defined = shared || std::ranges::any_of(
					mod_.functions,
					[&](ref<const ir::FunctionDecl> other_) {
						return other_.body.has_value() && ir::signatureOf(mod_, other_) == signature;
					}
				);
				if (not defined) {
					return refusal(codes::mat("missing-body"), std::format("'{}' is declared without a body", signature));
				}

				continue;
			}

			const auto typed = function.ret.index < mod_.types.size();
			const auto exact = signature == "surface(SurfaceInput)" &&
				function.params.front().kind == ir::ParamKind::eValue &&
				typed && mod_.types[function.ret.index].kind == ir::TypeKind::eStruct &&
				mod_.types[function.ret.index].name == "Surface";
			declared = declared || exact;
			if (not exact) {
				++otherSurfaces;
			} else if (function.body.has_value()) {
				++surfaces;
			}
		}

		if (surfaces == 0uz || otherSurfaces != 0uz) {
			return refusal(
				codes::mat("wrong-surface"),
				declared && otherSurfaces != 0uz ?
				"`surface` cannot be overloaded" :
				"`fn surface(p: SurfaceInput) -> Surface` is missing, or `surface` has another signature"
			);
		}

		return {};
	}

	Result<ir::Module, ir::Diagnostics> build(
		ref<const hg::engine::assets::GraphicsMaterialPrototype> prototype_,
		const StringView staticSet_,
		const MaterialFunction function_,
		ir::ModuleResolver includes_
	) {

		const auto& inputs = prototype_.inputs();
		const std::span<const MaterialInput> inputSpan { inputs.data(), inputs.size() };

		auto layout = layoutOf(inputSpan);
		if (not layout.has_value()) {
			return Unexpected { std::move(layout).error() };
		}

		const auto statics = staticsOf(prototype_, staticSet_);
		if (not statics.has_value()) {
			return Unexpected { statics.error() };
		}

		const auto name = StringView { prototype_.module() };
		const auto source = name.empty() ? Opt<String> {} : includes_(name);
		if (not source.has_value()) {
			return Unexpected {
				refusal(codes::mat("missing-module"), std::format("material module '{}' is not found", name))
			};
		}

		const auto generated = inputSource(inputSpan, layout.value(), statics.value());
		const auto resolve = [&](const StringView include_) -> Opt<String> {
			return include_ == inputsModule ? Opt<String> { generated } : includes_(include_);
		};

		// only from here on is there a module called `material`
		const auto fromModule = [&](ir::Diagnostics diagnostics_) {
			for (auto& diagnostic : diagnostics_) {
				diagnostic.addNote(std::format("module '{}' is called `material` here", name));
			}
			return Unexpected { std::move(diagnostics_) };
		};

		// Name and entry kind are part of the content hash
		auto parsed = ir::parseModule("material", *source, ir::EntryKind::eFragment, resolve);
		if (not parsed.has_value()) {
			return fromModule(std::move(parsed).error());
		}

		if (auto diagnostics = checkDeclarations(*parsed, inputSpan); not diagnostics.empty()) {
			return fromModule(std::move(diagnostics));
		}

		// `inputSource` writes the value of the static set as the default of its toggle
		auto resolved = ir::resolveToggles(*parsed, {});
		if (not resolved.has_value()) {
			return fromModule(std::move(resolved).error());
		}

		auto mod = std::move(resolved).value();
		mod.toggles.clear();

		if (auto diagnostics = checkFunctions(mod); not diagnostics.empty()) {
			return fromModule(std::move(diagnostics));
		}

		if (function_ == MaterialFunction::eCoverage) {
			auto sliced = ir::sliceResult(mod, "surface", "opacity");
			if (not sliced.has_value()) {
				return fromModule(std::move(sliced).error());
			}

			mod = std::move(sliced).value();
			for (auto& function : mod.functions) {
				if (function.name == "surface") {
					function.name = "coverage";
				}
			}
		}

		if (function_ == MaterialFunction::eCoverage && readsFrame(mod)) {
			return fromModule(refusal(codes::mat("coverage-reads-frame"), "`coverage` cannot read `normal` or `tangent`"));
		}

		renamePrivate(mod);
		for (auto& function : mod.functions) {
			function.redefineAllowed = false;
		}
		return mod;
	}

	bool readsFrame(ref<const ir::Module> mod_) {
		// The slice keeps reachable expressions only, so every one counts
		return std::ranges::any_of(
			mod_.exprs,
			[&](ref<const ir::Expr> expr_) {
				if (expr_.kind != ir::ExprKind::eField || (expr_.name != "normal" && expr_.name != "tangent")) {
					return false;
				}

				const auto& base = mod_.exprs[expr_.operands.front().index];
				return mod_.types[base.type.index].name == "SurfaceInput";
			}
		);
	}

	void renamePrivate(ref<ir::Module> mod_) {

		// By name, so declarations, overloads and calls stay in step
		Vector<String> names {};
		for (const auto& function : mod_.functions) {
			if (function.body.has_value() && function.name != "surface" && function.name != "coverage") {
				names.emplace_back(function.name);
			}
		}

		const auto rename = [&](ref<String> name_) {
			if (std::ranges::contains(names, name_)) {
				name_ = "material_" + name_;
			}
		};
		for (auto& function : mod_.functions) {
			rename(function.name);
		}
		for (auto& expr : mod_.exprs) {
			if (expr.kind == ir::ExprKind::eCall) {
				rename(expr.name);
			}
		}
	}
}
