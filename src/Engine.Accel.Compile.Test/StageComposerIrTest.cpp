#include "pch.h"

/**/

#include <spirv-tools/libspirv.hpp>

/**/

#include "IrSpirvGate.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Logging;
import vulkan;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg::engine::accel;
using namespace hg;

namespace AccelCompile {
	namespace {
		[[nodiscard]] Intermediate intermediateOf(StringView source_, EntryKind entry_) {
			auto parsed = parseModule(
				"M",
				source_,
				entry_,
				ModuleResolver { [](StringView name_) -> Opt<String> {
					if (name_ != "Surface") { return None; }
					return String { "struct SurfaceInput { f32 scale; }\nstruct Surface { f32vec4 albedo; }\n" };
				} }
			);
			EXPECT_TRUE(parsed.has_value()) << (parsed.has_value() || parsed.error().empty() ? "" : parsed.error().front().message());

			auto result = Intermediate {};
			if (parsed.has_value()) {
				result.ir = make_smr<const Module>(new Module { std::move(parsed).value() });
			}
			return result;
		}

		/* warnings as the emitter leaves them in a lowered stage */
		[[nodiscard]] Intermediate loweredWithWarnings() {
			auto lowered = Intermediate {};
			lowered.warnings.emplace_back(
				Diagnostic::warning(hg::engine::accel::lang::codes::asl("internal-spirv-optimize"), "synthetic")
			);
			lowered.warnings.emplace_back(Diagnostic::warning(hg::engine::accel::lang::codes::asl("toggle-override"), "second"));
			return lowered;
		}

		/* puts the log file into a fresh directory, the logger opens it below the working directory */
		class LogDirectory {
		public:
			/* delegates, so that the destructor restores even if the body throws */
			LogDirectory() :
				LogDirectory(std::filesystem::current_path()) {
				std::filesystem::create_directories(_directory);
				std::filesystem::current_path(_directory);
				Logger::destroy();
				Logger::setup();
			}

			LogDirectory(ref<const LogDirectory>) = delete;

			~LogDirectory() {
				auto ignored = std::error_code {};
				std::filesystem::current_path(_previous, ignored);
				try {
					/* the other tests of this binary rely on a logger */
					Logger::destroy();
					Logger::setup();
					std::filesystem::remove_all(_directory, ignored);
				} catch (...) {
					ADD_FAILURE() << "could not restore the logger";
				}
			}

		private:
			explicit LogDirectory(std::filesystem::path previous_) :
				_previous(std::move(previous_)),
				_directory(
					std::filesystem::temp_directory_path() /
					std::format("hg-lowering-log-{}", std::chrono::steady_clock::now().time_since_epoch().count())
				) {}

		private:
			std::filesystem::path _previous;
			std::filesystem::path _directory;

		public:
			[[nodiscard]] std::filesystem::path logs() const {
				return _directory / "logs";
			}
		};

		constexpr auto profileSource =
			"@input (mode = bind, id = \"camera\", class = uniform) block camera { f32vec4 tint; };\n"
			"@input (mode = bind, id = \"block\", class = push) block push { u32 cascade; };\n"
			"fn Tint() -> f32vec4 { return camera.tint * f32(push.cascade); }\n";

		constexpr auto stageSource =
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@output (mode = forward, id = \"other\") f32vec4 other;\n"
			"fn Tint() -> f32vec4;\n"
			"fn main() {\n"
			"\tcolor = Tint();\n"
			"\tother = f32vec4(0.0, 0.0, 0.0, 1.0);\n"
			"}\n";

		[[nodiscard]] EffectProfile profileOf(StringView source_ = profileSource) {
			auto profile = EffectProfile {};
			profile._name = "Test";
			profile._modules.emplace_back(intermediateOf(source_, EntryKind::eFragment));
			return profile;
		}

		constexpr auto materialSource =
			"#include <Surface>\n"
			"fn surface(p: SurfaceInput) -> Surface { return Surface(f32vec4(0.25) * p.scale); }\n"
			"fn unused() -> f32 { return 0.125; }\n";

		constexpr auto surfaceStageSource =
			"#include <Surface>\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn surface(p: SurfaceInput) -> Surface;\n"
			"fn main() { color = surface(SurfaceInput(1.0)).albedo; }\n";

		constexpr auto defaultStageSource =
			"#include <Surface>\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"@redefine(allow = true) fn surface(p: SurfaceInput) -> Surface { return Surface(f32vec4(0.75) * p.scale); }\n"
			"fn main() { color = surface(SurfaceInput(1.0)).albedo; }\n";

		[[nodiscard]] smr<const MaterialFunctionSet> materialOf(StringView source_ = materialSource) {
			return make_smr<const MaterialFunctionSet>(intermediateOf(source_, EntryKind::eFragment).ir);
		}

		[[nodiscard]] auto resolveWith(
			StringView stage_,
			ptr<const MaterialFunctionSet> material_,
			ref<const EffectProfile> profile_ = profileOf()
		) {
			auto cache = VariantCache {};
			return resolveStageIr(
				intermediateOf(stage_, EntryKind::eFragment),
				profile_,
				TestSpecification { {} },
				StageFlagBits::eFragment,
				cache,
				true,
				material_
			);
		}

		[[nodiscard]] auto pipelineKeyWith(
			StringView stage_,
			ptr<const MaterialFunctionSet> material_,
			const StageFlagBits flags_ = StageFlagBits::eFragment
		) {
			const auto stage = intermediateOf(stage_, EntryKind::eFragment);
			const std::array<const Intermediate*, 1> stages { &stage };
			const std::array<StageFlagBits, 1> flags { flags_ };
			return pipelineKeyOf(stages, flags, profileOf(), TestSpecification { {} }, true, {}, Tier::eDev, material_);
		}

		[[nodiscard]] std::string disassembly(ref<const StageDerivat> derivat_) {
			auto text = std::string {};
			EXPECT_TRUE(
				spvtools::SpirvTools { SPV_ENV_VULKAN_1_3 }.Disassemble(
					derivat_.getIntermediate()->spirv,
					&text,
					SPV_BINARY_TO_TEXT_OPTION_NO_HEADER | SPV_BINARY_TO_TEXT_OPTION_FRIENDLY_NAMES
				)
			);
			return text;
		}

		/* every `Offset` member decoration, in order */
		[[nodiscard]] Vector<u32> memberOffsets(ref<const StageDerivat> derivat_) {
			const auto text = disassembly(derivat_);
			const auto pattern = std::regex { R"(OpMemberDecorate %\S+ \d+ Offset (\d+)\n)" };
			auto offsets = Vector<u32> {};
			for (auto it = std::sregex_iterator(text.begin(), text.end(), pattern); it != std::sregex_iterator {}; ++it) {
				offsets.emplace_back(static_cast<u32>(std::stoul((*it)[1].str())));
			}
			return offsets;
		}

		[[nodiscard]] Vector<u32> wordsOf(ref<const StageDerivat> derivat_) {
			return derivat_.getIntermediate()->spirv;
		}

		/* the facts of the spir-v the tests check: debug names, "location in|out N" and "offset N" lines */
		[[nodiscard]] String textOf(ref<const StageDerivat> derivat_) {
			const auto words = wordsOf(derivat_);
			const auto literal = [&](size_t at_) { return String { reinterpret_cast<const char*>(words.data() + at_) }; };
			DenseMap<u32, u32> storage {};
			Vector<std::pair<u32, u32>> locations {};
			auto text = String {};
			for (auto at = 5uz; at < words.size(); at += words[at] >> 16u) {
				switch (words[at] & 0xFFFFu) {
					case 5u: text += literal(at + 2uz) + "\n";
						break;
					case 6u: text += literal(at + 3uz) + "\n";
						break;
					case 59u: storage[words[at + 2uz]] = words[at + 3uz];
						break;
					case 71u: if (words[at + 2uz] == 30u) { locations.emplace_back(words[at + 1uz], words[at + 3uz]); }
						break;
					case 72u: if (words[at + 3uz] == 35u) { text += "offset " + std::to_string(words[at + 4uz]) + "\n"; }
						break;
					default: break;
				}
				if (words[at] >> 16u == 0u) { break; }
			}
			for (const auto& [id, location] : locations) {
				text += String { storage[id] == 1u ? "location in " : "location out " } + std::to_string(location) + "\n";
			}
			return text;
		}

		/* a single stage is its own pipeline; a fresh layout cache unless one is given */
		[[nodiscard]] Result<smr<StageDerivat>, Diagnostics> composeStageIr(
			ref<const Intermediate> stage_,
			ref<const EffectProfile> profile_,
			ref<const EffectSpecification> spec_,
			const StageFlagBits flags_,
			ref<VariantCache> cache_,
			smr<const ResolvedPipeline>* pipeline_ = nullptr
		) {
			auto layouts = PipelineLayoutCache {};
			const std::array<const Intermediate*, 1> stages { &stage_ };
			const std::array<StageFlagBits, 1> flags { flags_ };
			auto composed = composePipelineIr(stages, flags, profile_, spec_, cache_, layouts, pipeline_, true, {}, Tier::eDev, nullptr);

			if (not composed.has_value()) {
				return Unexpected { std::move(composed).error() };
			}
			return composed->front();
		}
	}

