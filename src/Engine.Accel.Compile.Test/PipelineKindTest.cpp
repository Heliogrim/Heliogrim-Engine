#include "pch.h"

/**/

import Engine.Accel.Effect;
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

	TEST(PipelineKind, OrdinalsAreStable) {
		EXPECT_EQ(static_cast<u8>(PipelineKind::eGraphics), 0u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eCompute), 1u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eMesh), 2u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eRaytracing), 3u);
		EXPECT_EQ(static_cast<u8>(PipelineKind::eWorkGraph), 4u);
		EXPECT_EQ(sizeof(PipelineKind), 1uz);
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
