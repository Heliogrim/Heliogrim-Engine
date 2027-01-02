#include "pch.h"

/**/

#include "IrSpirvGate.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics;
import std;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel::lang;
using namespace hg::engine::accel;
using namespace hg::engine::graphics;
using namespace hg;

namespace AccelCompile {
	namespace {
		constexpr auto elect = "subgroup_elect";
		constexpr auto reconvergenceText =
			"the GPU lacks VK_KHR_shader_maximal_reconvergence, which subgroup operations under a condition that differs "
			"between invocations need";

		[[nodiscard]] SubgroupSupport fullSupport() {
			return { .compute = true, .vote = true, .ballot = true, .arithmetic = true, .maximalReconvergence = true };
		}

		[[nodiscard]] String operationText(StringView name_) {
			return "the GPU lacks the subgroup operation '" + String { name_ } + "'";
		}

		[[nodiscard]] InterfaceDesc needs(Vector<String> operations_, const bool maximalReconvergence_ = false) {
			auto desc = InterfaceDesc {};
			desc.subgroupOperations = std::move(operations_);
			desc.maximalReconvergence = maximalReconvergence_;
			return desc;
		}

		/* hg::Opt has no usable operator==; an empty text means none */
		[[nodiscard]] String reasonOf(ref<const InterfaceDesc> interface_, ref<const SubgroupSupport> support_) {
			const auto reason = missingSubgroupSupport(interface_, support_);
			return reason.has_value() ? *reason : String {};
		}

		class Pipe final :
			public AccelerationPipeline {
		public:
			explicit Pipe(smr<const AccelerationEffect> effect_) :
				AccelerationPipeline(std::move(effect_)) {}
		};

		class FakePassBuilder final :
			public PassBuilder {
		public:
			[[nodiscard]] smr<AccelerationPipeline> build(
				mref<smr<const AccelerationEffect>> effect_,
				ref<const smr<const EffectSpecification>>,
				ref<const smr<const EffectProfile>>
			) const noexcept override {
				return make_smr<Pipe>(std::move(effect_));
			}
		};

		struct CompilerCalls {
			u32 compiles = 0uL;
			u32 checks = 0uL;
		};

		class RejectingPassCompiler final :
			public PassCompiler {
		public:
			explicit RejectingPassCompiler(ref<CompilerCalls> calls_ [[clang::lifetimebound]]) :
				_calls(&calls_) {}

		private:
			ptr<CompilerCalls> _calls;

		public:
			[[nodiscard]] smr<const AccelerationPipeline> compile(
				ref<const smr<const EffectSpecification>>,
				mref<smr<AccelerationPipeline>>,
				ref<const PipelineArtifact>,
				ptr<CreationFeedback>
			) const override {
				++_calls->compiles;
				return nullptr;
			}

			[[nodiscard]] Opt<String> unsupported(ref<const PipelineArtifact>) const override {
				++_calls->checks;
				return SomeVal<String>("the GPU lacks something");
			}
		};

		[[nodiscard]] EffectCompileRequest computeRequest() {
			const GateResolver resolver = [](StringView) -> Opt<String> { return None; };
			auto parsed = parseModule(
				"M",
				"@compute (local_size = [64, 1, 1])\nfn main() { u32 sum = subgroup_add(1u); }\n",
				EntryKind::eCompute,
				ModuleResolver { resolver }
			);
			EXPECT_TRUE(parsed.has_value());

			auto intermediate = Intermediate {};
			if (parsed.has_value()) {
				intermediate.ir = make_smr<const Module>(new Module { std::move(parsed).value() });
			}

			auto stage = make_smr<Stage>(new Stage { StageFlagBits::eCompute });
			stage->setIntermediate(make_smr<Intermediate>(new Intermediate { std::move(intermediate) }));

			auto profile = EffectProfile {};
			profile._name = "Test";

			return {
				.effect = make_smr<AccelerationEffect>(Guid {}, "Subgroup", Vector<smr<Stage>> { std::move(stage) }),
				.profile = make_smr<EffectProfile>(std::move(profile)),
				.spec = make_smr<TestSpecification>(Vector<String> {})
			};
		}
	}