	TEST(StageIrTest, UsesProfileModuleBodiesInsteadOfTextConcat) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(stageSource, EntryKind::eFragment);

		auto derivat = composeStageIr(stage, profileOf(), TestSpecification { {} }, StageFlagBits::eFragment, cache);
		ASSERT_TRUE(derivat.has_value()) << derivat.error().front().message();

		EXPECT_TRUE(spirvValid(*(*derivat)->getIntermediate()));
		const auto text = textOf(**derivat);
		const auto spirv = disassembly(**derivat);
		// Tint's body from the profile loads camera.tint (member 0) and main calls Tint
		auto chain = std::smatch {};
		ASSERT_TRUE(std::regex_search(spirv, chain, std::regex { R"((%\S+) = OpAccessChain %\S+ %camera %\w+_0\n)" })) << spirv;
		EXPECT_TRUE(spirv.contains("OpLoad %v4float " + chain[1].str() + "\n")) << spirv;
		EXPECT_TRUE(std::regex_search(spirv, std::regex { R"(= OpFunctionCall %v4float %Tint\n)" })) << spirv;
		EXPECT_FALSE(text.contains("HG_SCTX")) << text;
		EXPECT_EQ((*derivat)->getFlagBits(), StageFlagBits::eFragment);
	}

	TEST(StageIrTest, LibraryBuiltinStageValidityIsCheckedPerComposedStage) {
		constexpr auto library = "fn Lib() { position = f32vec4(0.0); }\n";
		constexpr auto main = "@output (mode = forward, id = \"color\") f32vec4 color;\nfn main() { color = f32vec4(0.0); }\n";

		auto cache = VariantCache {};
		const auto fragment = composeStageIr(
			intermediateOf(main, EntryKind::eFragment),
			profileOf(library),
			TestSpecification { {} },
			StageFlagBits::eFragment,
			cache
		);
		ASSERT_FALSE(fragment.has_value());
		EXPECT_TRUE(fragment.error().front().message().contains("is not available in fragment stages"));

		const auto vertex = composeStageIr(
			intermediateOf(main, EntryKind::eVertex),
			profileOf(library),
			TestSpecification { {} },
			StageFlagBits::eVertex,
			cache
		);
		EXPECT_TRUE(vertex.has_value()) << (vertex.has_value() ? "" : vertex.error().front().message());
	}

	TEST(StageIrTest, ModuleWarningsNeverFailCompose) {
		/* the warning goes through the engine logger */
		ensureLogger();
		auto stage = intermediateOf(
			"@output (mode = forward, id = \"color\") f32vec4 color;\nfn main() { color = f32vec4(0.0); }\n",
			EntryKind::eFragment
		);
		auto mod = *stage.ir;
		mod.warnings.emplace_back(Diagnostic::warning(hg::engine::accel::lang::codes::asl("toggle-override"), "synthetic warning"));
		stage.ir = make_smr<const Module>(new Module { std::move(mod) });

		auto cache = VariantCache {};
		const auto derivat = composeStageIr(stage, EffectProfile {}, TestSpecification { {} }, StageFlagBits::eFragment, cache);
		EXPECT_TRUE(derivat.has_value());
	}

	TEST(StageIrTest, LoweringWarningsReachTheSink) {
		const auto lowered = loweredWithWarnings();
		auto sink = hg::engine::diag::CollectingSink {};
		reportLoweringWarnings(lowered, "light_cull", sink);

		ASSERT_EQ(sink.items().size(), 2uLL);
		EXPECT_FALSE(sink.hasErrors());
		EXPECT_EQ(sink.items().front().code()->key, "internal-spirv-optimize");
		ASSERT_FALSE(sink.items().back().notes().empty());
		EXPECT_EQ(sink.items().back().notes().back(), "while lowering shader 'light_cull'");
		ASSERT_EQ(lowered.warnings.size(), 2uLL);
		EXPECT_TRUE(lowered.warnings.front().notes().empty());
		EXPECT_TRUE(lowered.warnings.back().notes().empty());
	}

	TEST(StageIrTest, LoweringWithoutWarningsReportsNothing) {
		auto sink = hg::engine::diag::CollectingSink {};
		reportLoweringWarnings(Intermediate {}, "light_cull", sink);
		EXPECT_TRUE(sink.items().empty());
	}

	TEST(StageIrTest, LoweringWarningReachesTheLog) {
		const auto log = LogDirectory {};

		auto sink = hg::engine::diag::LogSink {};
		reportLoweringWarnings(loweredWithWarnings(), "light_cull", sink);
		/* an error flushes the file */
		Logger::error("lowering log end");

		/* the logger is async; a line that never arrives fails instead of hanging */
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds { 30 };
		auto text = std::string {};
		while (not text.contains("lowering log end") && std::chrono::steady_clock::now() < deadline) {
			std::this_thread::yield();
			text.clear();
			for (const auto& entry : std::filesystem::directory_iterator { log.logs() }) {
				auto file = std::ifstream { entry.path() };
				text.append(std::istreambuf_iterator<char> { file }, std::istreambuf_iterator<char> {});
			}
		}

		EXPECT_TRUE(text.contains("synthetic")) << text;
		EXPECT_TRUE(text.contains("light_cull")) << text;
	}

	TEST(StageIrTest, TargetSymbolsSliceOutputs) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(stageSource, EntryKind::eFragment);

		auto all = composeStageIr(stage, profileOf(), TestSpecification { {} }, StageFlagBits::eFragment, cache);
		auto some = composeStageIr(
			stage,
			profileOf(),
			TestSpecification { { "color" } },
			StageFlagBits::eFragment,
			cache
		);
		ASSERT_TRUE(all.has_value());
		ASSERT_TRUE(some.has_value()) << some.error().front().message();

		EXPECT_TRUE(textOf(**all).contains("other")) << textOf(**all);
		EXPECT_TRUE(textOf(**some).contains("color")) << textOf(**some);
		EXPECT_FALSE(textOf(**some).contains("other")) << textOf(**some);

