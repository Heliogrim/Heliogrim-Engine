#pragma once

#include "gtest/gtest.h"

/**/

#include <Engine.Common/String/Utf8String.hpp>

/**/

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Compile;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
#endif

namespace AccelCompile {
	class TestSpecification final :
		public hg::engine::accel::EffectSpecification {
	public:
		explicit TestSpecification(hg::ref<const hg::Vector<hg::String>> targets_) {
			for (const auto& target : targets_) {
				auto symbol = hg::make_smr<hg::engine::accel::lang::Symbol>(new hg::engine::accel::lang::Symbol {});
				symbol->symbolName = target;
				_targets.emplace_back(std::move(symbol).into<const hg::engine::accel::lang::Symbol>());
			}
		}

		[[nodiscard]] hg::ref<const hg::Vector<hg::smr<const hg::engine::accel::lang::Symbol>>> targetSymbols() const noexcept override {
			return _targets;
		}

		[[nodiscard]] hg::engine::accel::ComputePassSpecification getComputeSpec() const override {
			return {};
		}

		[[nodiscard]] hg::engine::accel::GraphicsPassSpecification getGraphicsSpec() const override {
			return {};
		}

		[[nodiscard]] hg::engine::accel::MeshPassSpecification getMeshSpec() const override {
			return {};
		}

		[[nodiscard]] hg::engine::accel::RaytracingPassSpecification getRaytracingSpec() const override {
			return {};
		}

	private:
		hg::Vector<hg::smr<const hg::engine::accel::lang::Symbol>> _targets;
	};

	/* in-memory include table: { name, source } */
	using IncludeTable = std::initializer_list<std::pair<hg::StringView, hg::StringView>>;

	/* diagnostics report through the engine logger; a fixture may already have set one up */
	inline void ensureLogger() {
		static const bool ready = (hg::Logger::destroy(), hg::Logger::setup(), true);
		(void)ready;
	}

	using GateResolver = std::function<hg::Opt<hg::String>(hg::StringView)>;

	struct GateStage {
		hg::StringView source;
		hg::engine::accel::lang::ir::EntryKind entry;
	};

	/* parses and composes the stages as one pipeline; one stage is its own pipeline */
	[[nodiscard]] inline ::hg::Result<hg::Vector<hg::smr<hg::engine::accel::StageDerivat>>, std::string> composeStages(
		std::span<const GateStage> stages_,
		hg::ref<const hg::engine::accel::lang::ir::ToggleSet> toggles_,
		hg::ref<const GateResolver> resolver_,
		hg::engine::accel::lang::ir::Tier tier_ = hg::engine::accel::lang::ir::Tier::eDev,
		hg::ptr<hg::engine::accel::lang::ir::PipelineKey> keyOut_ = nullptr
	) {
		using namespace hg::engine::accel::lang::ir;
		using namespace hg::engine::accel;

		ensureLogger();

		hg::Vector<lang::Intermediate> stages {};
		stages.reserve(stages_.size());
		hg::Vector<StageFlagBits> flags {};
		for (const auto& gate : stages_) {
			auto parsed = parseModule("M", gate.source, gate.entry, ModuleResolver { resolver_ });
			if (not parsed.has_value()) {
				std::string failure = "parse failed:";
				for (const auto& d : parsed.error()) {
					failure += "\n" + std::string { hg::engine::diag::render(d) };
				}
				return ::hg::Unexpected { std::move(failure) };
			}

			auto& stage = stages.emplace_back();
			stage.ir = hg::make_smr<const Module>(new Module { std::move(parsed).value() });

			/* the pass supplies vertex offsets; any distinct ones do for the gate */
			if (gate.entry == EntryKind::eVertex) {
				hg::u32 offset = 0uL;
				for (const auto& entry : computeInterface(*stage.ir)) {
					if (entry.input and entry.mode == BindMode::eForward) {
						auto var = hg::make_uptr<lang::Variable>();
						var->annotation = hg::make_uptr<lang::VkBindLocationAnnotation>(
							-1L,
							0L,
							static_cast<hg::s32>(offset),
							hg::make_uptr<lang::SymbolIdAnnotation>(hg::String { entry.id }),
							-1L
						);
						stage.rep.globalScope.inbound.emplace_back(std::move(var));
						offset += 16uL;
					}
				}
			}

			switch (gate.entry) {
				case EntryKind::eFragment: flags.emplace_back(StageFlagBits::eFragment);
					break;
				case EntryKind::eCompute: flags.emplace_back(StageFlagBits::eCompute);
					break;
				case EntryKind::eGeometry: flags.emplace_back(StageFlagBits::eGeometry);
					break;
				case EntryKind::eTessCtrl: flags.emplace_back(StageFlagBits::eTessellationCtrl);
					break;
				case EntryKind::eTessEval: flags.emplace_back(StageFlagBits::eTessellationEval);
					break;
				case EntryKind::eVertex:
				default: flags.emplace_back(StageFlagBits::eVertex);
					break;
			}
		}

		EffectProfile profile {};
		profile._name = "Test";
		profile._toggles = toggles_;
		const TestSpecification spec { {} };
		VariantCache cache {};
		PipelineLayoutCache layouts {};

		hg::Vector<const lang::Intermediate*> pointers {};
		hg::TransformTo(stages, std::back_inserter(pointers), [](const auto& stage_) { return &stage_; });
		auto composed = composePipelineIr(pointers, flags, profile, spec, cache, layouts, nullptr, true, {}, tier_, nullptr);
		if (keyOut_ != nullptr && composed.has_value()) {
			/* the key is only reported when composing cached the pipeline under exactly it */
			auto key = pipelineKeyOf(pointers, flags, profile, spec, true, {}, tier_, nullptr);
			if (key.has_value() && layouts.find(*key) != nullptr) {
				*keyOut_ = std::move(key).value();
			}
		}

		if (not composed.has_value()) {
			std::string failure = "resolve failed:";
			for (const auto& d : composed.error()) {
				failure += "\n" + std::string { hg::engine::diag::render(d) };
			}
			return ::hg::Unexpected { std::move(failure) };
		}

		return std::move(composed).value();
	}