	TEST(MissingSubgroupSupport, FullSupportPasses) {
		const auto interface_ = needs({ "subgroup_add", "subgroup_any", "subgroup_ballot", elect }, true);
		EXPECT_FALSE(missingSubgroupSupport(interface_, fullSupport()).has_value());
	}

	TEST(MissingSubgroupSupport, NamesTheFirstOperationOfTheMissingClass) {
		const auto interface_ = needs(
			{ "subgroup_add", "subgroup_all", "subgroup_any", "subgroup_ballot", elect, "subgroup_max" }
		);

		auto support = fullSupport();
		support.vote = false;
		EXPECT_EQ(reasonOf(interface_, support), operationText("subgroup_all"));

		support = fullSupport();
		support.ballot = false;
		EXPECT_EQ(reasonOf(interface_, support), operationText("subgroup_ballot"));

		support = fullSupport();
		support.arithmetic = false;
		EXPECT_EQ(reasonOf(interface_, support), operationText("subgroup_add"));
	}

	TEST(MissingSubgroupSupport, OnlyElectRunsWithoutComputeSupport) {
		auto support = fullSupport();
		support.compute = false;

		const auto interface_ = needs({ elect, "subgroup_any" });
		EXPECT_EQ(reasonOf(interface_, support), operationText("subgroup_any"));
		EXPECT_FALSE(missingSubgroupSupport(needs({ elect }), {}).has_value());
	}

	TEST(MissingSubgroupSupport, NamesReconvergence) {
		auto support = fullSupport();
		support.maximalReconvergence = false;

		const auto interface_ = needs({ "subgroup_add" }, true);
		EXPECT_EQ(reasonOf(interface_, support), reconvergenceText);
	}

	TEST(MissingSubgroupSupport, UnknownNameIsNotSupported) {
		for (const auto* const name : { "subgroup_unheard_of", "abs" }) {
			const auto interface_ = needs({ name });
			EXPECT_EQ(reasonOf(interface_, fullSupport()), operationText(name));
		}
	}

	TEST(MissingSubgroupSupport, NoNeedsPassWithoutSupport) {
		EXPECT_FALSE(missingSubgroupSupport(InterfaceDesc {}, {}).has_value());
	}

	TEST(SubgroupCheck, UnsupportedArtifactFailsBeforeCreation) {
		ensureLogger();

		auto request = computeRequest();
		const smr<AccelerationPipeline> pipe = make_smr<Pipe>(request.effect);
		const auto artifact = StageComposer {}.compose(request.profile, request.spec, pipe, Tier::eDev, nullptr);
		ASSERT_TRUE(artifact.has_value());

		auto calls = CompilerCalls {};
		const auto compiler = EffectCompiler {
			make_uptr<FakePassBuilder>(),
			make_uptr<RejectingPassCompiler>(calls),
			make_uptr<StageComposer>()
		};

		auto capture = PipelineArtifact {};
		const auto hit = compiler.compile(EffectCompileRequest { request }, &artifact.value(), &capture);
		EXPECT_EQ(hit.flag, EffectCompileResultFlag::eFailed);
		EXPECT_EQ(calls.compiles, 0uL);
		/* a second check would be the one of a recomposed artifact */
		EXPECT_EQ(calls.checks, 1uL);
		EXPECT_TRUE(capture.stages.empty());

		const auto fresh = compiler.compile(std::move(request), nullptr, &capture);
		EXPECT_EQ(fresh.flag, EffectCompileResultFlag::eFailed);
		EXPECT_EQ(calls.compiles, 0uL);
		EXPECT_EQ(calls.checks, 2uL);
		EXPECT_TRUE(capture.stages.empty());
	}
}