		const auto unknown = composeStageIr(
			stage,
			profileOf(),
			TestSpecification { { "missing" } },
			StageFlagBits::eFragment,
			cache
		);
		ASSERT_FALSE(unknown.has_value());
		EXPECT_TRUE(unknown.error().front().message().contains("missing"));
	}

	TEST(StageIrTest, SecondComposeHitsCache) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(stageSource, EntryKind::eFragment);
		const auto profile = profileOf();
		const auto spec = TestSpecification { {} };

		const auto first = resolveStageIr(stage, profile, spec, StageFlagBits::eFragment, cache, true, nullptr);
		const auto second = resolveStageIr(stage, profile, spec, StageFlagBits::eFragment, cache, true, nullptr);
		ASSERT_TRUE(first.has_value());
		ASSERT_TRUE(second.has_value());
		EXPECT_EQ(first->get(), second->get());

		/* equal content in other objects hits as well, another toggle value is another variant */
		const auto sameContent = resolveStageIr(
			intermediateOf(stageSource, EntryKind::eFragment),
			profileOf(),
			spec,
			StageFlagBits::eFragment,
			cache,
			true,
			nullptr
		);
		ASSERT_TRUE(sameContent.has_value());
		EXPECT_EQ(first->get(), sameContent->get());

		const auto toggledStage = intermediateOf(
			"toggle Quality : { Low, High } = Low;\n"
			"@output (mode = forward, id = \"color\") f32 color;\n"
			"@when (Quality == High) fn Pick() -> f32 { return 1.0; }\n"
			"@when (Quality == Low) fn Pick() -> f32 { return 0.5; }\n"
			"fn main() { color = Pick(); }\n",
			EntryKind::eFragment
		);
		auto high = EffectProfile {};
		high._toggles.emplace_back("Quality", "High");

		const auto lowVariant = resolveStageIr(toggledStage, EffectProfile {}, spec, StageFlagBits::eFragment, cache, true, nullptr);
		const auto highVariant = resolveStageIr(toggledStage, high, spec, StageFlagBits::eFragment, cache, true, nullptr);
		ASSERT_TRUE(lowVariant.has_value() && highVariant.has_value());
		EXPECT_NE(lowVariant->get(), highVariant->get());

		const auto lowText = composeStageIr(toggledStage, EffectProfile {}, spec, StageFlagBits::eFragment, cache);
		const auto highText = composeStageIr(toggledStage, high, spec, StageFlagBits::eFragment, cache);
		ASSERT_TRUE(lowText.has_value() && highText.has_value());
		EXPECT_NE(wordsOf(**lowText), wordsOf(**highText));

		const auto highAgain = resolveStageIr(toggledStage, high, spec, StageFlagBits::eFragment, cache, true, nullptr);
		ASSERT_TRUE(highAgain.has_value());
		EXPECT_EQ(highVariant->get(), highAgain->get());

		/* a toggle the module does not declare is an error, not a cached variant */
		auto unknown = profileOf();
		unknown._toggles.emplace_back("quality", "high");
		EXPECT_FALSE(resolveStageIr(stage, unknown, spec, StageFlagBits::eFragment, cache, true, nullptr).has_value());

		/* every composed derivat owns its own intermediate */
		const auto a = composeStageIr(stage, profile, spec, StageFlagBits::eFragment, cache);
		const auto b = composeStageIr(stage, profile, spec, StageFlagBits::eFragment, cache);
		ASSERT_TRUE(a.has_value() && b.has_value());
		EXPECT_NE((*a)->getIntermediate().get(), (*b)->getIntermediate().get());
		EXPECT_EQ(wordsOf(**a), wordsOf(**b));
	}

	TEST(StageIrTest, ContractFailureReturnsDiagnostics) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(
			"@input (mode = bind, id = \"noclass\") block noclass { f32 a; };\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() { color = f32vec4(noclass.a, 0.0, 0.0, 1.0); }\n",
			EntryKind::eFragment
		);

		auto derivat = composeStageIr(stage, EffectProfile {}, TestSpecification { {} }, StageFlagBits::eFragment, cache);
		ASSERT_FALSE(derivat.has_value());
		ASSERT_FALSE(derivat.error().empty());
		EXPECT_EQ(derivat.error().front().message(), "binding 'noclass' has no class");
		EXPECT_EQ(derivat.error().front().severity(), Severity::eError);
	}

	TEST(StageIrTest, PushConstantSizeComesFromLayout) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(stageSource, EntryKind::eFragment);
		const auto profile = profileOf();
		const auto spec = TestSpecification { {} };

		smr<const ResolvedPipeline> pipeline {};
		const auto derivat = composeStageIr(stage, profile, spec, StageFlagBits::eFragment, cache, &pipeline);
		ASSERT_TRUE(derivat.has_value());
		ASSERT_EQ(pipeline->layouts.front().push.size(), 1uLL);

		const std::array<StageFlagBits, 1> fragmentFlags { StageFlagBits::eFragment };
		const auto artifact = artifactOf(*pipeline, fragmentFlags);
		ASSERT_TRUE(artifact.has_value());

		ASSERT_EQ(artifact->constants.size(), 1uLL);
		EXPECT_EQ(artifact->constants.front().size, pipeline->layouts.front().push.front().size);
		EXPECT_EQ(artifact->constants.front().size, 4uL);
		EXPECT_EQ(artifact->constants.front().offset, 0uL);
		EXPECT_TRUE(artifact->constants.front().stages & StageFlagBits::eFragment);

		/* the uniform lands in set 0 at its layout position */
		ASSERT_EQ(artifact->layout.size(), 1uLL);
		EXPECT_EQ(artifact->layout.front().id, "camera");
		EXPECT_EQ(artifact->layout.front().set, 0uL);
		EXPECT_EQ(artifact->layout.front().type, BindType::eUniformBuffer);
	}

	TEST(StageIrTest, ArtifactLayoutCarriesDescriptorArrayCounts) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(
			"@input (mode = bind, id = \"c\", class = texture) texture2d[4] c;\n"
			"@input (mode = bind, id = \"b\", class = sampler) sampler b;\n"
			"@input (mode = bind, id = \"a\", class = texture) texture2d[] a;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() { color = sample(c[0u], b, f32vec2(0.5)) + sample(a[1u], b, f32vec2(0.5)); }\n",
			EntryKind::eFragment
		);

		smr<const ResolvedPipeline> pipeline {};
		const auto derivat = composeStageIr(stage, profileOf(), TestSpecification { {} }, StageFlagBits::eFragment, cache, &pipeline);
		ASSERT_TRUE(derivat.has_value());

		const std::array<StageFlagBits, 1> fragmentFlags { StageFlagBits::eFragment };
		const auto artifact = artifactOf(*pipeline, fragmentFlags);
		ASSERT_TRUE(artifact.has_value());

		/* by id: the profile adds its own bindings; slots order by class weight, then id */
		auto countOf = [&](const StringView id_) {
			const auto it = std::ranges::find(artifact->layout, id_, &LayoutRecordEntry::id);
			EXPECT_NE(it, artifact->layout.end()) << id_;
			return it == artifact->layout.end() ? 99uL : it->count;
		};
		EXPECT_EQ(countOf("a"), 0uL);
		EXPECT_EQ(countOf("b"), 1uL);
		EXPECT_EQ(countOf("c"), 4uL);

		/* the runtime array keeps its id-ordered place (8.10 #5): runtime `a` sorts before sized `c` */
		const auto find = [&](const StringView id_) {
			return std::ranges::find(artifact->layout, id_, &LayoutRecordEntry::id);
		};
		const auto a = find("a");
		const auto c = find("c");
		ASSERT_NE(a, artifact->layout.end());
		ASSERT_NE(c, artifact->layout.end());
		EXPECT_EQ(a->set, c->set);
		EXPECT_EQ(a->binding + 1uL, c->binding);
	}

	namespace {
		[[nodiscard]] String fragmentUsing(StringView ids_) {
			auto source = String {};
			auto sum = String { "f32vec4(0.0)" };
			for (const auto id : ids_) {
				const String name(1uLL, id);
				source += "@input (mode = bind, id = \"" + name + "\", class = uniform) block " + name +
					" { f32vec4 v; };\n";
				sum += " + " + name + ".v";
			}
			return source + "@output (mode = forward, id = \"color\") f32vec4 color;\nfn main() { color = " + sum + "; }\n";
		}

		struct Composed {
			Vector<smr<StageDerivat>> derivats;
			smr<const ResolvedPipeline> pipeline;
		};

		/* vertex ids, then fragment ids, as one pipeline */
		[[nodiscard]] Result<Composed, Diagnostics> composeUsing(
			StringView vertexIds_,
			StringView fragmentIds_,
			ref<VariantCache> cache_,
			ref<PipelineLayoutCache> layouts_
		) {
			const auto vertex = intermediateOf(fragmentUsing(vertexIds_), EntryKind::eVertex);
			const auto fragment = intermediateOf(fragmentUsing(fragmentIds_), EntryKind::eFragment);
			const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
			const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };

			auto result = Composed {};
			auto composed = composePipelineIr(
				stages,
				flags,
				EffectProfile {},
				TestSpecification { {} },
				cache_,
				layouts_,
				&result.pipeline,
				true,
				{},
				Tier::eDev,
				nullptr
			);

			if (not composed.has_value()) {
				return Unexpected { std::move(composed).error() };
			}

			result.derivats = std::move(composed).value();
			return result;
		}
	}

	namespace {
		/* the stages as one pipeline under a specification declaring `contract_` */
		[[nodiscard]] Result<Vector<smr<StageDerivat>>, Diagnostics> composeDeclared(
			std::span<const Intermediate* const> stages_,
			std::span<const StageFlagBits> flags_,
			StageContract contract_,
			ref<VariantCache> cache_,
			ref<PipelineLayoutCache> layouts_
		) {
			auto spec = SimpleEffectSpecification {};
			spec.setStageContract(std::move(contract_));
			return composePipelineIr(stages_, flags_, EffectProfile {}, spec, cache_, layouts_, nullptr, true, {}, Tier::eDev, nullptr);
		}

		[[nodiscard]] StringView keyOf(ref<const Diagnostics> diags_) {
			return diags_.empty() || diags_.front().code() == nullptr ? StringView {} : StringView { diags_.front().code()->key };
		}
	}

	TEST(StageIrTest, PassContractClassMismatchHasBothLocations) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto fragment = intermediateOf(fragmentUsing("u"), EntryKind::eFragment);
		const std::array<const Intermediate*, 1> stages { &fragment };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };

		const auto composed = composeDeclared(
			stages,
			flags,
			StageContract { .provides = { declared("u", BindClass::eStorageBuffer) }, .requires_ = {} },
			cache,
			layouts
		);
		ASSERT_FALSE(composed.has_value());
		const auto& d = composed.error().front();
		EXPECT_EQ(keyOf(composed.error()), "contract-class-mismatch");
		ASSERT_TRUE(d.primary().is<engine::diag::SourceSpan>());
		EXPECT_FALSE(StringView { d.primary().as<engine::diag::SourceSpan>().file }.ends_with("StageComposerIrTest.cpp"));
		ASSERT_EQ(d.labels().size(), 1uz);
		ASSERT_TRUE(d.labels().front().at.is<engine::diag::SourceSpan>());
		EXPECT_TRUE(StringView { d.labels().front().at.as<engine::diag::SourceSpan>().file }.ends_with("StageComposerIrTest.cpp"))
			<< d.labels().front().at.as<engine::diag::SourceSpan>().file;
	}

	TEST(StageIrTest, PassContractMissingOutputFails) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto fragment = intermediateOf(fragmentUsing(""), EntryKind::eFragment);
		const std::array<const Intermediate*, 1> stages { &fragment };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };

		const auto composed = composeDeclared(
			stages,
			flags,
			StageContract { .provides = {}, .requires_ = { declared("normal") } },
			cache,
			layouts
		);
		ASSERT_FALSE(composed.has_value());
		EXPECT_EQ(keyOf(composed.error()), "missing-stage-output");
	}

	TEST(StageIrTest, PassContractRequiresOnlyExportStage) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto vertex = intermediateOf(fragmentUsing(""), EntryKind::eVertex);
		const auto fragment = intermediateOf(
			"@output (mode = forward, id = \"normal\") f32vec4 normal;\nfn main() { normal = f32vec4(0.0); }\n",
			EntryKind::eFragment
		);
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };

		const auto composed = composeDeclared(
			stages,
			flags,
			StageContract { .provides = {}, .requires_ = { declared("normal") } },
			cache,
			layouts
		);
		EXPECT_TRUE(composed.has_value()) << (composed.has_value() ? "" : composed.error().front().message());
	}

	TEST(StageIrTest, PassContractRequiredOutputSurvivesTargetSlice) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto fragment = intermediateOf(
			"@output (mode = forward, id = \"color\") f32vec4 color;\n@output (mode = forward, id = \"normal\") f32vec4 normal;\n"
			"fn main() { color = f32vec4(0.0); normal = f32vec4(1.0); }\n",
			EntryKind::eFragment
		);
		const std::array<const Intermediate*, 1> stages { &fragment };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };

		auto symbol = make_smr<Symbol>(new Symbol {});
		symbol->symbolName = "color";
		Vector<smr<const Symbol>> targets {};
		targets.emplace_back(std::move(symbol).into<const Symbol>());
		auto spec = SimpleEffectSpecification { std::move(targets) };
		spec.setStageContract(StageContract { .provides = {}, .requires_ = { declared("normal") } });

		const auto composed = composePipelineIr(stages, flags, EffectProfile {}, spec, cache, layouts, nullptr, true, {}, Tier::eDev, nullptr);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();
		EXPECT_TRUE(textOf(*composed->front()).contains("normal")) << textOf(*composed->front());
	}

	TEST(StageIrTest, PassContractLeavesUnnamedBindingsSelfProvided) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto fragment = intermediateOf(fragmentUsing("um"), EntryKind::eFragment);
		const std::array<const Intermediate*, 1> stages { &fragment };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };

		const auto composed = composeDeclared(
			stages,
			flags,
			StageContract { .provides = { declared("u", BindClass::eUniformBuffer) }, .requires_ = {} },
			cache,
			layouts
		);
		EXPECT_TRUE(composed.has_value()) << (composed.has_value() ? "" : composed.error().front().message());
	}

	TEST(StageIrTest, PassContractIsPartOfTheKey) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto fragment = intermediateOf(fragmentUsing("u"), EntryKind::eFragment);
		const std::array<const Intermediate*, 1> stages { &fragment };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };

		const auto storage = [] { return StageContract { .provides = { declared("u", BindClass::eStorageBuffer) }, .requires_ = {} }; };
		const auto uniform = [] { return StageContract { .provides = { declared("u", BindClass::eUniformBuffer) }, .requires_ = {} }; };

		EXPECT_FALSE(composeDeclared(stages, flags, storage(), cache, layouts).has_value());
		const auto passed = composeDeclared(stages, flags, uniform(), cache, layouts);
		EXPECT_TRUE(passed.has_value()) << (passed.has_value() ? "" : passed.error().front().message());
		EXPECT_FALSE(composeDeclared(stages, flags, storage(), cache, layouts).has_value());

		/* a type name is part of the key too */
		const auto untyped = composeDeclared(
			stages,
			flags,
			StageContract { .provides = uniform().provides, .requires_ = { declared("color") } },
			cache,
			layouts
		);
		EXPECT_TRUE(untyped.has_value()) << (untyped.has_value() ? "" : untyped.error().front().message());
		const auto typed = composeDeclared(
			stages,
			flags,
			StageContract { .provides = uniform().provides, .requires_ = { declared("color", BindClass::eNone, "nope") } },
			cache,
			layouts
		);
		ASSERT_FALSE(typed.has_value());
		EXPECT_EQ(keyOf(typed.error()), "contract-type-mismatch");

		/* where the pass declared an entry is not: the same contract on another line hits the cached variant */
		auto first = SimpleEffectSpecification {};
		first.setStageContract(uniform());
		auto second = SimpleEffectSpecification {};
		second.setStageContract(StageContract { .provides = { declared("u", BindClass::eUniformBuffer) }, .requires_ = {} });
		const auto a = resolveStageIr(fragment, EffectProfile {}, first, StageFlagBits::eFragment, cache, true, nullptr);
		const auto b = resolveStageIr(fragment, EffectProfile {}, second, StageFlagBits::eFragment, cache, true, nullptr);
		ASSERT_TRUE(a.has_value() && b.has_value());
		EXPECT_EQ(a->get(), b->get());
	}

	TEST(StageIrTest, ComputeEffectComposesToAComputeArtifact) {
		auto cache = VariantCache {};
		const auto stage = intermediateOf(
			"@input (mode = bind, id = \"src\", class = storage, access = read) block src { u32[] values; };\n"
			"@output (mode = bind, id = \"dst\", class = storage, access = write) block dst { u32[] values; };\n"
			"@input (mode = bind, id = \"count\", class = push) block count { u32 n; };\n"
			"@compute (local_size = [64, 1, 1])\n"
			"fn main() {\n"
			"\tlet i = global_invocation_id.x;\n"
			"\tif (i < count.n) { dst.values[i] = src.values[i] * 3u + i; }\n"
			"}\n",
			EntryKind::eCompute
		);
		const auto profile = EffectProfile {};
		const auto spec = TestSpecification { {} };

		smr<const ResolvedPipeline> pipeline {};
		const auto derivat = composeStageIr(stage, profile, spec, StageFlagBits::eCompute, cache, &pipeline);
		ASSERT_TRUE(derivat.has_value()) << derivat.error().front().message();

		ASSERT_NE(pipeline, nullptr);
		const std::array<StageFlagBits, 1> computeFlags { StageFlagBits::eCompute };
		const auto artifact = artifactOf(*pipeline, computeFlags);
		ASSERT_TRUE(artifact.has_value());
		EXPECT_EQ(artifact->kind, PipelineKind::eCompute);

		const auto dst = std::ranges::find_if(artifact->layout, [](const auto& entry_) { return entry_.id == "dst"; });
		ASSERT_NE(dst, artifact->layout.end());
		EXPECT_EQ(dst->type, BindType::eStorageBuffer);

		ASSERT_EQ(artifact->interfaces.size(), 1uz);
		const auto out = std::ranges::find_if(artifact->interfaces.front().entries, [](const auto& entry_) { return entry_.id == "dst"; });
		ASSERT_NE(out, artifact->interfaces.front().entries.end());
		EXPECT_FALSE(out->input);
		EXPECT_TRUE(isValidArtifact(*artifact));
	}

	TEST(StageIrTest, DifferentIdsInStagesGetDistinctSlots) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeUsing("a", "b", cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> vfFlags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, vfFlags);
		ASSERT_TRUE(artifact.has_value());

		/* sorted by id over the pipeline: a = binding 0, b = binding 1 */
		ASSERT_EQ(artifact->layout.size(), 2uLL);
		EXPECT_EQ(artifact->layout[0].id, "a");
		EXPECT_EQ(artifact->layout[1].id, "b");
	}

	TEST(StageIrTest, MixedComputeEffectFailsTheArtifact) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeUsing("a", "b", cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> mixed { StageFlagBits::eVertex, StageFlagBits::eCompute };
		const auto artifact = artifactOf(*composed->pipeline, mixed);
		ASSERT_FALSE(artifact.has_value());
		EXPECT_EQ(artifact.error().front().message(), "a compute stage cannot be mixed with other stages");
	}

	TEST(StageIrTest, StageWithoutPrefixOfPipelineBindingsLaysOut) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};

		/* vertex {b} is not a prefix of the union {a, b} */
		const auto composed = composeUsing("b", "ab", cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> vfFlags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, vfFlags);
		ASSERT_TRUE(artifact.has_value());
		ASSERT_EQ(artifact->layout.size(), 2uLL);
		EXPECT_EQ(artifact->layout[0].id, "a");
		EXPECT_EQ(artifact->layout[1].id, "b");
	}

	TEST(StageIrTest, VertexAndFragmentWithInterleavedBindingsLayOut) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};

		/* camera = c, model = m, lights = l, textures = t: union c, l, m, t; the vertex stage skips l */
		const auto composed = composeUsing("cm", "clt", cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> vfFlags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, vfFlags);
		ASSERT_TRUE(artifact.has_value());
		ASSERT_EQ(artifact->layout.size(), 4uLL);

		const std::array<StringView, 4> expected { "c", "l", "m", "t" };
		for (size_t idx = 0uLL; idx < expected.size(); ++idx) {
			EXPECT_EQ(artifact->layout[idx].id, expected[idx]);
		}
	}

	TEST(StageIrTest, MismatchedVaryingFailsCompose) {
		const auto vertex = intermediateOf(
			"@output (mode = forward, id = \"uv\") f32vec3 uv;\nfn main() { uv = f32vec3(0.0); position = f32vec4(0.0); }\n",
			EntryKind::eVertex
		);
		const auto fragment = intermediateOf(
			"@input (mode = forward, id = \"uv\") f32vec2 uv;\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() { color = f32vec4(uv, 0.0, 1.0); }\n",
			EntryKind::eFragment
		);

		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto composed = composePipelineIr(stages, flags, EffectProfile {}, TestSpecification { {} }, cache, layouts, nullptr, true, {}, Tier::eDev, nullptr);
		ASSERT_FALSE(composed.has_value());
		const auto& message = composed.error().front().message();
		EXPECT_TRUE(message.contains("'uv'") && message.contains("f32vec2") && message.contains("f32vec3")) << message;

		/* same stages with a legacy text stage between them (follows = false): no chain check across the gap */
		auto gapLayouts = PipelineLayoutCache {};
		const std::array<u8, 2> follows { 1u, 0u };
		const auto gap = composePipelineIr(
			stages,
			flags,
			EffectProfile {},
			TestSpecification { {} },
			cache,
			gapLayouts,
			nullptr,
			true,
			follows,
			Tier::eDev,
			nullptr
		);
		EXPECT_TRUE(gap.has_value()) << (gap.has_value() ? "" : gap.error().front().message());
	}

	TEST(StageIrTest, ConsumerInputTakesProducerOutputLocation) {
		const auto vertex = intermediateOf(
			"@output (mode = forward, id = \"a\") f32vec4 a;\n@output (mode = forward, id = \"b\") f32vec4 b;\n"
			"@output (mode = forward, id = \"c\") f32vec4 c;\n"
			"fn main() { a = f32vec4(0.0); b = f32vec4(1.0); c = f32vec4(2.0); position = f32vec4(0.0); }\n",
			EntryKind::eVertex
		);
		const auto fragment = intermediateOf(
			"@input (mode = forward, id = \"c\") f32vec4 c;\n@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() { color = c; }\n",
			EntryKind::eFragment
		);

		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto composed = composePipelineIr(stages, flags, EffectProfile {}, TestSpecification { {} }, cache, layouts, nullptr, true, {}, Tier::eDev, nullptr);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();
		const auto vertexText = textOf(*(*composed)[0]);
		const auto fragmentText = textOf(*(*composed)[1]);
		EXPECT_TRUE(vertexText.contains("location out 2")) << vertexText;
		EXPECT_TRUE(fragmentText.contains("location in 2")) << fragmentText;
		EXPECT_FALSE(fragmentText.contains("location in 0")) << fragmentText;

		/* same stages, not directly following: the cached layout must not be reused */
		const std::array<u8, 2> apart { 1u, 0u };
		const auto split = composePipelineIr(
			stages,
			flags,
			EffectProfile {},
			TestSpecification { {} },
			cache,
			layouts,
			nullptr,
			true,
			apart,
			Tier::eDev,
			nullptr
		);
		ASSERT_TRUE(split.has_value()) << split.error().front().message();
		const auto splitText = textOf(*(*split)[1]);
		EXPECT_TRUE(splitText.contains("location in 0")) << splitText;
	}

	TEST(StageIrTest, EmptyStageListIsAnError) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composePipelineIr({}, {}, EffectProfile {}, TestSpecification { {} }, cache, layouts, nullptr, true, {}, Tier::eDev, nullptr);
		ASSERT_FALSE(composed.has_value());
		EXPECT_EQ(composed.error().front().severity(), Severity::eError);
	}

	TEST(StageIrTest, SharedCameraAcrossStagesComposes) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};

		/* alone, b would be binding 0 in the fragment stage; the pipeline gives it one slot in both */
		const auto composed = composeUsing("ab", "b", cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const auto& vertexSlots = composed->pipeline->layouts[0].slots;
		const auto& fragmentSlots = composed->pipeline->layouts[1].slots;
		ASSERT_EQ(fragmentSlots.size(), 1uLL);

		const auto shared = std::ranges::find_if(vertexSlots, [](const auto& s_) { return s_.id == "b"; });
		ASSERT_NE(shared, vertexSlots.end());
		EXPECT_EQ(shared->binding, fragmentSlots.front().binding);
		EXPECT_EQ(shared->set, fragmentSlots.front().set);

		const std::array<StageFlagBits, 2> vfFlags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, vfFlags);
		ASSERT_TRUE(artifact.has_value());
		EXPECT_EQ(artifact->layout.size(), 2uLL);
	}

	TEST(StageIrTest, SecondPipelineComposeHitsLayoutCache) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};

		const auto first = composeUsing("ab", "b", cache, layouts);
		const auto second = composeUsing("ab", "b", cache, layouts);
		ASSERT_TRUE(first.has_value() && second.has_value());
		EXPECT_EQ(first->pipeline.get(), second->pipeline.get());

		/* every composed derivat owns its own intermediate */
		EXPECT_NE(first->derivats[1]->getIntermediate().get(), second->derivats[1]->getIntermediate().get());
		EXPECT_EQ(wordsOf(*first->derivats[1]), wordsOf(*second->derivats[1]));

		/* other stage content is another pipeline */
		const auto other = composeUsing("ab", "a", cache, layouts);
		ASSERT_TRUE(other.has_value());
		EXPECT_NE(first->pipeline.get(), other->pipeline.get());
	}

	TEST(StageIrTest, PipelineHitResolvesNoStage) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto first = composeUsing("ab", "b", cache, layouts);
		ASSERT_TRUE(first.has_value());

		auto untouched = VariantCache {};
		const auto second = composeUsing("ab", "b", untouched, layouts);
		ASSERT_TRUE(second.has_value());
		EXPECT_EQ(first->pipeline.get(), second->pipeline.get());
		for (const auto& stage : second->pipeline->stages) {
			EXPECT_EQ(untouched.find(stage->key), nullptr);
		}
	}

	TEST(StageIrTest, DistinctPushIdsPublishTheirOffset) {
		const auto pushStage = [](StringView id_, EntryKind entry_) {
			const auto id = String { id_ };
			return intermediateOf(
				"@input (mode = bind, id = \"" + id + "\", class = push) block " + id + " { u32 v; };\n"
				"@output (mode = forward, id = \"color\") f32vec4 color;\n"
				"fn main() { color = f32vec4(f32(" + id + ".v)); }\n",
				entry_
			);
		};
		const auto vertex = pushStage("a", EntryKind::eVertex);
		const auto fragment = pushStage("b", EntryKind::eFragment);
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };

		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		smr<const ResolvedPipeline> pipeline {};
		auto derivats = composePipelineIr(stages, flags, EffectProfile {}, TestSpecification { {} }, cache, layouts, &pipeline, true, {}, Tier::eDev, nullptr);
		ASSERT_TRUE(derivats.has_value()) << derivats.error().front().message();

		ASSERT_EQ(pipeline->layouts[1].push.size(), 1uLL);
		EXPECT_EQ(pipeline->layouts[1].push.front().offset, 4uL);
		// the push member is the only offset member in either stage: 0 for the first id, 4 for the second
		EXPECT_EQ(memberOffsets(*(*derivats)[0]), (Vector<u32> { 0uL })) << disassembly(*(*derivats)[0]);
		EXPECT_EQ(memberOffsets(*(*derivats)[1]), (Vector<u32> { 4uL })) << disassembly(*(*derivats)[1]);

		const auto artifact = artifactOf(*pipeline, flags);
		ASSERT_TRUE(artifact.has_value());
		ASSERT_EQ(artifact->constants.size(), 2uLL);
		EXPECT_EQ(artifact->constants[1].offset, 4uL);
	}

	TEST(StageIrTest, TargetSymbolsOnlySliceTheExportStage) {
		auto cache = VariantCache {};
		const auto vertex = intermediateOf(
			"@output (mode = forward, id = \"uv\") f32vec2 uv;\n"
			"fn main() { uv = f32vec2(0.0, 1.0); }\n",
			EntryKind::eVertex
		);
		const auto fragment = intermediateOf(stageSource, EntryKind::eFragment);
		const auto spec = TestSpecification { { "color" } };
		const auto profile = profileOf();
		auto layouts = PipelineLayoutCache {};

		/* the export stage is the last one: the vertex stage keeps its varying although the target names a fragment output */
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto both = composePipelineIr(stages, flags, profile, spec, cache, layouts, nullptr, true, {}, Tier::eDev, nullptr);
		ASSERT_TRUE(both.has_value()) << both.error().front().message();
		EXPECT_TRUE(textOf(*(*both)[0]).contains("uv")) << textOf(*(*both)[0]);
		EXPECT_FALSE(textOf(*(*both)[1]).contains("other")) << textOf(*(*both)[1]);

		/* alone, the vertex stage is the export stage and would fail */
		EXPECT_FALSE(composeStageIr(vertex, EffectProfile {}, spec, StageFlagBits::eVertex, cache).has_value());

		/* the same fragment ahead of another stage keeps every output */
		const std::array<const Intermediate*, 2> inner { &fragment, &fragment };
		const std::array<StageFlagBits, 2> innerFlags { StageFlagBits::eFragment, StageFlagBits::eFragment };
		const auto kept = composePipelineIr(inner, innerFlags, profile, spec, cache, layouts, nullptr, true, {}, Tier::eDev, nullptr);
		ASSERT_TRUE(kept.has_value()) << kept.error().front().message();
		EXPECT_TRUE(textOf(*(*kept)[0]).contains("other")) << textOf(*(*kept)[0]);

		/* a legacy text stage after the ir stages is the export stage: nothing here is sliced */
		const auto notLast = composePipelineIr(
			stages,
			flags,
			profile,
			spec,
			cache,
			layouts,
			nullptr,
			false,
			{},
			Tier::eDev,
			nullptr
		);
		ASSERT_TRUE(notLast.has_value()) << notLast.error().front().message();
		EXPECT_TRUE(textOf(*(*notLast)[1]).contains("other")) << textOf(*(*notLast)[1]);
	}

	namespace {
		/* vertex with two attributes (color as rgba8 at location 1 / offset 8, position as f32vec3 at location 0 / offset 0) and a fragment writing a storage buffer */
		[[nodiscard]] Result<Composed, Diagnostics> composeVertexAndStorage(
			ref<VariantCache> cache_,
			ref<PipelineLayoutCache> layouts_,
			const s32 colorOffset_ = 8L
		) {
			auto vertex = intermediateOf(
				"@input (mode = bind, id = \"u\", class = uniform) block u { f32vec4 v; };\n"
				"@input (mode = forward, id = \"vertex-color\") f32vec4 color;\n"
				"@input (mode = forward, id = \"vertex-position\") f32vec3 local;\n"
				"@output (mode = forward, id = \"forwarded\") f32vec4 forwarded;\n"
				"fn main() { forwarded = color + u.v; position = f32vec4(local, 1.0); }\n",
				EntryKind::eVertex
			);
			const auto attribute = [&](StringView id_, s32 location_, s32 offset_, s32 format_) {
				auto var = make_uptr<Variable>();
				var->annotation = make_uptr<VkBindLocationAnnotation>(
					-1L,
					location_,
					offset_,
					make_uptr<SymbolIdAnnotation>(String { id_ }),
					format_
				);
				vertex.rep.globalScope.inbound.push_back(std::move(var));
			};

			attribute("vertex-color", 1L, colorOffset_, static_cast<s32>(vk::Format::eR8G8B8A8Unorm));
			attribute("vertex-position", 0L, 0L, -1L);

			const auto fragment = intermediateOf(
				"@input (mode = forward, id = \"forwarded\") f32vec4 forwarded;\n"
				"@output (mode = bind, id = \"o\", class = storage) block o { f32 x; };\n"
				"fn main() { o.x = forwarded.x; }\n",
				EntryKind::eFragment
			);
			const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
			const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };

			auto result = Composed {};
			auto composed = composePipelineIr(stages, flags, EffectProfile {}, TestSpecification { {} }, cache_, layouts_, &result.pipeline, true, {}, Tier::eDev, nullptr);
			if (not composed.has_value()) {
				return Unexpected { std::move(composed).error() };
			}

			result.derivats = std::move(composed).value();
			return result;
		}
	}

	TEST(StageIrTest, VertexFormatSuppliedByStageWinsOverShaderType) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_TRUE(artifact.has_value()) << artifact.error().front().message();

		const auto formatOf = [&](StringView id_) {
			const auto found = std::ranges::find(artifact->vertexInput.attributes, id_, &VertexAttributeRecord::id);
			return found != artifact->vertexInput.attributes.end() ? static_cast<vk::Format>(found->format) : vk::Format::eUndefined;
		};

		EXPECT_EQ(formatOf("vertex-color"), vk::Format::eR8G8B8A8Unorm);
		EXPECT_EQ(formatOf("vertex-position"), vk::Format::eR32G32B32Sfloat);
	}

	TEST(StageIrTest, ArtifactLayoutMatchesBindLayoutAndKeepsWrittenStorageType) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_TRUE(artifact.has_value()) << artifact.error().front().message();

		/* oracle: one set, `u` (uniform) then `o` (written storage buffer) */
		const auto expected = Vector<LayoutRecordEntry> {
			{ "u", 0uL, 0uL, BindType::eUniformBuffer },
			{ "o", 0uL, 1uL, BindType::eStorageBuffer }
		};

		ASSERT_EQ(artifact->layout.size(), expected.size());
		for (size_t idx = 0uLL; idx < expected.size(); ++idx) {
			EXPECT_EQ(artifact->layout[idx].id, expected[idx].id);
			EXPECT_EQ(artifact->layout[idx].set, expected[idx].set);
			EXPECT_EQ(artifact->layout[idx].binding, expected[idx].binding);
			EXPECT_EQ(artifact->layout[idx].type, expected[idx].type);
		}
	}

	TEST(StageIrTest, ArtifactVertexInputIsTheExpectedRecord) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_TRUE(artifact.has_value()) << artifact.error().front().message();

		/* hard-coded oracle: locations are numbered by sorted id (color, position) as in the legacy link; rgba8 selects the ui stride */
		ASSERT_EQ(artifact->vertexInput.attributes.size(), 2uLL);
		EXPECT_EQ(
			artifact->vertexInput.attributes[0],
			(VertexAttributeRecord { "vertex-color", 0uL, 8uL, static_cast<u32>(vk::Format::eR8G8B8A8Unorm) })
		);
		EXPECT_EQ(
			artifact->vertexInput.attributes[1],
			(VertexAttributeRecord { "vertex-position", 1uL, 0uL, static_cast<u32>(vk::Format::eR32G32B32Sfloat) })
		);
		EXPECT_EQ(artifact->vertexInput.stride, static_cast<u32>(sizeof(engine::graphics::uivertex)));
	}

	TEST(StageIrTest, ArtifactCarriesTheVertexLocationAndOffset) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts, 12L);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_TRUE(artifact.has_value()) << artifact.error().front().message();

		ASSERT_EQ(artifact->vertexInput.attributes.size(), 2uLL);
		EXPECT_EQ(artifact->vertexInput.attributes[0].id, "vertex-color");
		EXPECT_EQ(artifact->vertexInput.attributes[0].location, 0uL);
		EXPECT_EQ(artifact->vertexInput.attributes[0].offset, 12uL);
	}

	TEST(StageIrTest, ArtifactRejectsFlagsThatDisagreeWithTheInterfaces) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> swapped { StageFlagBits::eFragment, StageFlagBits::eVertex };
		const auto artifact = artifactOf(*composed->pipeline, swapped);
		ASSERT_FALSE(artifact.has_value());
		EXPECT_FALSE(artifact.error().empty());
	}

	TEST(StageIrTest, ArtifactRejectsVertexInputWithoutOffset) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		/* composition owns the offsets, so drop the vertex stage's after composition */
		const_cast<ResolvedPipeline&>(*composed->pipeline).vertexOffsets.front().clear();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_FALSE(artifact.has_value());
		EXPECT_FALSE(artifact.error().empty());
	}

	TEST(StageIrTest, ArtifactRejectsAnOutOfBoundsVertexOffset) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts, 100000L);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		const auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_FALSE(artifact.has_value());
		EXPECT_FALSE(artifact.error().empty());
	}

	TEST(StageIrTest, ArtifactMergesPushRangesAndNumbersSpecConstantsThroughTheStore) {
		const auto vertex = intermediateOf(
			"@input (mode = bind, id = \"p\", class = push) block p { u32 v; };\n"
			"fn main() { position = f32vec4(f32(p.v)); }\n",
			EntryKind::eVertex
		);
		const auto fragment = intermediateOf(
			"@spec (id = \"quality\") const Q: u32 = 4u;\n"
			"@input (mode = bind, id = \"p\", class = push) block p { u32 v; };\n"
			"@output (mode = forward, id = \"color\") f32vec4 color;\n"
			"fn main() { color = f32vec4(f32(p.v + Q)); }\n",
			EntryKind::eFragment
		);
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };

		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		smr<const ResolvedPipeline> pipeline {};
		auto derivats = composePipelineIr(stages, flags, EffectProfile {}, TestSpecification { {} }, cache, layouts, &pipeline, true, {}, Tier::eDev, nullptr);
		ASSERT_TRUE(derivats.has_value()) << derivats.error().front().message();

		auto artifact = artifactOf(*pipeline, flags);
		ASSERT_TRUE(artifact.has_value()) << artifact.error().front().message();

		ASSERT_EQ(artifact->constants.size(), 1uLL);
		EXPECT_EQ(artifact->constants.front().offset, 0uL);
		EXPECT_EQ(artifact->constants.front().size, 4uL);
		EXPECT_EQ(
			static_cast<u8>(artifact->constants.front().stages.unwrap),
			static_cast<u8>(static_cast<u8>(StageFlagBits::eVertex) | static_cast<u8>(StageFlagBits::eFragment))
		);
		ASSERT_EQ(artifact->specConstants.size(), 1uLL);
		EXPECT_EQ(artifact->specConstants.front(), (SpecConstantRecord { "quality", 0uL }));

		auto key = PipelineKey {};
		key.stages.push_back({ 1uLL, 2uLL, 3uLL });
		key.stages.push_back({ 2uLL, 0uLL, 0uLL });
		key.follows = 1uLL;

		auto store = ArtifactStore {};
		store.insert(key, PipelineArtifact { *artifact });
		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		const auto found = loaded.find(key);
		ASSERT_NE(found, nullptr);
		ASSERT_EQ(found->layout.size(), artifact->layout.size());
		for (size_t idx = 0uLL; idx < found->layout.size(); ++idx) {
			EXPECT_EQ(found->layout[idx].id, artifact->layout[idx].id);
			EXPECT_EQ(found->layout[idx].set, artifact->layout[idx].set);
			EXPECT_EQ(found->layout[idx].binding, artifact->layout[idx].binding);
			EXPECT_EQ(found->layout[idx].type, artifact->layout[idx].type);
		}

		ASSERT_EQ(found->constants.size(), artifact->constants.size());
		EXPECT_EQ(found->constants.front().offset, artifact->constants.front().offset);
		EXPECT_EQ(found->constants.front().size, artifact->constants.front().size);
		EXPECT_EQ(found->constants.front().stages.unwrap, artifact->constants.front().stages.unwrap);
		EXPECT_EQ(found->specConstants, artifact->specConstants);
		EXPECT_EQ(found->vertexInput, artifact->vertexInput);
		EXPECT_EQ(found->flags, artifact->flags);
		EXPECT_EQ(found->stages, artifact->stages);
		EXPECT_EQ(found->interfaces.size(), artifact->interfaces.size());
	}

	TEST(StageIrTest, ProducedArtifactPassesTheStoreLoader) {
		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto composed = composeVertexAndStorage(cache, layouts);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };
		auto artifact = artifactOf(*composed->pipeline, flags);
		ASSERT_TRUE(artifact.has_value()) << artifact.error().front().message();

		auto key = PipelineKey {};
		key.stages.push_back({ 1uLL, 2uLL, 3uLL });
		key.stages.push_back({ 2uLL, 0uLL, 0uLL });
		key.follows = 1uLL;

		auto store = ArtifactStore {};
		store.insert(key, PipelineArtifact { *artifact });
		const auto loaded = ArtifactStore::load(store.serialize(), currentFingerprint());
		ASSERT_EQ(loaded.size(), 1uz);

		const auto found = loaded.find(key);
		ASSERT_NE(found, nullptr);
		EXPECT_EQ(found->layout.size(), artifact->layout.size());
		EXPECT_EQ(found->vertexInput, artifact->vertexInput);
		EXPECT_EQ(found->stages, artifact->stages);
	}

	TEST(StageIrTest, EffectDescribesOneInterfacePerStage) {
		const auto stageOf = [](StageFlagBits flags_, EntryKind entry_) {
			auto intermediate = make_smr<Intermediate>(new Intermediate {});
			intermediate->interface.stage = entry_;
			auto stage = make_smr<Stage>(new Stage { std::move(flags_) });
			stage->setIntermediate(std::move(intermediate));
			return stage;
		};

		const auto effect = AccelerationEffect {
			Guid {},
			"Test",
			Vector<smr<Stage>> { stageOf(StageFlagBits::eVertex, EntryKind::eVertex), stageOf(StageFlagBits::eFragment, EntryKind::eFragment) }
		};
		const auto interfaces = describeInterfaces(effect);
		ASSERT_EQ(interfaces.size(), 2uz);
		EXPECT_EQ(interfaces[0].stage, EntryKind::eVertex);
		EXPECT_EQ(interfaces[1].stage, EntryKind::eFragment);
	}

	TEST(StageIrTest, ComposeWithoutStagesOrIrReturnsNone) {
		class Pipe final :
			public AccelerationPipeline {
		public:
			explicit Pipe(smr<const AccelerationEffect> effect_) :
				AccelerationPipeline(std::move(effect_)) {}
		};

		/* the legacy path logs, and the gate's logger is not up outside the engine */
		Logger::destroy();
		Logger::setup();
		const auto composer = StageComposer {};
		const smr<const EffectProfile> profile {};
		const smr<const EffectSpecification> spec {};

		auto empty = smr<AccelerationPipeline> { make_smr<Pipe>(make_smr<AccelerationEffect>(Guid {}, "Empty", Vector<smr<Stage>> {})) };
		EXPECT_FALSE(composer.compose(profile, spec, empty, Tier::eBuild, nullptr).has_value());

		/* a stage without an ir intermediate is a legacy text stage */
		smr<AccelerationPipeline> legacy = make_smr<Pipe>(
			make_smr<AccelerationEffect>(
				Guid {},
				"Legacy",
				Vector<smr<Stage>> { make_smr<Stage>(new Stage { StageFlagBits::eFragment }) }
			)
		);
		EXPECT_FALSE(composer.compose(profile, spec, legacy, Tier::eBuild, nullptr).has_value());
	}

	TEST(StageIrTest, MaterialSuppliesDeclaredFunction) {
		const auto material = materialOf();
		const auto without = resolveWith(surfaceStageSource, nullptr);
		ASSERT_FALSE(without.has_value());
		ASSERT_NE(without.error().front().code(), nullptr);
		EXPECT_EQ(StringView { without.error().front().code()->key }, "missing-variant-body");

		const auto with = resolveWith(surfaceStageSource, material.get());
		ASSERT_TRUE(with.has_value()) << with.error().front().message();

		/* the same name with another signature is not the declared function */
		const auto other = materialOf("fn surface(x: f32) -> f32 { return x; }\n");
		const auto mismatched = resolveWith(surfaceStageSource, other.get());
		ASSERT_FALSE(mismatched.has_value());
		EXPECT_EQ(StringView { mismatched.error().front().code()->key }, "missing-variant-body");
	}

	TEST(StageIrTest, MaterialReplacesDefault) {
		const auto material = materialOf();
		auto cache = VariantCache {};
		const auto stage = intermediateOf(defaultStageSource, EntryKind::eFragment);
		auto layouts = PipelineLayoutCache {};
		const std::array<const Intermediate*, 1> stages { &stage };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };
		const auto composed = composePipelineIr(
			stages,
			flags,
			profileOf(),
			TestSpecification { {} },
			cache,
			layouts,
			nullptr,
			true,
			{},
			Tier::eDev,
			material.get()
		);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();

		const auto text = disassembly(*composed->front());
		EXPECT_TRUE(text.contains("OpConstant %float 0.25\n")) << text;
		EXPECT_FALSE(text.contains("OpConstant %float 0.75\n")) << text;
		/* the material joins as a whole; what the stage does not reach is dropped */
		EXPECT_FALSE(text.contains("OpConstant %float 0.125\n")) << text;
	}

	TEST(StageIrTest, MaterialWithoutASurfaceBodyIsNotTaken) {
		const auto material = materialOf("#include <Surface>\nfn surface(p: SurfaceInput) -> Surface;\n");
		const auto without = pipelineKeyWith(defaultStageSource, nullptr);
		const auto with = pipelineKeyWith(defaultStageSource, material.get());
		ASSERT_TRUE(without.has_value()) << without.error().front().message();
		ASSERT_TRUE(with.has_value()) << with.error().front().message();
		EXPECT_EQ(*with, *without);

		auto cache = VariantCache {};
		auto layouts = PipelineLayoutCache {};
		const auto stage = intermediateOf(defaultStageSource, EntryKind::eFragment);
		const std::array<const Intermediate*, 1> stages { &stage };
		const std::array<StageFlagBits, 1> flags { StageFlagBits::eFragment };
		const auto composed = composePipelineIr(
			stages,
			flags,
			profileOf(),
			TestSpecification { {} },
			cache,
			layouts,
			nullptr,
			true,
			{},
			Tier::eDev,
			material.get()
		);
		ASSERT_TRUE(composed.has_value()) << composed.error().front().message();
		const auto text = disassembly(*composed->front());
		EXPECT_TRUE(text.contains("OpConstant %float 0.75\n")) << text;
	}

	TEST(StageIrTest, SharedStructMergesOnce) {
		const auto material = materialOf();
		const auto resolved = resolveWith(surfaceStageSource, material.get());
		ASSERT_TRUE(resolved.has_value()) << resolved.error().front().message();
		EXPECT_EQ(std::ranges::count((*resolved)->mod.types, "Surface", &TypeDesc::name), 1);
	}

	TEST(StageIrTest, ProfileBodyWins) {
		const auto material = materialOf();
		const auto profile = profileOf(
			"#include <Surface>\n"
			"fn surface(p: SurfaceInput) -> Surface { return Surface(f32vec4(0.5) * p.scale); }\n"
		);
		const auto without = resolveWith(surfaceStageSource, nullptr, profile);
		const auto with = resolveWith(surfaceStageSource, material.get(), profile);
		ASSERT_TRUE(without.has_value()) << without.error().front().message();
		ASSERT_TRUE(with.has_value()) << with.error().front().message();
		EXPECT_EQ((*with)->key, (*without)->key);
	}

	TEST(StageIrTest, StageWithoutUseIsUntouched) {
		const auto material = materialOf();
		const auto without = pipelineKeyWith(stageSource, nullptr, StageFlagBits::eVertex);
		const auto with = pipelineKeyWith(stageSource, material.get(), StageFlagBits::eVertex);
		ASSERT_TRUE(without.has_value()) << without.error().front().message();
		ASSERT_TRUE(with.has_value()) << with.error().front().message();
		EXPECT_EQ(*with, *without);
		EXPECT_TRUE(resolveWith(stageSource, material.get()).has_value());
	}

	TEST(StageIrTest, MaterialTouchesOnlyTheStageThatUsesIt) {
		const auto material = materialOf();
		const auto vertex = intermediateOf("fn main() { position = f32vec4(0.0); }\n", EntryKind::eVertex);
		const auto fragment = intermediateOf(defaultStageSource, EntryKind::eFragment);
		const std::array<const Intermediate*, 2> stages { &vertex, &fragment };
		const std::array<StageFlagBits, 2> flags { StageFlagBits::eVertex, StageFlagBits::eFragment };

		const auto compose = [&](ptr<const MaterialFunctionSet> material_) {
			auto cache = VariantCache {};
			auto layouts = PipelineLayoutCache {};
			return composePipelineIr(
				stages,
				flags,
				profileOf(),
				TestSpecification { {} },
				cache,
				layouts,
				nullptr,
				true,
				{},
				Tier::eDev,
				material_
			);
		};
		const auto keyOf = [](ref<const Intermediate> stage_, const StageFlagBits flag_, ptr<const MaterialFunctionSet> material_) {
			auto cache = VariantCache {};
			const auto resolved = resolveStageIr(stage_, profileOf(), TestSpecification { {} }, flag_, cache, true, material_);
			EXPECT_TRUE(resolved.has_value());
			return resolved.has_value() ? (*resolved)->key : VariantKey {};
		};

		const auto without = compose(nullptr);
		const auto with = compose(material.get());
		ASSERT_TRUE(without.has_value()) << without.error().front().message();
		ASSERT_TRUE(with.has_value()) << with.error().front().message();

		EXPECT_EQ(wordsOf(*(*with)[0]), wordsOf(*(*without)[0]));
		EXPECT_NE(wordsOf(*(*with)[1]), wordsOf(*(*without)[1]));
		EXPECT_EQ(keyOf(vertex, flags[0], material.get()), keyOf(vertex, flags[0], nullptr));
		EXPECT_NE(keyOf(fragment, flags[1], material.get()), keyOf(fragment, flags[1], nullptr));
	}

	TEST(StageIrTest, MaterialChangesPipelineKey) {
		const auto first = materialOf();
		const auto same = materialOf();
		const auto other = materialOf(
			"#include <Surface>\n"
			"fn surface(p: SurfaceInput) -> Surface { return Surface(f32vec4(0.5) * p.scale); }\n"
		);
		const auto key = pipelineKeyWith(surfaceStageSource, first.get());
		ASSERT_TRUE(key.has_value()) << key.error().front().message();
		EXPECT_EQ(*key, *pipelineKeyWith(surfaceStageSource, same.get()));
		EXPECT_NE(*key, *pipelineKeyWith(surfaceStageSource, other.get()));
	}

	TEST(StageIrTest, KeyOfSeesTheMaterial) {
		Logger::destroy();
		Logger::setup();

		class Pipe final :
			public AccelerationPipeline {
		public:
			explicit Pipe(smr<const AccelerationEffect> effect_) :
				AccelerationPipeline(std::move(effect_)) {}
		};

		auto stage = make_smr<Stage>(new Stage { StageFlagBits::eFragment });
		stage->setIntermediate(make_smr<Intermediate>(new Intermediate { intermediateOf(defaultStageSource, EntryKind::eFragment) }));
		const smr<AccelerationPipeline> pipeline = make_smr<Pipe>(
			make_smr<AccelerationEffect>(Guid {}, "Test", Vector<smr<Stage>> { std::move(stage) })
		);
		const smr<const EffectProfile> profile = make_smr<EffectProfile>(profileOf());
		const smr<const EffectSpecification> spec = make_smr<TestSpecification>(Vector<String> {});

		const auto first = materialOf();
		const auto same = materialOf();
		const auto other = materialOf(
			"#include <Surface>\n"
			"fn surface(p: SurfaceInput) -> Surface { return Surface(f32vec4(0.5) * p.scale); }\n"
		);

		/* one composer, so its caches have to tell the materials apart */
		const auto composer = StageComposer {};
		const auto keyOf = [&](ptr<const MaterialFunctionSet> material_) {
			return composer.keyOf(profile, spec, pipeline, Tier::eDev, material_);
		};
		const auto key = keyOf(first.get());
		ASSERT_TRUE(key.has_value()) << key.error().front().message();
		EXPECT_EQ(*key, *keyOf(same.get()));
		EXPECT_NE(*key, *keyOf(other.get()));
		EXPECT_NE(*key, *keyOf(nullptr));

		const auto a = composer.compose(profile, spec, pipeline, Tier::eDev, first.get());
		const auto b = composer.compose(profile, spec, pipeline, Tier::eDev, other.get());
		const auto c = composer.compose(profile, spec, pipeline, Tier::eDev, nullptr);
		ASSERT_TRUE(a.has_value() && b.has_value() && c.has_value());
		EXPECT_NE(a->stages, b->stages);
		EXPECT_NE(a->stages, c->stages);
		EXPECT_NE(b->stages, c->stages);
	}
}