	/* the lowered stage carries spir-v that passes the validator */
	[[nodiscard]] inline ::testing::AssertionResult spirvValid(hg::ref<const hg::engine::accel::lang::Intermediate> lowered_) {
		if (lowered_.spirv.empty()) {
			return ::testing::AssertionFailure() << "no spir-v emitted";
		}

		const auto diags = hg::engine::accel::lang::ir::spirv::validate(lowered_.spirv, "M");
		if (diags.empty()) {
			return ::testing::AssertionSuccess();
		}

		auto failure = ::testing::AssertionFailure() << "spirv-val rejected the module:";
		for (const auto& d : diags) {
			failure << "\n" << std::string { hg::engine::diag::render(d) };
		}
		return failure;
	}

	[[nodiscard]] inline ::testing::AssertionResult compilesToSpirv(
		hg::StringView source_,
		hg::engine::accel::lang::ir::EntryKind entry_,
		hg::ref<const hg::engine::accel::lang::ir::ToggleSet> toggles_ = {},
		IncludeTable includes_ = {}
	) {
		const GateResolver resolver = [includes_](hg::StringView name_) -> hg::Opt<hg::String> {
			const auto it = std::ranges::find(includes_, name_, &std::pair<hg::StringView, hg::StringView>::first);
			if (it == includes_.end()) {
				return hg::None;
			}

			return hg::String { it->second };
		};
		const std::array stages { GateStage { source_, entry_ } };
		const auto composed = composeStages(stages, toggles_, resolver);
		if (not composed.has_value()) {
			return ::testing::AssertionFailure() << composed.error();
		}

		return spirvValid(*composed->front()->getIntermediate());
	}

	/* engine shader helpers: the shader root walk shared by the gate and the spirv-opt measurement */
	[[nodiscard]] inline hg::Opt<hg::String> readShader(hg::StringView name_) {
		const auto nameText = hg::fromByteString(name_);
		const auto namePath = nameText.has_value() ? hg::pathFromUtf8(*nameText) : hg::None;
		if (not namePath.has_value()) {
			return hg::None;
		}

		std::ifstream file { std::filesystem::path { HG_TEST_SHADER_ROOT } / *namePath };
		if (not file) {
			return hg::None;
		}

		std::stringstream text {};
		text << file.rdbuf();
		return hg::String { text.str() };
	}

	/* the stage of `fn main`'s entry annotation; the parser only checks it against the given kind, so read it here */
	[[nodiscard]] inline hg::engine::accel::lang::ir::EntryKind entryOf(
		hg::ref<const std::string> name_,
		hg::ref<const std::string> text_
	) {
		std::smatch annotation {};
		if (std::regex_search(text_, annotation, std::regex { R"(@(compute|fragment|geometry|tess_ctrl|tess_eval)\b)" })) {
			const auto kind = annotation[1].str();
			return kind == "compute" ?
				hg::engine::accel::lang::ir::EntryKind::eCompute :
				kind == "geometry" ?
				hg::engine::accel::lang::ir::EntryKind::eGeometry :
				kind == "tess_ctrl" ?
				hg::engine::accel::lang::ir::EntryKind::eTessCtrl :
				kind == "tess_eval" ?
				hg::engine::accel::lang::ir::EntryKind::eTessEval :
				hg::engine::accel::lang::ir::EntryKind::eFragment;
		}
		// shortcut: most engine fragment shaders carry no @fragment yet, so unannotated stages fall back to the file suffix; drop it once every .fs is annotated
		return name_.contains(".fs") ? hg::engine::accel::lang::ir::EntryKind::eFragment : hg::engine::accel::lang::ir::EntryKind::eVertex;
	}

	/* engine shaders with an entry point: { root-relative name, entry } */
	[[nodiscard]] inline hg::Vector<std::pair<std::string, hg::engine::accel::lang::ir::EntryKind>> engineShaders() {
		hg::Vector<std::pair<std::string, hg::engine::accel::lang::ir::EntryKind>> shaders {};
		const std::filesystem::path root { HG_TEST_SHADER_ROOT };
		for (const auto& file : std::filesystem::recursive_directory_iterator { root }) {
			const auto name = std::filesystem::relative(file.path(), root).generic_string();
			const auto text = file.is_regular_file() ? readShader(name) : hg::None;
			/* templates declare the material's functions without bodies; a material completes them */
			if (name.starts_with("template/") or not text.has_value() or not text->contains("fn main")) {
				continue;
			}
			shaders.emplace_back(name, entryOf(name, *text));
		}
		std::ranges::sort(shaders);
		return shaders;
	}
}
