#include "pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

import Engine.Accel.Compile;
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import std;

using namespace hg::engine::accel;
using namespace hg;

namespace AccelCompile {
	namespace {
		AccelerationEffect effectOf(std::initializer_list<StageFlagBits> flags_);
	}

	TEST(PipelineKind, SingleComputeStageIsCompute) {
		const auto kind = pipelineKindOf(effectOf({ StageFlagBits::eCompute }));
		ASSERT_TRUE(kind.has_value());
		EXPECT_EQ(*kind, PipelineKind::eCompute);
	}

	TEST(PipelineKind, VertexFragmentIsGraphics) {
		const auto kind = pipelineKindOf(effectOf({ StageFlagBits::eVertex, StageFlagBits::eFragment }));
		ASSERT_TRUE(kind.has_value());
		EXPECT_EQ(*kind, PipelineKind::eGraphics);
	}

	TEST(PipelineKind, EmptyEffectIsGraphics) {
		const auto kind = pipelineKindOf(effectOf({}));
		ASSERT_TRUE(kind.has_value());
		EXPECT_EQ(*kind, PipelineKind::eGraphics);
	}

	TEST(PipelineKind, ComputeMixedWithGraphicsIsNone) {
		EXPECT_FALSE(pipelineKindOf(effectOf({ StageFlagBits::eVertex, StageFlagBits::eCompute })).has_value());
		EXPECT_FALSE(pipelineKindOf(effectOf({ StageFlagBits::eCompute, StageFlagBits::eCompute })).has_value());
	}

	TEST(PipelineKind, FlagOverloadFollowsTheSameRule) {
		using Flags = std::vector<StageFlagBits>;
		const auto of = [](const Flags& flags_) { return pipelineKindOf(std::span<const StageFlagBits> { flags_ }); };

		EXPECT_EQ(of({}).value(), PipelineKind::eGraphics);
		EXPECT_EQ(of({ StageFlagBits::eVertex, StageFlagBits::eFragment }).value(), PipelineKind::eGraphics);
		EXPECT_EQ(of({ StageFlagBits::eCompute }).value(), PipelineKind::eCompute);
		EXPECT_FALSE(of({ StageFlagBits::eCompute, StageFlagBits::eVertex }).has_value());
		EXPECT_FALSE(of({ StageFlagBits::eCompute, StageFlagBits::eFragment }).has_value());
	}

	TEST(PipelineKind, OrdinalsAreStable) {
		EXPECT_EQ(static_cast<u8>(PipelineKind::eGraphics), 0u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eCompute), 1u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eMesh), 2u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eRaytracing), 3u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eWorkGraph), 4u);
		EXPECT_EQ(sizeof(PipelineKind), 1uz);
	}

	TEST(PipelineKind, SimpleSpecificationDefaultsToGraphicsAndRoundTrips) {
		auto spec = SimpleEffectSpecification {};
		EXPECT_EQ(spec.pipelineKind(), PipelineKind::eGraphics);

		spec.setPipelineKind(PipelineKind::eCompute);
		EXPECT_EQ(spec.pipelineKind(), PipelineKind::eCompute);

		spec.setPipelineKind(PipelineKind::eGraphics);
		EXPECT_EQ(spec.pipelineKind(), PipelineKind::eGraphics);
	}

	TEST(PipelineKind, ComputePipelineWithoutDeviceDoesNotOwnItsHandles) {
		/* a fake handle: destroying through a null device would crash instead of being skipped */
		auto pipeline = make_uptr<VkComputePipeline>(make_smr<AccelerationEffect>(Guid {}, "e", Vector<smr<Stage>> {}), nullptr);
		pipeline->_vkPipe = reinterpret_cast<_::VkComputePipeline>(0x10uz);
		pipeline->_vkDescLayouts.push_back(reinterpret_cast<_::VkDescriptorSetLayout>(0x20uz));
		pipeline.reset();
		SUCCEED();
	}

	/**/

	namespace {
		AccelerationEffect effectOf(std::initializer_list<StageFlagBits> flags_) {
			auto stages = Vector<smr<Stage>> {};
			for (const auto flag : flags_) {
				stages.push_back(make_smr<Stage>(StageFlagBits { flag }));
			}
			return AccelerationEffect { Guid {}, "e", std::move(stages) };
		}
	}
}
